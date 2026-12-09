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

#include <WebCore/GCObject.h>
#include <type_traits>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>

namespace WebCore {

template<typename T>
class GCOwnedRef {
public:
    GCOwnedRef(T& object)
        : m_ptr(&object)
    {
    }
    GCOwnedRef& operator=(T& object) { m_ptr = &object; return *this; }

    T& get() const
    {
        assertAccessAllowedDuringGCDestructor();
        return *m_ptr;
    }
    T* ptr() const
    {
        assertAccessAllowedDuringGCDestructor();
        return m_ptr;
    }
    T* operator->() const { return ptr(); }
    T& operator*() const { return get(); }
    operator T&() const { return get(); }

private:
    ALWAYS_INLINE void assertAccessAllowedDuringGCDestructor() const
    {
#if ASSERT_ENABLED
        using BareT = std::remove_cv_t<T>;
        if constexpr (requires(const BareT* p) { sizeof(*p); }) {
            if constexpr (IsGCAllocated<BareT>) {
                if (isInGCDestructor())
                    ASSERT_WITH_MESSAGE(isGCCellBeingDestroyedForDebugging(gcCell(*m_ptr)), "GC destructors must not dereference GCOwnedRef to a different GC cell");
            }
        }
#endif
    }

    T* m_ptr;
};

template<typename T>
class GCOwnedPtr {
public:
    constexpr GCOwnedPtr(T* object = nullptr)
        : m_ptr(object)
    {
    }
    constexpr GCOwnedPtr& operator=(T* object) { m_ptr = object; return *this; }

    constexpr T* get() const
    {
        assertAccessAllowedDuringGCDestructor();
        return m_ptr;
    }
    constexpr T* operator->() const { return get(); }
    constexpr T& operator*() const { return *get(); }
    constexpr operator T*() const { return get(); }
    constexpr explicit operator bool() const { return !!m_ptr; }

private:
    constexpr ALWAYS_INLINE void assertAccessAllowedDuringGCDestructor() const
    {
#if ASSERT_ENABLED
        if (!std::is_constant_evaluated()) {
            using BareT = std::remove_cv_t<T>;
            if constexpr (requires(const BareT* p) { sizeof(*p); }) {
                if constexpr (IsGCAllocated<BareT>) {
                    if (m_ptr && isInGCDestructor())
                        ASSERT_WITH_MESSAGE(isGCCellBeingDestroyedForDebugging(gcCell(*m_ptr)), "GC destructors must not dereference GCOwnedPtr to a different GC cell");
                }
            }
        }
#endif
    }

    T* m_ptr;
};

} // namespace WebCore

namespace WTF {

template<typename T> requires (!WebCore::IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
Ref(const WebCore::GCOwnedRef<T>&) -> Ref<T, RawPtrTraits<T>, DefaultRefDerefTraits<T>>;
template<typename T> requires (!WebCore::IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
RefPtr(const WebCore::GCOwnedPtr<T>&) -> RefPtr<T, RawPtrTraits<T>, DefaultRefDerefTraits<T>>;

template<typename T> requires (!WebCore::IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
ALWAYS_INLINE Ref<T> protect(const WebCore::GCOwnedRef<T>& reference) { return Ref<T>(reference); }
template<typename T> requires (!WebCore::IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
ALWAYS_INLINE RefPtr<T> protect(const WebCore::GCOwnedPtr<T>& pointer) { return RefPtr<T>(pointer); }

} // namespace WTF
