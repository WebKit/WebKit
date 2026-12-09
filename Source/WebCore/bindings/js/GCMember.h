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

#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/JSCellInlines.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMemberTraits.h>
#include <WebCore/GCOwnedRef.h>
#include <WebCore/GCPersistent.h>
#include <atomic>
#include <wtf/Locker.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>

namespace JSC {
class AbstractSlotVisitor;
}

namespace WebCore {

class GCOwner {
public:
    template<typename T> requires IsGCAllocated<T> GCOwner(const T& object)
        : m_cell(gcCell(object))
    {
    }

    GCOwner(const JSC::JSCell& cell)
        : m_cell(const_cast<JSC::JSCell*>(&cell))
    {
    }

    JSC::JSCell* cell() const { return m_cell; }
    JSC::Heap& heap() const { return *m_cell->heap(); }
    JSC::JSCellLock& lock() const { return m_cell->cellLock(); }
private:
    JSC::JSCell* m_cell; // NOLINT
};

#if ASSERT_ENABLED
WEBCORE_EXPORT bool gcCellIsLiveForDebugging(const JSC::JSCell*);
#endif

namespace GCMemberDetail {

static constexpr uintptr_t refCountedTag = 1;
static constexpr uintptr_t tagMask = refCountedTag;

template<typename T> ALWAYS_INLINE T* pointer(uintptr_t bits) { return std::bit_cast<T*>(bits & ~tagMask); }
ALWAYS_INLINE bool hasReferent(uintptr_t bits) { return bits & ~tagMask; }


template<typename T> ALWAYS_INLINE JSC::JSCell* gcCellForReferent(T& referent)
{
    if constexpr (GCMemberTraits<T>::kind == GCMemberKind::Dynamic || !IsGCAllocated<T>)
        return GCMemberTraits<T>::gcCellForGCObject(referent);
    else
        return gcCell(referent);
}

template<typename T> ALWAYS_INLINE bool isRefCountedBits(uintptr_t bits)
{
    constexpr auto kind = GCMemberTraits<T>::kind;
    if constexpr (kind == GCMemberKind::GCAllocated)
        return false;
    else if constexpr (kind == GCMemberKind::RefCounted)
        return true;
    else
        return bits & refCountedTag;
}

template<typename T> ALWAYS_INLINE uintptr_t encodeAndRef(T& referent)
{
    constexpr auto kind = GCMemberTraits<T>::kind;
    uintptr_t bits = std::bit_cast<uintptr_t>(&referent);
    ASSERT(!(bits & refCountedTag));
    if constexpr (kind == GCMemberKind::GCAllocated)
        return bits;
    else if constexpr (kind == GCMemberKind::RefCounted) {
        GCMemberTraits<T>::ref(referent);
        return bits;
    } else {
        if (GCMemberTraits<T>::isGCObject(referent))
            return bits;
        GCMemberTraits<T>::ref(referent);
        return bits | refCountedTag;
    }
}

template<typename T> ALWAYS_INLINE uintptr_t encodeAdopting(Ref<T>&& value)
{
    constexpr auto kind = GCMemberTraits<T>::kind;
    uintptr_t bits = std::bit_cast<uintptr_t>(value.ptr());
    ASSERT(!(bits & refCountedTag));
    if constexpr (kind == GCMemberKind::GCAllocated)
        return bits;
    else if constexpr (kind == GCMemberKind::RefCounted) {
        SUPPRESS_UNCOUNTED_LOCAL auto& leaked = value.leakRef();
        UNUSED_VARIABLE(leaked);
        return bits;
    } else {
        if (GCMemberTraits<T>::isGCObject(value.get()))
            return bits;
        SUPPRESS_UNCOUNTED_LOCAL auto& leaked = value.leakRef();
        UNUSED_VARIABLE(leaked);
        return bits | refCountedTag;
    }
}

template<typename T> ALWAYS_INLINE void derefBits(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind == GCMemberKind::GCAllocated)
        UNUSED_PARAM(bits);
    else {
        if (!hasReferent(bits) || !isRefCountedBits<T>(bits))
            return;
        auto* referent = pointer<T>(bits);
        if (isInGCDestructor()) [[unlikely]] {
            deferDeref(referent, [](void* object) {
                GCMemberTraits<T>::deref(*static_cast<T*>(object));
            });
            return;
        }
        GCMemberTraits<T>::deref(*referent);
    }
}

template<typename T> ALWAYS_INLINE bool isGCReferentBits(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind == GCMemberKind::RefCounted)
        return false;
    else
        return hasReferent(bits) && !isRefCountedBits<T>(bits);
}

template<typename T, typename Visitor> constexpr void assertTraitDoesNotVisitRefCountedReferents()
{
    static_assert(!requires(Visitor& visitor, T& referent) { GCMemberTraits<T>::visitRefCounted(visitor, referent); },
        "GCMember takes no lock for refcounted referents (Phase 4 H7): a visitRefCounted() that reads the referent "
        "on the GC thread needs the owner's cell lock in GCMember::set/visit and in GCMemberVector, and a write "
        "barrier for refcounted stores, again");
}

template<typename T, typename Visitor> ALWAYS_INLINE void visitBits(Visitor& visitor, uintptr_t bits)
{
    if (isGCReferentBits<T>(bits))
        visitor.appendUnbarriered(gcCellForReferent(*pointer<T>(bits)));
}

#if ASSERT_ENABLED
template<typename T> ALWAYS_INLINE void checkReferentIsLive(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind != GCMemberKind::RefCounted) {
        if (hasReferent(bits) && !isRefCountedBits<T>(bits))
            RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not dereference edges to other GC cells");
    }
}
#endif

} // namespace GCMemberDetail

template<typename T>
class GCMember {
    WTF_MAKE_NONCOPYABLE(GCMember);
public:
    GCMember() = default;
    GCMember(GCOwner owner, T* value) { set(owner, value); }

    ~GCMember() { GCMemberDetail::derefBits<T>(m_bits); }

    T* get() const
    {
#if ASSERT_ENABLED
        GCMemberDetail::checkReferentIsLive<T>(m_bits);
#endif
        return GCMemberDetail::pointer<T>(m_bits);
    }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }
    explicit operator bool() const { return GCMemberDetail::hasReferent(m_bits); }
    RefPtr<T> copyRef() const requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated) { return get(); }

    void set(GCOwner owner, T* value)
    {
        uintptr_t newBits = value ? GCMemberDetail::encodeAndRef(*value) : 0;
        uintptr_t oldBits = m_bits;
        storeBits(newBits);
        if (GCMemberDetail::isGCReferentBits<T>(newBits))
            owner.heap().writeBarrier(owner.cell());
        GCMemberDetail::derefBits<T>(oldBits);
    }
    void set(GCOwner owner, T& value) { set(owner, &value); }
    void set(GCOwner owner, RefPtr<T>&& value) requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated) { set(owner, value.get()); }
    void set(GCOwner owner, Ref<T>&& value) requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated) { set(owner, value.ptr()); }
    template<typename U> requires (!std::is_same_v<U, T> && std::is_convertible_v<U*, T*> && GCMemberTraits<T>::kind != GCMemberKind::GCAllocated && GCMemberTraits<U>::kind != GCMemberKind::GCAllocated)
    void set(GCOwner owner, Ref<U>&& value) { set(owner, value.ptr()); }
    void clear(GCOwner owner) { set(owner, nullptr); }

    template<typename Visitor> void visit(Visitor& visitor, GCOwner owner) const
    {
        GCMemberDetail::assertTraitDoesNotVisitRefCountedReferents<T, Visitor>();
        UNUSED_PARAM(owner);
        if constexpr (GCMemberTraits<T>::kind == GCMemberKind::RefCounted)
            UNUSED_PARAM(visitor);
        else
            GCMemberDetail::visitBits<T>(visitor, loadBits());
    }

private:

    void storeBits(uintptr_t bits) { std::atomic_ref<uintptr_t>(m_bits).store(bits, std::memory_order_relaxed); }
    uintptr_t loadBits() const { return std::atomic_ref<uintptr_t>(const_cast<uintptr_t&>(m_bits)).load(std::memory_order_relaxed); }

    uintptr_t m_bits { 0 };
};

template<typename T>
class GCMemberVector {
    WTF_MAKE_NONCOPYABLE(GCMemberVector);
public:
    GCMemberVector() = default;
    ~GCMemberVector() { derefAll(m_items); }

    void append(GCOwner owner, T& value)
    {
        uintptr_t bits = GCMemberDetail::encodeAndRef(value);
        withLockIfVisited(owner, [&] {
            m_items.append(bits);
        });
        if (GCMemberDetail::isGCReferentBits<T>(bits))
            owner.heap().writeBarrier(owner.cell());
    }

    void set(GCOwner owner, const Vector<Ref<T>>& values) requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated)
    {
        auto newItems = WTF::map(values, [](auto& value) {
            return GCMemberDetail::encodeAndRef(value.get());
        });
        Vector<uintptr_t> oldItems;
        withLockIfVisited(owner, [&] {
            oldItems = std::exchange(m_items, WTF::move(newItems));
        });
        barrierIfAnyGCReferent(owner);
        derefAll(oldItems);
    }

    void set(GCOwner owner, const Vector<GCPersistent<T>>& values)
    {
        auto newItems = WTF::map(values, [](auto& value) {
            ASSERT(value);
            return GCMemberDetail::encodeAndRef(*value);
        });
        Vector<uintptr_t> oldItems;
        withLockIfVisited(owner, [&] {
            oldItems = std::exchange(m_items, WTF::move(newItems));
        });
        barrierIfAnyGCReferent(owner);
        derefAll(oldItems);
    }

    void set(GCOwner owner, Vector<Ref<T>>&& values) requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated)
    {
        auto adoptedValues = WTF::move(values);
        auto newItems = WTF::map(WTF::move(adoptedValues), [](Ref<T>&& value) {
            return GCMemberDetail::encodeAdopting(WTF::move(value));
        });
        Vector<uintptr_t> oldItems;
        withLockIfVisited(owner, [&] {
            oldItems = std::exchange(m_items, WTF::move(newItems));
        });
        barrierIfAnyGCReferent(owner);
        derefAll(oldItems);
    }

    void set(GCOwner owner, std::span<T* const> values)
    {
        Vector<uintptr_t> newItems;
        newItems.reserveInitialCapacity(values.size());
        for (auto* value : values)
            newItems.append(GCMemberDetail::encodeAndRef(*value));
        Vector<uintptr_t> oldItems;
        withLockIfVisited(owner, [&] {
            oldItems = std::exchange(m_items, WTF::move(newItems));
        });
        barrierIfAnyGCReferent(owner);
        derefAll(oldItems);
    }

    void clear(GCOwner owner)
    {
        Vector<uintptr_t> oldItems;
        withLockIfVisited(owner, [&] {
            oldItems = std::exchange(m_items, { });
        });
        derefAll(oldItems);
    }

    void insert(GCOwner owner, size_t index, T& value)
    {
        uintptr_t bits = GCMemberDetail::encodeAndRef(value);
        withLockIfVisited(owner, [&] {
            m_items.insert(index, bits);
        });
        if (GCMemberDetail::isGCReferentBits<T>(bits))
            owner.heap().writeBarrier(owner.cell());
    }

    bool removeFirst(GCOwner owner, T& value)
    {
        auto index = find(value);
        if (index == notFound)
            return false;
        removeAt(owner, index);
        return true;
    }

    void removeAt(GCOwner owner, size_t index)
    {
        uintptr_t removedBits = m_items[index];
        withLockIfVisited(owner, [&] {
            m_items.removeAt(index);
        });
        GCMemberDetail::derefBits<T>(removedBits);
    }

    void moveTo(GCOwner owner, size_t oldPosition, size_t newPosition)
    {
        withLockIfVisited(owner, [&] {
            m_items.moveTo(oldPosition, newPosition);
        });
    }

    size_t find(const T& value) const
    {
        return m_items.findIf([&](uintptr_t bits) { return GCMemberDetail::pointer<T>(bits) == &value; });
    }
    bool contains(const T& value) const { return find(value) != notFound; }

    size_t size() const { return m_items.size(); }
    size_t capacity() const { return m_items.capacity(); }
    bool isEmpty() const { return m_items.isEmpty(); }
    T& operator[](size_t i) const { return *at(i); }
    T* at(size_t i) const
    {
#if ASSERT_ENABLED
        GCMemberDetail::checkReferentIsLive<T>(m_items[i]);
#endif
        return GCMemberDetail::pointer<T>(m_items[i]);
    }

    class iterator {
    public:
        iterator(const Vector<uintptr_t>& items, size_t index)
            : m_items(&items)
            , m_index(index)
        {
        }

        T& operator*() const
        {
#if ASSERT_ENABLED
            GCMemberDetail::checkReferentIsLive<T>((*m_items)[m_index]);
#endif
            return *GCMemberDetail::pointer<T>((*m_items)[m_index]);
        }
        T* operator->() const
        {
#if ASSERT_ENABLED
            GCMemberDetail::checkReferentIsLive<T>((*m_items)[m_index]);
#endif
            return GCMemberDetail::pointer<T>((*m_items)[m_index]);
        }
        iterator& operator++() { ++m_index; return *this; }
        bool operator==(const iterator&) const = default;
    private:
        const Vector<uintptr_t>* m_items;
        size_t m_index;
    };
    iterator begin() const { return iterator { m_items, 0 }; }
    iterator end() const { return iterator { m_items, m_items.size() }; }

    Vector<Ref<T>> toRefVector() const requires (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated)
    {
        return WTF::map(m_items, [](uintptr_t bits) {
            return Ref { *GCMemberDetail::pointer<T>(bits) };
        });
    }

    Vector<GCPersistent<T>> toPersistentVector() const
    {
        return WTF::map(m_items, [](uintptr_t bits) {
            return GCPersistent<T> { *GCMemberDetail::pointer<T>(bits) };
        });
    }

    template<typename Visitor> void visit(Visitor& visitor, GCOwner owner) const
    {
        GCMemberDetail::assertTraitDoesNotVisitRefCountedReferents<T, Visitor>();
        if constexpr (!isVisited) {
            UNUSED_PARAM(visitor);
            UNUSED_PARAM(owner);
        } else {
            Locker locker { owner.lock() };
            for (auto bits : m_items)
                GCMemberDetail::visitBits<T>(visitor, bits);
        }
    }

private:
    static constexpr bool isVisited = GCMemberTraits<T>::kind != GCMemberKind::RefCounted;

    template<typename Functor> void withLockIfVisited(GCOwner owner, NOESCAPE const Functor& functor)
    {
        if constexpr (isVisited) {
            Locker locker { owner.lock() };
            functor();
        } else {
            UNUSED_PARAM(owner);
            functor();
        }
    }

    void barrierIfAnyGCReferent(GCOwner owner)
    {
        if constexpr (GCMemberTraits<T>::kind == GCMemberKind::GCAllocated) {
            if (!m_items.isEmpty())
                owner.heap().writeBarrier(owner.cell());
        } else if constexpr (GCMemberTraits<T>::kind == GCMemberKind::Dynamic) {
            if (m_items.containsIf([](uintptr_t bits) { return GCMemberDetail::isGCReferentBits<T>(bits); }))
                owner.heap().writeBarrier(owner.cell());
        } else
            UNUSED_PARAM(owner);
    }

    static void derefAll(const Vector<uintptr_t>& items)
    {
        if constexpr (GCMemberTraits<T>::kind != GCMemberKind::GCAllocated) {
            for (auto bits : items)
                GCMemberDetail::derefBits<T>(bits);
        } else
            UNUSED_PARAM(items);
    }

    Vector<uintptr_t> m_items;
};

} // namespace WebCore
