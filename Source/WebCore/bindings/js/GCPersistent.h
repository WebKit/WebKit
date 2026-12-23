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

#include <WebCore/GCMemberTraits.h>
#include <bit>
#include <concepts>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>
#include <wtf/Compiler.h>
#include <wtf/GetPtr.h>
#include <wtf/HashTraits.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/TypeTraits.h>

namespace WebCore {

WEBCORE_EXPORT JSC::JSCell** gcPersistentAllocate(JSC::JSCell*);
WEBCORE_EXPORT void gcPersistentDeallocate(JSC::JSCell**);
WEBCORE_EXPORT JSC::JSCell** gcPersistentCopy(JSC::JSCell** existingSlot);
WEBCORE_EXPORT void gcPersistentWrite(JSC::JSCell**& slot, JSC::JSCell* newCell);
WEBCORE_EXPORT void deferDeref(void*, void (*deref)(void*));

template<typename T>
class GCPersistent {
    using BareT = std::remove_cv_t<T>;
public:
    GCPersistent() = default;
    GCPersistent(std::nullptr_t) { }

    GCPersistent(const GCPersistent& other)
    {
        assertValidTarget();
        if (other.m_slot) {
            m_ptr = other.m_ptr;
            m_slot = gcPersistentCopy(other.m_slot);
        } else if (other.isHashTableDeletedValue())
            m_ptr = deletedValuePtr();
        else if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic) {
            if (other.m_ptr) {
                m_ptr = other.m_ptr;
                GCMemberTraits<BareT>::ref(*const_cast<BareT*>(m_ptr));
            }
        }
    }

    GCPersistent(GCPersistent&& other)
        : m_ptr(std::exchange(other.m_ptr, nullptr))
        , m_slot(std::exchange(other.m_slot, nullptr))
    {
    }

    GCPersistent(T* ptr)
    {
        assertValidTarget();
        if (ptr) {
            m_ptr = ptr;
            m_slot = acquireFromRaw(ptr);
        }
    }

    GCPersistent(T& ref)
        : GCPersistent(&ref)
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent(const Ref<U, PtrTraits, RefDerefTraits>& ref)
        : GCPersistent(ref.ptr())
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent(Ref<U, PtrTraits, RefDerefTraits>&& ref)
        : GCPersistent(ref.ptr())
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent(const RefPtr<U, PtrTraits, RefDerefTraits>& ptr)
        : GCPersistent(ptr.get())
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent(RefPtr<U, PtrTraits, RefDerefTraits>&& ptr)
        : GCPersistent(ptr.get())
    {
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCPersistent(const GCPersistent<U>& other)
    {
        assertValidTarget();
        if (other.m_slot) {
            m_ptr = other.m_ptr;
            m_slot = gcPersistentCopy(other.m_slot);
        } else if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic) {
            if (other.m_ptr && !other.isHashTableDeletedValue()) {
                m_ptr = other.m_ptr;
                GCMemberTraits<BareT>::ref(*const_cast<BareT*>(m_ptr));
            }
        }
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCPersistent(GCPersistent<U>&& other)
        : m_ptr(std::exchange(other.m_ptr, nullptr))
        , m_slot(std::exchange(other.m_slot, nullptr))
    {
        assertValidTarget();
    }

    GCPersistent(WTF::HashTableDeletedValueType)
        : m_ptr(deletedValuePtr())
    {
    }

    GCPersistent(WTF::HashTableEmptyValueType)
    {
    }

    ~GCPersistent()
    {
        assertValidTarget();
        T* oldPtr = std::exchange(m_ptr, nullptr);
        JSC::JSCell** oldSlot = std::exchange(m_slot, nullptr);
        releaseOld(oldPtr, oldSlot);
    }

    GCPersistent& operator=(const GCPersistent& other)
    {
        assignFromPersistent(other);
        return *this;
    }

    GCPersistent& operator=(GCPersistent&& other)
    {
        assertValidTarget();
        if (this == &other)
            return *this;
        T* oldPtr = m_ptr;
        JSC::JSCell** oldSlot = m_slot;
        m_ptr = std::exchange(other.m_ptr, nullptr);
        m_slot = std::exchange(other.m_slot, nullptr);
        releaseOld(oldPtr, oldSlot);
        return *this;
    }

    GCPersistent& operator=(std::nullptr_t)
    {
        clear();
        return *this;
    }

    GCPersistent& operator=(T* ptr)
    {
        assignRaw(ptr);
        return *this;
    }

    GCPersistent& operator=(T& ref)
    {
        assignRaw(&ref);
        return *this;
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCPersistent& operator=(const GCPersistent<U>& other)
    {
        assignFromPersistent(other);
        return *this;
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCPersistent& operator=(GCPersistent<U>&& other)
    {
        assertValidTarget();
        if (static_cast<const void*>(this) == static_cast<const void*>(&other))
            return *this;
        T* oldPtr = m_ptr;
        JSC::JSCell** oldSlot = m_slot;
        m_ptr = std::exchange(other.m_ptr, nullptr);
        m_slot = std::exchange(other.m_slot, nullptr);
        releaseOld(oldPtr, oldSlot);
        return *this;
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent& operator=(RefPtr<U, PtrTraits, RefDerefTraits>&& ptr)
    {
        assignRaw(ptr.get());
        return *this;
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    GCPersistent& operator=(Ref<U, PtrTraits, RefDerefTraits>&& ref)
    {
        assignRaw(ref.ptr());
        return *this;
    }

    ALWAYS_INLINE T* get() const { return m_ptr; }
    ALWAYS_INLINE T* operator->() const { ASSERT(m_ptr && !isHashTableDeletedValue()); return m_ptr; }
    ALWAYS_INLINE T& operator*() const { ASSERT(m_ptr && !isHashTableDeletedValue()); return *m_ptr; }

    ALWAYS_INLINE explicit operator bool() const { return !!m_ptr; }
    ALWAYS_INLINE bool operator!() const { return !m_ptr; }

    ALWAYS_INLINE void clear()
    {
        assertValidTarget();
        T* oldPtr = std::exchange(m_ptr, nullptr);
        JSC::JSCell** oldSlot = std::exchange(m_slot, nullptr);
        releaseOld(oldPtr, oldSlot);
    }

    ALWAYS_INLINE RefPtr<T> copyRef() const requires (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic) { return m_ptr; }
    template<typename U = T> requires (std::is_same_v<U, T> && std::is_same_v<std::remove_cv_t<U>, EventTarget>)
    ALWAYS_INLINE operator RefPtr<U>() const { return m_ptr; }
    ALWAYS_INLINE RefPtr<T> release() requires (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    {
        RefPtr<T> result = m_ptr;
        clear();
        return result;
    }
    ALWAYS_INLINE Ref<T> releaseNonNull() requires (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic)
    {
        ASSERT(m_ptr && !isHashTableDeletedValue());
        Ref<T> result = *m_ptr;
        clear();
        return result;
    }

    void swap(GCPersistent& other)
    {
        std::swap(m_ptr, other.m_ptr);
        std::swap(m_slot, other.m_slot);
    }

    bool isHashTableDeletedValue() const { return isDeletedPtr(m_ptr); }
    bool isHashTableEmptyValue() const { return !m_ptr; }

private:
    template<typename> friend class GCPersistent;

    static constexpr void assertValidTarget()
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCMemberTraits<BareT>::kind != GCMemberKind::RefCounted,
            "GCPersistent<T> target must have GCAllocated or Dynamic GCMemberTraits");
    }

    static ALWAYS_INLINE T* deletedValuePtr()
    {
        return std::bit_cast<T*>(static_cast<uintptr_t>(-1));
    }

    static ALWAYS_INLINE bool isDeletedPtr(T* ptr)
    {
        return ptr == deletedValuePtr();
    }

    static ALWAYS_INLINE JSC::JSCell* gcCellForReferent(const BareT& referent)
    {
        if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic || !IsGCAllocated<BareT>)
            return GCMemberTraits<BareT>::gcCellForGCObject(referent);
        else
            return gcCell(referent);
    }

    static ALWAYS_INLINE JSC::JSCell** acquireFromRaw(T* ptr)
    {
        if (!ptr)
            return nullptr;
        if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::GCAllocated)
            return gcPersistentAllocate(gcCellForReferent(*ptr));
        else {
            if (GCMemberTraits<BareT>::isGCObject(*ptr))
                return gcPersistentAllocate(gcCellForReferent(*ptr));
            GCMemberTraits<BareT>::ref(*const_cast<BareT*>(ptr));
            return nullptr;
        }
    }

    static ALWAYS_INLINE void derefDynamicNonGC(T* ptr)
    {
        ASSERT(ptr && !isDeletedPtr(ptr));
        auto* raw = const_cast<BareT*>(ptr);
        if (isInGCDestructor()) [[unlikely]] {
            deferDeref(raw, [](void* object) {
                GCMemberTraits<BareT>::deref(*static_cast<BareT*>(object));
            });
            return;
        }
        GCMemberTraits<BareT>::deref(*raw);
    }

    static ALWAYS_INLINE void releaseOld(T* oldPtr, JSC::JSCell** oldSlot)
    {
        if (oldSlot) {
            gcPersistentDeallocate(oldSlot);
            return;
        }
        if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic) {
            if (oldPtr && !isDeletedPtr(oldPtr))
                derefDynamicNonGC(oldPtr);
        } else
            UNUSED_PARAM(oldPtr);
    }

    void assignRaw(T* newPtr)
    {
        assertValidTarget();
        if (m_ptr == newPtr)
            return;

        if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::GCAllocated) {
            if (m_slot && newPtr) {
                m_ptr = newPtr;
                gcPersistentWrite(m_slot, gcCellForReferent(*newPtr));
                return;
            }
            auto* oldSlot = std::exchange(m_slot, nullptr);
            if (newPtr) {
                m_slot = gcPersistentAllocate(gcCellForReferent(*newPtr));
                m_ptr = newPtr;
            } else
                m_ptr = nullptr;
            if (oldSlot)
                gcPersistentDeallocate(oldSlot);
        } else {
            if (m_slot && newPtr && GCMemberTraits<BareT>::isGCObject(*newPtr)) {
                m_ptr = newPtr;
                gcPersistentWrite(m_slot, gcCellForReferent(*newPtr));
                return;
            }
            T* oldPtr = m_ptr;
            JSC::JSCell** oldSlot = m_slot;
            JSC::JSCell** newSlot = acquireFromRaw(newPtr);
            m_ptr = newPtr;
            m_slot = newSlot;
            releaseOld(oldPtr, oldSlot);
        }
    }

    template<typename U>
    void assignFromPersistent(const GCPersistent<U>& other)
    {
        assertValidTarget();
        if (m_ptr == other.m_ptr)
            return;
        if (m_slot && other.m_slot) {
            m_ptr = other.m_ptr;
            gcPersistentWrite(m_slot, *other.m_slot);
            return;
        }
        T* oldPtr = m_ptr;
        JSC::JSCell** oldSlot = m_slot;
        T* newPtr = nullptr;
        JSC::JSCell** newSlot = nullptr;
        if (other.m_slot) {
            newPtr = other.m_ptr;
            newSlot = gcPersistentCopy(other.m_slot);
        } else if (other.isHashTableDeletedValue())
            newPtr = deletedValuePtr();
        else if constexpr (GCMemberTraits<BareT>::kind == GCMemberKind::Dynamic) {
            if (other.m_ptr) {
                newPtr = other.m_ptr;
                GCMemberTraits<BareT>::ref(*const_cast<BareT*>(newPtr));
            }
        }
        m_ptr = newPtr;
        m_slot = newSlot;
        releaseOld(oldPtr, oldSlot);
    }

    T* m_ptr { nullptr };
    JSC::JSCell** m_slot { nullptr };
};

template<typename T>
GCPersistent(T*) -> GCPersistent<T>;

template<typename T>
GCPersistent(T&) -> GCPersistent<T>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::Dynamic)
GCPersistent(const Ref<T, PtrTraits, RefDerefTraits>&) -> GCPersistent<T>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::Dynamic)
GCPersistent(Ref<T, PtrTraits, RefDerefTraits>&&) -> GCPersistent<T>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::Dynamic)
GCPersistent(const RefPtr<T, PtrTraits, RefDerefTraits>&) -> GCPersistent<T>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (GCMemberTraits<std::remove_cv_t<T>>::kind == GCMemberKind::Dynamic)
GCPersistent(RefPtr<T, PtrTraits, RefDerefTraits>&&) -> GCPersistent<T>;

template<typename T, typename U>
inline bool operator==(const GCPersistent<T>& a, const GCPersistent<U>& b)
{
    return a.get() == b.get();
}

template<typename T, typename U>
inline bool operator==(const GCPersistent<T>& a, const U* b)
{
    return a.get() == b;
}

template<typename T>
inline bool operator==(const GCPersistent<T>& a, std::nullptr_t)
{
    return !a;
}

} // namespace WebCore

namespace WTF {

template<typename ExpectedType, typename ArgType>
inline bool is(WebCore::GCPersistent<ArgType>& source)
{
    auto* pointer = source.get();
    return is<ExpectedType>(pointer);
}

template<typename ExpectedType, typename ArgType>
inline bool is(const WebCore::GCPersistent<ArgType>& source)
{
    auto* pointer = source.get();
    return is<ExpectedType>(pointer);
}

template<typename... ExpectedTypes, typename ArgType>
inline bool isAnyOf(WebCore::GCPersistent<ArgType>& source)
{
    auto* pointer = source.get();
    return isAnyOf<ExpectedTypes...>(pointer);
}

template<typename... ExpectedTypes, typename ArgType>
inline bool isAnyOf(const WebCore::GCPersistent<ArgType>& source)
{
    auto* pointer = source.get();
    return isAnyOf<ExpectedTypes...>(pointer);
}

template<typename Target, typename Source>
inline match_constness_t<Source, Target>* downcast(WebCore::GCPersistent<Source>& source)
{
    auto* pointer = source.get();
    return downcast<Target>(pointer);
}

template<typename Target, typename Source>
inline match_constness_t<Source, Target>* downcast(const WebCore::GCPersistent<Source>& source)
{
    auto* pointer = source.get();
    return downcast<Target>(pointer);
}

template<typename Target, typename Source>
inline match_constness_t<Source, Target>* dynamicDowncast(WebCore::GCPersistent<Source>& source)
{
    auto* pointer = source.get();
    return dynamicDowncast<Target>(pointer);
}

template<typename Target, typename Source>
inline match_constness_t<Source, Target>* dynamicDowncast(const WebCore::GCPersistent<Source>& source)
{
    auto* pointer = source.get();
    return dynamicDowncast<Target>(pointer);
}

template<typename T> requires (WebCore::GCMemberTraits<std::remove_cv_t<T>>::kind == WebCore::GCMemberKind::Dynamic)
ALWAYS_INLINE RefPtr<T> protect(const WebCore::GCPersistent<T>& persistent)
{
    return persistent.copyRef();
}

template<typename T>
struct GetPtrHelper<WebCore::GCPersistent<T>> {
    using PtrType = T*;
    using UnderlyingType = T;
    static T* getPtr(const WebCore::GCPersistent<T>& p) { return const_cast<T*>(p.get()); }
};

template<typename T>
struct IsSmartPtr<WebCore::GCPersistent<T>> {
    static constexpr bool value = true;
    static constexpr bool isNullable = true;
};

template<typename P>
struct GCPersistentHashTraits : SimpleClassHashTraits<WebCore::GCPersistent<P>> {
    static constexpr bool emptyValueIsZero = true;
    static P* emptyValue() { return nullptr; }

    template<typename>
    static void constructEmptyValue(WebCore::GCPersistent<P>& slot)
    {
        new (NotNull, std::addressof(slot)) WebCore::GCPersistent<P>();
    }

    static constexpr bool hasIsEmptyValueFunction = true;
    static bool isEmptyValue(const WebCore::GCPersistent<P>& value) { return value.isHashTableEmptyValue(); }

    using PeekType = P*;
    static PeekType peek(const WebCore::GCPersistent<P>& value) { return const_cast<PeekType>(value.get()); }
    static PeekType peek(P* value) { return value; }

    using TakeType = WebCore::GCPersistent<P>;
    static TakeType take(WebCore::GCPersistent<P>&& value) { return isEmptyValue(value) ? nullptr : WebCore::GCPersistent<P>(WTF::move(value)); }
};

template<typename P>
struct HashTraits<WebCore::GCPersistent<P>> : GCPersistentHashTraits<P> { };

template<typename P>
struct PtrHash<WebCore::GCPersistent<P>> : PtrHashBase<WebCore::GCPersistent<P>, IsSmartPtr<WebCore::GCPersistent<P>>::value> {
    static constexpr bool safeToCompareToEmptyOrDeleted = false;
};

template<typename P>
struct DefaultHash<WebCore::GCPersistent<P>> : PtrHash<WebCore::GCPersistent<P>> { };

} // namespace WTF
