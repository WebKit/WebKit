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

#if compiler(>=6.4)

/// A double-ended queue of noncopyable elements, stored as a ring buffer.
@safe
struct UniqueDeque<Element: ~Copyable>: ~Copyable {
    // FIXME: Switch storage to Swift's UniqueArray once our minimum deployment target supports it.
    // The elements occupy `count` consecutive initialized slots starting at `head`, wrapping around
    // the end.
    private var slots = unsafe UnsafeMutableBufferPointer<Element>(start: nil, count: 0)
    private var head = 0
    private(set) var count = 0

    deinit {
        for offset in 0..<count {
            unsafe slots.deinitializeElement(at: slot(offset))
        }
        unsafe slots.deallocate()
    }

    var isEmpty: Bool { count == 0 }

    mutating func append(_ element: consuming Element) {
        growIfFull()
        let index = slot(count)
        unsafe slots.initializeElement(at: index, to: consume element)
        count += 1
    }

    mutating func prepend(_ element: consuming Element) {
        growIfFull()
        head = unsafe slot(slots.count - 1)
        unsafe slots.initializeElement(at: head, to: consume element)
        count += 1
    }

    mutating func popFirst() -> Element? {
        if count == 0 { return nil }
        let element = unsafe slots.moveElement(from: head)
        head = slot(1)
        count -= 1
        return element
    }

    mutating func popLast() -> Element? {
        if count == 0 { return nil }
        count -= 1
        let index = slot(count)
        return unsafe slots.moveElement(from: index)
    }

    private func slot(_ offset: Int) -> Int {
        unsafe (head + offset) % slots.count
    }

    private mutating func growIfFull() {
        if unsafe count < slots.count { return }
        let grown = unsafe UnsafeMutableBufferPointer<Element>.allocate(capacity: max(16, 2 * slots.count))
        for offset in 0..<count {
            let index = slot(offset)
            unsafe grown.initializeElement(at: offset, to: slots.moveElement(from: index))
        }
        unsafe slots.deallocate()
        unsafe slots = grown
        head = 0
    }
}

#endif // compiler(>=6.4)
