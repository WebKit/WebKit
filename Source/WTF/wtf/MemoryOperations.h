/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <cstdint>
#include <cstring>
#include <wtf/Assertions.h>
#include <wtf/Compiler.h>

// memoryCopy, memoryMove and memorySet behave like memcpy, memmove and memset. They exist because
// libc spends more dispatching on the size than a short operation costs, and most calls in WebKit
// are short: up to maxSmallMemoryOperationSize bytes they run inline as a few possibly overlapping
// loads and stores, which measures about twice as fast as libc for those sizes on Apple silicon.
// Longer operations, where libc is as fast or faster, still go to libc. A size known at compile
// time is left to the compiler, which expands it into the minimal sequence of moves.

namespace WTF {

namespace MemoryOperationsInternal {

#if COMPILER(GCC_COMPATIBLE)
// A vector type, so a chunk moves through one SIMD register rather than a pair of general ones.
using Chunk = uint64_t __attribute__((vector_size(16)));
#else
struct Chunk {
    uint64_t low;
    uint64_t high;
};
#endif
static_assert(sizeof(Chunk) == 16);

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

template<typename T>
ALWAYS_INLINE T load(const uint8_t* pointer)
{
    T value;
    __builtin_memcpy(&value, pointer, sizeof(T)); // NOLINT
    return value;
}

template<typename T>
ALWAYS_INLINE void store(uint8_t* pointer, T value)
{
    __builtin_memcpy(pointer, &value, sizeof(T)); // NOLINT
}

// Copies a run of unitsPerEnd values from each end of a range of count bytes; the runs overlap in
// the middle when count is short of 2 * unitsPerEnd * sizeof(T). Every load happens before any
// store, which is what makes this safe for overlapping source and destination ranges.
template<typename T, size_t unitsPerEnd>
ALWAYS_INLINE void copyEnds(uint8_t* destination, const uint8_t* source, size_t count)
{
    static_assert(unitsPerEnd == 1 || unitsPerEnd == 2 || unitsPerEnd == 4);
    ASSERT(count >= unitsPerEnd * sizeof(T) && count <= 2 * unitsPerEnd * sizeof(T));
    // Locals rather than arrays: a local array makes the compiler add a stack protector check.
    const uint8_t* sourceTail = source + count - unitsPerEnd * sizeof(T);
    uint8_t* destinationTail = destination + count - unitsPerEnd * sizeof(T);
    if constexpr (unitsPerEnd == 1) {
        T head = load<T>(source);
        T tail = load<T>(sourceTail);
        store<T>(destination, head);
        store<T>(destinationTail, tail);
    } else if constexpr (unitsPerEnd == 2) {
        T head0 = load<T>(source);
        T head1 = load<T>(source + sizeof(T));
        T tail0 = load<T>(sourceTail);
        T tail1 = load<T>(sourceTail + sizeof(T));
        store<T>(destination, head0);
        store<T>(destination + sizeof(T), head1);
        store<T>(destinationTail, tail0);
        store<T>(destinationTail + sizeof(T), tail1);
    } else {
        T head0 = load<T>(source);
        T head1 = load<T>(source + sizeof(T));
        T head2 = load<T>(source + 2 * sizeof(T));
        T head3 = load<T>(source + 3 * sizeof(T));
        T tail0 = load<T>(sourceTail);
        T tail1 = load<T>(sourceTail + sizeof(T));
        T tail2 = load<T>(sourceTail + 2 * sizeof(T));
        T tail3 = load<T>(sourceTail + 3 * sizeof(T));
        store<T>(destination, head0);
        store<T>(destination + sizeof(T), head1);
        store<T>(destination + 2 * sizeof(T), head2);
        store<T>(destination + 3 * sizeof(T), head3);
        store<T>(destinationTail, tail0);
        store<T>(destinationTail + sizeof(T), tail1);
        store<T>(destinationTail + 2 * sizeof(T), tail2);
        store<T>(destinationTail + 3 * sizeof(T), tail3);
    }
}

template<typename T, size_t unitsPerEnd>
ALWAYS_INLINE void fillEnds(uint8_t* destination, T value, size_t count)
{
    static_assert(unitsPerEnd == 1 || unitsPerEnd == 2 || unitsPerEnd == 4);
    ASSERT(count >= unitsPerEnd * sizeof(T) && count <= 2 * unitsPerEnd * sizeof(T));
    // Unrolled by hand: as a loop, the compiler turns these stores back into a memset call.
    uint8_t* destinationTail = destination + count - unitsPerEnd * sizeof(T);
    store<T>(destination, value);
    store<T>(destinationTail, value);
    if constexpr (unitsPerEnd >= 2) {
        store<T>(destination + sizeof(T), value);
        store<T>(destinationTail + sizeof(T), value);
    }
    if constexpr (unitsPerEnd == 4) {
        store<T>(destination + 2 * sizeof(T), value);
        store<T>(destination + 3 * sizeof(T), value);
        store<T>(destinationTail + 2 * sizeof(T), value);
        store<T>(destinationTail + 3 * sizeof(T), value);
    }
}

ALWAYS_INLINE Chunk splatChunk(uint64_t splat)
{
    return Chunk { splat, splat };
}

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

} // namespace MemoryOperationsInternal

constexpr size_t maxSmallMemoryOperationSize = 8 * sizeof(MemoryOperationsInternal::Chunk);

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

// Copies a count the caller knows to be in [minimumCount, maximumCount] without calling libc.
// Overlapping ranges are safe, as with memmove. Each bound the caller can tighten drops a compare.
template<size_t minimumCount = 0, size_t maximumCount = maxSmallMemoryOperationSize>
ALWAYS_INLINE void copySmallMemory(uint8_t* destination, const uint8_t* source, size_t count)
{
    using Chunk = MemoryOperationsInternal::Chunk;
    static_assert(minimumCount <= maximumCount);
    static_assert(maximumCount <= maxSmallMemoryOperationSize);
    ASSERT(count >= minimumCount);
    ASSERT(count <= maximumCount);

    if constexpr (maximumCount > 4 * sizeof(Chunk)) {
        if (minimumCount > 4 * sizeof(Chunk) || count > 4 * sizeof(Chunk)) {
            MemoryOperationsInternal::copyEnds<Chunk, 4>(destination, source, count);
            return;
        }
    }
    if constexpr (maximumCount > sizeof(Chunk) && minimumCount <= 4 * sizeof(Chunk)) {
        if (minimumCount > sizeof(Chunk) || count > sizeof(Chunk)) {
            if constexpr (maximumCount > 2 * sizeof(Chunk)) {
                if (minimumCount > 2 * sizeof(Chunk) || count > 2 * sizeof(Chunk)) {
                    MemoryOperationsInternal::copyEnds<Chunk, 2>(destination, source, count);
                    return;
                }
            }
            if constexpr (minimumCount <= 2 * sizeof(Chunk))
                MemoryOperationsInternal::copyEnds<Chunk, 1>(destination, source, count);
            return;
        }
    }
    if constexpr (minimumCount <= sizeof(Chunk)) {
        if constexpr (maximumCount >= sizeof(uint32_t)) {
            if (minimumCount >= sizeof(uint32_t) || count >= sizeof(uint32_t)) {
                if constexpr (maximumCount >= sizeof(uint64_t)) {
                    if (minimumCount >= sizeof(uint64_t) || count >= sizeof(uint64_t)) {
                        MemoryOperationsInternal::copyEnds<uint64_t, 1>(destination, source, count);
                        return;
                    }
                }
                if constexpr (minimumCount < sizeof(uint64_t))
                    MemoryOperationsInternal::copyEnds<uint32_t, 1>(destination, source, count);
                return;
            }
        }
        if constexpr (minimumCount < sizeof(uint32_t)) {
            if constexpr (minimumCount >= sizeof(uint16_t))
                MemoryOperationsInternal::copyEnds<uint16_t, 1>(destination, source, count);
            else {
                if constexpr (!minimumCount) {
                    if (!count)
                        return;
                }
                // One to three bytes: the first, middle and last byte between them cover all of them.
                uint8_t first = source[0];
                uint8_t middle = source[count / 2];
                uint8_t last = source[count - 1];
                destination[0] = first;
                destination[count / 2] = middle;
                destination[count - 1] = last;
            }
        }
    }
}

template<size_t minimumCount = 0, size_t maximumCount = maxSmallMemoryOperationSize>
ALWAYS_INLINE void fillSmallMemory(uint8_t* destination, uint8_t byte, size_t count)
{
    using Chunk = MemoryOperationsInternal::Chunk;
    static_assert(minimumCount <= maximumCount);
    static_assert(maximumCount <= maxSmallMemoryOperationSize);
    ASSERT(count >= minimumCount);
    ASSERT(count <= maximumCount);

    uint64_t splat = static_cast<uint64_t>(byte) * 0x0101010101010101ULL;
    if constexpr (maximumCount > 4 * sizeof(Chunk)) {
        if (minimumCount > 4 * sizeof(Chunk) || count > 4 * sizeof(Chunk)) {
            MemoryOperationsInternal::fillEnds<Chunk, 4>(destination, MemoryOperationsInternal::splatChunk(splat), count);
            return;
        }
    }
    if constexpr (maximumCount > sizeof(Chunk) && minimumCount <= 4 * sizeof(Chunk)) {
        if (minimumCount > sizeof(Chunk) || count > sizeof(Chunk)) {
            if constexpr (maximumCount > 2 * sizeof(Chunk)) {
                if (minimumCount > 2 * sizeof(Chunk) || count > 2 * sizeof(Chunk)) {
                    MemoryOperationsInternal::fillEnds<Chunk, 2>(destination, MemoryOperationsInternal::splatChunk(splat), count);
                    return;
                }
            }
            if constexpr (minimumCount <= 2 * sizeof(Chunk))
                MemoryOperationsInternal::fillEnds<Chunk, 1>(destination, MemoryOperationsInternal::splatChunk(splat), count);
            return;
        }
    }
    if constexpr (minimumCount <= sizeof(Chunk)) {
        if constexpr (maximumCount >= sizeof(uint32_t)) {
            if (minimumCount >= sizeof(uint32_t) || count >= sizeof(uint32_t)) {
                if constexpr (maximumCount >= sizeof(uint64_t)) {
                    if (minimumCount >= sizeof(uint64_t) || count >= sizeof(uint64_t)) {
                        MemoryOperationsInternal::fillEnds<uint64_t, 1>(destination, splat, count);
                        return;
                    }
                }
                if constexpr (minimumCount < sizeof(uint64_t))
                    MemoryOperationsInternal::fillEnds<uint32_t, 1>(destination, static_cast<uint32_t>(splat), count);
                return;
            }
        }
        if constexpr (minimumCount < sizeof(uint32_t)) {
            if constexpr (minimumCount >= sizeof(uint16_t))
                MemoryOperationsInternal::fillEnds<uint16_t, 1>(destination, static_cast<uint16_t>(splat), count);
            else {
                if constexpr (!minimumCount) {
                    if (!count)
                        return;
                }
                destination[0] = byte;
                destination[count / 2] = byte;
                destination[count - 1] = byte;
            }
        }
    }
}

// memcpy() is not annotated NODELETE, but it runs no destructors, so the suppression is safe.
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void memoryCopy(void* __restrict destination, const void* __restrict source, size_t count)
{
#if COMPILER(GCC_COMPATIBLE)
    if (__builtin_constant_p(count)) {
        __builtin_memcpy(destination, source, count); // NOLINT
        return;
    }
#endif
    if (count <= maxSmallMemoryOperationSize) {
        copySmallMemory(static_cast<uint8_t*>(destination), static_cast<const uint8_t*>(source), count);
        return;
    }
    memcpy(destination, source, count); // NOLINT
}

// memmove() is not annotated NODELETE, but it runs no destructors, so the suppression is safe.
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void memoryMove(void* destination, const void* source, size_t count)
{
#if COMPILER(GCC_COMPATIBLE)
    // Clang expands a short constant-size memmove into non-overlapping power-of-two pieces, or
    // calls libc for some sizes, so a short constant count is better served by copySmallMemory().
    if (__builtin_constant_p(count) && count > maxSmallMemoryOperationSize) {
        __builtin_memmove(destination, source, count); // NOLINT
        return;
    }
#endif
    if (count <= maxSmallMemoryOperationSize) {
        copySmallMemory(static_cast<uint8_t*>(destination), static_cast<const uint8_t*>(source), count);
        return;
    }
    memmove(destination, source, count); // NOLINT
}

// memset() is not annotated NODELETE, but it runs no destructors, so the suppression is safe.
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void memorySet(void* destination, int byte, size_t count)
{
#if COMPILER(GCC_COMPATIBLE)
    if (__builtin_constant_p(count)) {
        __builtin_memset(destination, byte, count); // NOLINT
        return;
    }
#endif
    if (count <= maxSmallMemoryOperationSize) {
        fillSmallMemory(static_cast<uint8_t*>(destination), static_cast<uint8_t>(byte), count);
        return;
    }
    memset(destination, byte, count); // NOLINT
}

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

} // namespace WTF

using WTF::memoryCopy;
using WTF::memoryMove;
using WTF::memorySet;
