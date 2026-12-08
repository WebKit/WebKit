/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "B3Operations.h"

#include "GCMemoryOperations.h"
#include "SIMDInfo.h"
#include <wtf/UnalignedAccess.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

#if ENABLE(B3_JIT)

namespace JSC::B3 {

namespace {

template<typename Element>
ALWAYS_INLINE void fillElements(void* dst, Element element, size_t count)
{
#if OS(DARWIN)
    // memset_pattern* truncates a trailing partial instance of the pattern, so widening a narrow
    // element to a wider pattern never writes past the end.
    // https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/memset_pattern4.3.html
    size_t byteCount = count * sizeof(Element);
    if constexpr (sizeof(Element) == sizeof(uint16_t)) {
        uint32_t pattern = (static_cast<uint32_t>(element) << 16) | element;
        memset_pattern4(dst, &pattern, byteCount);
    } else if constexpr (sizeof(Element) == sizeof(uint32_t))
        memset_pattern4(dst, &element, byteCount);
    else if constexpr (sizeof(Element) == sizeof(uint64_t))
        memset_pattern8(dst, &element, byteCount);
    else {
        static_assert(sizeof(Element) == 16);
        memset_pattern16(dst, &element, byteCount);
    }
#else
    // B3 does not require dst to be aligned to the element, so stay clear of typed stores through it.
    auto* bytes = static_cast<uint8_t*>(dst);
    for (size_t i = 0; i < count; ++i)
        WTF::unalignedStore<Element>(bytes + i * sizeof(Element), element);
#endif
}

} // namespace

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryMove, void, (void* dst, const void* src, size_t count))
{
    memoryMove(dst, src, count);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryFill8, void, (void* dst, int32_t target, size_t count))
{
    memorySet(dst, target, count);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationGCSafeMemoryMove, void, (void* dst, const void* src, size_t byteCount))
{
    gcSafeMemmove(static_cast<uint64_t*>(dst), static_cast<const uint64_t*>(src), byteCount);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryFill16, void, (void* dst, uint32_t pattern, size_t count))
{
    fillElements(dst, static_cast<uint16_t>(pattern), count);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryFill32, void, (void* dst, uint32_t pattern, size_t count))
{
    fillElements(dst, pattern, count);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryFill64, void, (void* dst, uint64_t pattern, size_t count))
{
    fillElements(dst, pattern, count);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationGCSafeMemoryFill64, void, (void* dst, uint64_t pattern, size_t count))
{
    gcSafeMemfill(static_cast<uint64_t*>(dst), pattern, count * sizeof(uint64_t));
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationMemoryFill128, void, (void* dst, uint64_t lane0, uint64_t lane1, size_t count))
{
    fillElements(dst, v128_t { lane0, lane1 }, count);
}

} // namespace JSC::B3

#endif // ENABLE(B3_JIT)

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
