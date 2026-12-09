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
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <JavaScriptCore/HeapInlines.h>
#include <WebCore/GCMember.h>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <wtf/Compiler.h>
#include <wtf/Noncopyable.h>
#include <wtf/TypeTraits.h>

namespace JSC {
class Heap;
class JSCell;
}

namespace WebCore {

WEBCORE_EXPORT void gcWeakMemberOwnerDidWrite(JSC::JSCell* ownerCell);

template<typename T>
class GCWeakMember {
    WTF_MAKE_NONCOPYABLE(GCWeakMember);
public:
    GCWeakMember() = default;

    template<typename Owner> requires IsGCAllocated<std::remove_cv_t<Owner>>
    GCWeakMember(const Owner& owner, T* target)
    {
        set(owner, target);
    }

    template<typename Owner> requires IsGCAllocated<std::remove_cv_t<Owner>>
    GCWeakMember(const Owner& owner, T& target)
    {
        set(owner, &target);
    }

    template<typename Owner> requires IsGCAllocated<std::remove_cv_t<Owner>>
    ALWAYS_INLINE void set(const Owner& owner, T* target)
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::GCAllocated, "GCWeakMember<T> requires a GC-allocated target type");
        static_assert(requires(std::remove_cv_t<Owner>& o, JSC::Heap& h) {
            { o.reconcileGCWeakMembers(h) } -> std::same_as<bool>;
        }, "GCWeakMember<T> owner must define a public `bool reconcileGCWeakMembers(JSC::Heap&)` method");
        m_bits.store(std::bit_cast<uintptr_t>(target), std::memory_order_relaxed);
        if (target)
            gcWeakMemberOwnerDidWrite(gcCell(owner));
    }

    template<typename Owner> requires IsGCAllocated<std::remove_cv_t<Owner>>
    ALWAYS_INLINE void set(const Owner& owner, T& target)
    {
        set(owner, &target);
    }

    ALWAYS_INLINE void clear()
    {
        m_bits.store(0, std::memory_order_relaxed);
    }

    ALWAYS_INLINE T* get() const
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::GCAllocated, "GCWeakMember<T> requires a GC-allocated target type");
        ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not dereference GCWeakMember");
        return std::bit_cast<T*>(m_bits.load(std::memory_order_relaxed));
    }

    ALWAYS_INLINE explicit operator bool() const
    {
        return !!m_bits.load(std::memory_order_relaxed);
    }

    ALWAYS_INLINE bool operator!() const
    {
        return !m_bits.load(std::memory_order_relaxed);
    }

    ALWAYS_INLINE bool reconcileAtGCEnd(JSC::Heap& heap)
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::GCAllocated, "GCWeakMember<T> requires a GC-allocated target type");
        auto bits = m_bits.load(std::memory_order_relaxed);
        if (!bits)
            return false;
        auto* target = std::bit_cast<std::remove_cv_t<T>*>(bits);
        if (heap.isMarked(GCMemberDetail::gcCellForReferent(*target)))
            return true;
        m_bits.store(0, std::memory_order_relaxed);
        return false;
    }

private:
    std::atomic<uintptr_t> m_bits { 0 };
};

static_assert(sizeof(GCWeakMember<GCObject>) == sizeof(uintptr_t));

} // namespace WebCore
