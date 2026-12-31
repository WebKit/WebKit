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

// This file is 100% Swift: it must not import C or C++ or name a WTF type, so that it can be used where C++ can't.
// StringStorage+WTFString.swift converts to and from the C++ types.

#if ENABLE_SWIFT_STRING_STORAGE

// MARK: What C++ links against

// StringImpl.cpp calls stringStorageSetForeignFunctions(), so this section must build with every Swift compiler that builds WTF.

/// What C++ does for Swift's objects when it is in the process.
@unsafe
struct StringStorageForeignFunctions {
    /// Allocates memory for an object.
    ///
    /// C++ stores pointers to its strings in fewer than 64 bits, which works only for memory from its own allocator.
    let allocate: @convention(c) (Int) -> UnsafeMutableRawPointer
    /// Destroys an object whose reference count has reached zero.
    ///
    /// Only C++ can destroy an object that it made, or made an atom.
    let destroy: @convention(c) (UnsafeMutableRawPointer) -> Void
}

/// Nil until `WTF::initialize()` sets it, so always nil in a process without C++.
nonisolated(unsafe) var stringStorageForeignFunctions: StringStorageForeignFunctions?

/// Sets the functions that allocate and destroy objects when C++ is in the process.
///
/// `WTF::initialize()` calls this once. It traps if Swift has made an object already, because C++ can't free that object.
///
/// - Parameters:
///   - allocate: Allocates memory of a size in bytes for an object.
///   - destroy: Destroys an object whose reference count has reached zero.
@c(WTFStringStorageSetForeignFunctions)
func stringStorageSetForeignFunctions(
    allocate: @convention(c) (Int) -> UnsafeMutableRawPointer,
    destroy: @convention(c) (UnsafeMutableRawPointer) -> Void
) {
    unsafe stringStorageForeignFunctions = StringStorageForeignFunctions(allocate: allocate, destroy: destroy)
    #if compiler(>=6.5)
    // Releasing, so that a thread that reads this decision also sees the functions.
    let (isFirst, _) = stringStorageOwner.compareExchange(expected: .undecided, desired: .foreign, ordering: .releasing)
    precondition(isFirst, "Swift made a string before WTF::initialize()")
    #endif
}

#if compiler(>=6.5)

public import Synchronization

/// Who allocates the objects that Swift makes, and destroys those whose last reference Swift drops.
enum StringStorageOwner: UInt8, AtomicRepresentable {
    case undecided
    case swift
    case foreign
}

/// Decided once, by whichever comes first: `WTF::initialize()`, or Swift making an object.
let stringStorageOwner = Atomic(StringStorageOwner.undecided)

// MARK: Layout

/// The start of the object behind a `StringStorage`, laid out like `WTF::StringImpl`.
///
/// `StringImpl.cpp` asserts the offsets of these fields, and every number below.
@safe
@frozen
@usableFromInline
struct StringStorageHeader: ~Copyable {
    /// The high half is the reference count times two, with the lowest bit marking an object that is never destroyed.
    ///
    /// The low half is the cached hash above eight flag bits.
    @unsafe
    @usableFromInline
    let state: Atomic<UInt64>

    @usableFromInline
    let characters: UnsafeRawPointer?

    @usableFromInline
    let count: UInt32

    init(state: UInt64, characters: UnsafeRawPointer, count: Int) {
        unsafe self.state = Atomic(state)
        unsafe self.characters = characters
        self.count = UInt32(count)
    }
}

extension StringStorageHeader {
    // Used by code that is emitted into other modules.

    @inlinable
    static var oneReference: UInt64 { 2 << 32 }

    @inlinable
    static var flagCount: UInt64 { 8 }

    @inlinable
    static var flag8Bit: UInt64 { 1 << 2 }

    // Used only inside this module.

    static let neverDestroyed: UInt64 = 1 << 32
    static let flagDidReportCost: UInt64 = 1 << 3
    /// The hash of no code units, for the shared empty object: C++ never sets the hash of a string that is never destroyed.
    static let emptyHash: UInt64 = 0xEEC5A2
    static let alignment = 16

    /// The most code units an object can hold.
    ///
    /// Never more than `StringImpl::isValidLength()` allows.
    static func maximumCount(bytesPerCodeUnit: Int) -> Int {
        // In UInt32: Int has only 32 bits on some watches.
        Int(min(UInt32(Int32.max), (UInt32.max - 32) / UInt32(bytesPerCodeUnit)))
    }
}

// MARK: The type

/// An immutable, reference-counted run of Latin-1 or UTF-16 code units: Swift's version of `WTF::StringImpl`.
///
/// A value owns one reference to its storage and can't be copied implicitly; `copy()` makes another value that shares
/// the storage. The storage has the layout of `StringImpl`, so a reference can move to or from C++ without any work.
@safe
@frozen
public struct StringStorage: ~Copyable {
    @usableFromInline
    let object: UnsafeMutablePointer<StringStorageHeader>

    /// Takes over one reference to an object.
    ///
    /// Safety: the object must have the layout of `StringImpl`, and the caller must own a reference to it.
    @inlinable
    init(adopting object: UnsafeMutablePointer<StringStorageHeader>) {
        unsafe self.object = object
    }

    @inlinable
    deinit {
        // Wrapping, as C++ does: the checked operations compile to a compare-and-swap loop.
        let old = unsafe header.state.wrappingSubtract(StringStorageHeader.oneReference, ordering: .releasing).oldValue
        if old >> 32 == 2 {
            destroy()
        }
    }

    /// The object's fields, which stay alive for as long as this value owns its reference.
    @inlinable
    var header: StringStorageHeader {
        _read {
            yield unsafe object.pointee
        }
    }

    /// Destroys the object, whose reference count has just reached zero.
    @usableFromInline
    borrowing func destroy() {
        if let functions = unsafe StringStorage.foreignFunctions {
            unsafe functions.destroy(object)
            return
        }
        precondition(stringStorageOwner.load(ordering: .relaxed) == .swift, "Only C++ can destroy this string")
        // Acquire, so that what other threads did with the object happens before it is freed.
        _ = unsafe header.state.load(ordering: .acquiring)
        unsafe UnsafeMutableRawPointer(object).deallocate()
    }
}

extension StringStorage: @unchecked Sendable {}

extension StringStorage {
    /// C++'s functions, or nil if C++ doesn't own the objects in this process.
    static var foreignFunctions: StringStorageForeignFunctions? {
        stringStorageOwner.load(ordering: .acquiring) == .foreign ? unsafe stringStorageForeignFunctions : nil
    }
}

// MARK: Sharing

extension StringStorage {
    /// Another value that shares this one's storage.
    @export(implementation)
    public borrowing func copy() -> StringStorage {
        unsafe header.state.wrappingAdd(StringStorageHeader.oneReference, ordering: .relaxed)
        return unsafe StringStorage(adopting: object)
    }
}

// MARK: Reading

extension StringStorage {
    /// The stored code units, in the width they are stored in.
    @frozen
    public enum CodeUnits: ~Escapable {
        /// Latin-1 code units, one byte each.
        case latin1(Span<UInt8>)
        /// UTF-16 code units.
        case utf16(Span<UInt16>)
    }

    @inlinable
    var flagsAndHash: UInt32 {
        UInt32(truncatingIfNeeded: unsafe header.state.load(ordering: .relaxed))
    }

    /// The number of code units.
    @export(implementation)
    public var count: Int {
        Int(header.count)
    }

    /// Whether there are no code units.
    @export(implementation)
    public var isEmpty: Bool {
        count == 0
    }

    /// The stored code units in their stored width, borrowed from this value.
    @export(implementation)
    public var codeUnits: CodeUnits {
        // Always inlined: left to the optimizer, a client reads the code units through a call.
        @_lifetime(borrow self)
        @inline(always)
        borrowing get {
            if UInt64(flagsAndHash) & StringStorageHeader.flag8Bit != 0 {
                unsafe .latin1(characters(as: UInt8.self))
            } else {
                unsafe .utf16(characters(as: UInt16.self))
            }
        }
    }

    /// The characters as code units of a type.
    ///
    /// Safety: the type must be as wide as the stored code units.
    @unsafe
    @inlinable
    @inline(always)
    @_lifetime(borrow self)
    borrowing func characters<CodeUnit: BitwiseCopyable>(as _: CodeUnit.Type) -> Span<CodeUnit> {
        let start = unsafe header.characters?.assumingMemoryBound(to: CodeUnit.self)
        let span = unsafe Span(_unsafeElements: UnsafeBufferPointer(start: start, count: count))
        return unsafe _overrideLifetime(span, borrowing: self)
    }
}

// MARK: Creating

extension StringStorage {
    /// The storage every empty string made in Swift shares.
    ///
    /// It is never destroyed.
    static let empty = StringStorage(
        state: StringStorageHeader.neverDestroyed
            | StringStorageHeader.emptyHash << StringStorageHeader.flagCount
            | StringStorageHeader.flag8Bit
            | StringStorageHeader.flagDidReportCost,
        copying: Span<UInt8>()
    )

    /// Makes storage that holds a copy of Latin-1 code units.
    ///
    /// - Parameter codeUnits: The code units to copy.
    public init(latin1 codeUnits: Span<UInt8>) {
        self.init(copying: codeUnits, widthFlag: StringStorageHeader.flag8Bit)
    }

    /// Makes storage that holds a copy of UTF-16 code units, stored as UTF-16 even if they would fit in Latin-1.
    ///
    /// An empty span gives the shared empty storage, which is Latin-1.
    ///
    /// - Parameter codeUnits: The code units to copy.
    public init(utf16 codeUnits: Span<UInt16>) {
        self.init(copying: codeUnits, widthFlag: 0)
    }

    init<CodeUnit: BitwiseCopyable>(copying codeUnits: Span<CodeUnit>, widthFlag: UInt64) {
        guard !codeUnits.isEmpty else {
            self = StringStorage.empty.copy()
            return
        }
        let maximumCount = StringStorageHeader.maximumCount(bytesPerCodeUnit: MemoryLayout<CodeUnit>.stride)
        precondition(codeUnits.count <= maximumCount, "The string is too long")
        self.init(state: StringStorageHeader.oneReference | widthFlag, copying: codeUnits)
    }

    /// Memory for an object: C++'s if it is in the process, and Swift's otherwise.
    static func allocate(byteCount: Int) -> UnsafeMutableRawPointer {
        if stringStorageOwner.load(ordering: .relaxed) == .undecided {
            // Does nothing if another thread has decided since.
            _ = stringStorageOwner.compareExchange(expected: .undecided, desired: .swift, ordering: .relaxed)
        }
        if let functions = unsafe foreignFunctions {
            return unsafe functions.allocate(byteCount)
        }
        return UnsafeMutableRawPointer.allocate(byteCount: byteCount, alignment: StringStorageHeader.alignment)
    }

    /// Makes an object whose code units follow its header.
    init<CodeUnit: BitwiseCopyable>(state: UInt64, copying codeUnits: Span<CodeUnit>) {
        let headerSize = MemoryLayout<StringStorageHeader>.size
        let byteCount = codeUnits.count * MemoryLayout<CodeUnit>.stride
        let memory = unsafe StringStorage.allocate(byteCount: headerSize + byteCount)
        let header = unsafe StringStorageHeader(state: state, characters: memory + headerSize, count: codeUnits.count)
        // The header first: the code units start inside its padding.
        let object = unsafe memory.initializeMemory(as: StringStorageHeader.self, to: header)
        let characters = unsafe UnsafeMutableRawBufferPointer(start: memory + headerSize, count: byteCount)
        codeUnits.withUnsafeBufferPointer { source in
            _ = unsafe characters.initializeMemory(as: CodeUnit.self, fromContentsOf: source)
        }
        unsafe self.init(adopting: object)
    }
}

#endif // compiler(>=6.5)

#endif // ENABLE_SWIFT_STRING_STORAGE
