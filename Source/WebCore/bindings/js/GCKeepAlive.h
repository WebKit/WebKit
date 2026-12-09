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
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/Compiler.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/Noncopyable.h>
#include <wtf/Nonmovable.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/WeakPtr.h>
#include <wtf/WeakRef.h>

namespace WebCore {

// GC DOM: scope keep-alives (Phase 4 H1c).
//
// A GC object (IsGCAllocated, for example a Node) that a stack Ref/RefPtr pins stays alive until the end of the
// Ref's scope. A raw pointer keeps it alive only until its last use: the conservative scan of the stack and
// registers finds the pointer only while the compiler still holds it, and after its last use the compiler may
// drop it. In between, a GC can find the object dead, clear the weak pointers to it and destroy it, even if
// code that runs later reaches it another way (a WeakPtr, a registry, frame->document()).
//
// GCKeepAliveRef<T> / GCKeepAlivePtr<T> are stack locals with the Ref / RefPtr surface, but no pin: their
// destructor (and, for GCKeepAlivePtr, each reassignment) runs gcKeepAliveHere() on the pointer, an empty asm
// statement that takes the pointer as a register input. The compiler must therefore keep the pointer in a
// register or a stack slot until the end of the scope, so the conservative scan finds it at every GC up to
// there. The asm emits no instruction and writes no memory. keepAlive(e) is the full-expression form of
// protect(e): it keeps e alive until the end of the full-expression.
//
//     GCKeepAlivePtr existingDocument = m_frame->document(); // alive through detachCurrentDocument()
//     keepAlive(element)->dispatchEvent(event);
//
// Use them only for locals: they cannot be copied, moved or allocated on the heap. A lambda that must keep the
// object alive needs a Ref or a GCMember.

// Keeps `pointer` in a register (or a stack slot that the register allocator spills it to) up to this point.
// "r" and no memory clobber: JSC::ensureStillAliveHere() uses "g" and "memory", and clang lowers "g" as a memory
// operand, which stores the pointer to a new stack slot.
ALWAYS_INLINE void gcKeepAliveHere(const void* pointer)
{
    asm volatile("" : : "r"(pointer));
}

template<typename T>
class GCKeepAliveRef {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCKeepAliveRef);
    WTF_MAKE_NONMOVABLE(GCKeepAliveRef);
public:
    // type_identity_t: no implicit deduction guide, so that CTAD from a Ref uses the guide below.
    ALWAYS_INLINE GCKeepAliveRef(std::type_identity_t<T>& object)
        : m_ptr(&object)
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires std::is_convertible_v<U*, T*>
    ALWAYS_INLINE GCKeepAliveRef(const Ref<U, PtrTraits, RefDerefTraits>& reference)
        : m_ptr(reference.ptr())
    {
    }

    template<typename U, typename PtrTraits> requires std::is_convertible_v<U*, T*>
    ALWAYS_INLINE GCKeepAliveRef(const CheckedRef<U, PtrTraits>& reference)
        : m_ptr(reference.ptr())
    {
    }

    ALWAYS_INLINE ~GCKeepAliveRef()
    {
        static_assert(IsGCAllocated<std::remove_cv_t<T>>, "GCKeepAliveRef keeps GC objects alive; use Ref for reference-counted objects");
        gcKeepAliveHere(m_ptr);
    }

    // Not LIFETIME_BOUND: the object does not die with the keep-alive (it is a GC object), so `return x;` from a
    // function that returns T& is fine; the caller's reference keeps it alive from there (INTERFACE-CHANGES P4-H2).
    T& get() const { return *m_ptr; }
    T* ptr() const RETURNS_NONNULL { return m_ptr; }
    T* operator->() const { return m_ptr; }
    operator T&() const { return *m_ptr; }

private:
    T* m_ptr;
};

template<typename T>
class GCKeepAlivePtr {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCKeepAlivePtr);
    WTF_MAKE_NONMOVABLE(GCKeepAlivePtr);
public:
    ALWAYS_INLINE GCKeepAlivePtr() = default;
    ALWAYS_INLINE GCKeepAlivePtr(std::nullptr_t) { }

    // type_identity_t: see GCKeepAliveRef.
    ALWAYS_INLINE GCKeepAlivePtr(std::type_identity_t<T>* pointer)
        : m_ptr(pointer)
    {
    }

    ALWAYS_INLINE ~GCKeepAlivePtr()
    {
        static_assert(IsGCAllocated<std::remove_cv_t<T>>, "GCKeepAlivePtr keeps GC objects alive; use RefPtr for reference-counted objects");
        gcKeepAliveHere(m_ptr);
    }

    // Like RefPtr's assignment, which releases the old object only here: the old pointer stays alive up to the
    // assignment.
    ALWAYS_INLINE GCKeepAlivePtr& operator=(std::type_identity_t<T>* pointer)
    {
        gcKeepAliveHere(m_ptr);
        m_ptr = pointer;
        return *this;
    }

    ALWAYS_INLINE GCKeepAlivePtr& operator=(std::nullptr_t)
    {
        gcKeepAliveHere(m_ptr);
        m_ptr = nullptr;
        return *this;
    }

    // Not LIFETIME_BOUND: see GCKeepAliveRef.
    T* get() const { return m_ptr; }
    operator T*() const { return m_ptr; }
    T& operator*() const { ASSERT(m_ptr); return *m_ptr; }
    T* operator->() const { return m_ptr; }
    bool operator!() const { return !m_ptr; }
    explicit operator bool() const { return !!m_ptr; }

private:
    T* m_ptr { nullptr };
};

template<typename T> requires IsGCAllocated<std::remove_cv_t<T>> GCKeepAliveRef(T&) -> GCKeepAliveRef<T>;
template<typename T, typename PtrTraits, typename RefDerefTraits> GCKeepAliveRef(const Ref<T, PtrTraits, RefDerefTraits>&) -> GCKeepAliveRef<T>;
template<typename T, typename PtrTraits> GCKeepAliveRef(const CheckedRef<T, PtrTraits>&) -> GCKeepAliveRef<T>;
template<typename T> GCKeepAlivePtr(T*) -> GCKeepAlivePtr<T>;

// keepAlive(e): a temporary keep-alive, destroyed at the end of the full-expression (the GC form of protect(e)).
template<typename T> requires IsGCAllocated<std::remove_cv_t<T>>
ALWAYS_INLINE GCKeepAliveRef<T> keepAlive(T& object) { return object; }
template<typename T> requires IsGCAllocated<std::remove_cv_t<T>>
ALWAYS_INLINE GCKeepAlivePtr<T> keepAlive(T* pointer) { return pointer; }
template<typename T, typename PtrTraits, typename RefDerefTraits>
ALWAYS_INLINE GCKeepAliveRef<T> keepAlive(const Ref<T, PtrTraits, RefDerefTraits>& reference) { return reference.get(); }
template<typename T, typename PtrTraits, typename RefDerefTraits>
ALWAYS_INLINE GCKeepAlivePtr<T> keepAlive(const RefPtr<T, PtrTraits, RefDerefTraits>& pointer) { return pointer.get(); }
template<typename T, typename PtrTraits>
ALWAYS_INLINE GCKeepAliveRef<T> keepAlive(const CheckedRef<T, PtrTraits>& reference) { return reference.get(); }
template<typename T, typename PtrTraits>
ALWAYS_INLINE GCKeepAlivePtr<T> keepAlive(const CheckedPtr<T, PtrTraits>& pointer) { return pointer.get(); }
template<typename T, typename WeakPtrImpl, typename PtrTraits>
ALWAYS_INLINE GCKeepAlivePtr<T> keepAlive(const WeakPtr<T, WeakPtrImpl, PtrTraits>& pointer) { return pointer.get(); }
template<typename T, typename WeakPtrImpl>
ALWAYS_INLINE GCKeepAliveRef<T> keepAlive(const WeakRef<T, WeakPtrImpl>& reference) { return reference.get(); }
template<typename T>
ALWAYS_INLINE GCKeepAliveRef<T> keepAlive(const GCKeepAliveRef<T>& reference) { return reference.get(); }
template<typename T>
ALWAYS_INLINE GCKeepAlivePtr<T> keepAlive(const GCKeepAlivePtr<T>& pointer) { return pointer.get(); }

// unpinned(ref): the object of a Ref that is about to go away, as a T& (INTERFACE-CHANGES P4-H2). The pin ends with
// the Ref; the object stays alive while the caller holds the reference (the conservative scan), like the T& that a
// node's create() returns. For a function that returns T& (or ExceptionOr<T&>) from a call that returns Ref<T>,
// where `return ref.get();` would be diagnosed as a reference to a temporary.
template<typename T, typename PtrTraits, typename RefDerefTraits> requires IsGCAllocated<std::remove_cv_t<T>>
ALWAYS_INLINE T& unpinned(Ref<T, PtrTraits, RefDerefTraits>&& reference) { return reference.get(); }

// A temporary smart pointer dies at the end of the full-expression anyway; keep what it points to with the result.
template<typename T, typename PtrTraits, typename RefDerefTraits> void keepAlive(Ref<T, PtrTraits, RefDerefTraits>&&) = delete;
template<typename T, typename PtrTraits, typename RefDerefTraits> void keepAlive(RefPtr<T, PtrTraits, RefDerefTraits>&&) = delete;

} // namespace WebCore

// In WTF, next to the overloads for Ref and RefPtr, and re-exported: the using-declarations in WTF's headers
// predate these overloads, and argument-dependent lookup does not search WTF for WebCore types.
namespace WTF {

template<typename T>
ALWAYS_INLINE Ref<T> protect(const WebCore::GCKeepAliveRef<T>& reference) { return Ref<T>(reference); }
template<typename T>
ALWAYS_INLINE RefPtr<T> protect(const WebCore::GCKeepAlivePtr<T>& pointer) { return RefPtr<T>(static_cast<T*>(pointer)); }

template<typename ExpectedType, typename ArgType>
inline bool is(const WebCore::GCKeepAliveRef<ArgType>& source) { return is<ExpectedType>(static_cast<ArgType&>(source)); }
template<typename ExpectedType, typename ArgType>
inline bool is(const WebCore::GCKeepAlivePtr<ArgType>& source) { return is<ExpectedType>(static_cast<ArgType*>(source)); }

} // namespace WTF

using WTF::is;
using WTF::protect;
