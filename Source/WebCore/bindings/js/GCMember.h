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
#include <WebCore/GCOwnedRef.h>
#include <atomic>
#include <wtf/Locker.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>

namespace JSC {
class AbstractSlotVisitor;
}

namespace WebCore {

class EventTarget;
class TreeScope;
class WindowProxy;

// Who owns the slot: a GC DOM object, or a plain JS cell (JSDOMWindowBase for window.event).
class GCOwner {
public:
    template<typename T> requires IsGCAllocated<T> GCOwner(const T& object) : m_cell(gcCell(object)) { }
    GCOwner(const JSC::JSCell& cell) : m_cell(const_cast<JSC::JSCell*>(&cell)) { }
    JSC::JSCell* cell() const { return m_cell; }
    JSC::Heap& heap() const { return *m_cell->heap(); }
    JSC::JSCellLock& lock() const { return m_cell->cellLock(); }
private:
    JSC::JSCell* m_cell;
};

enum class GCMemberKind : uint8_t { GC, RefCounted, Dynamic };

// Kinds:
//  GC:         the referent is a GC object. Traced; no ref counting.
//  RefCounted: the referent is ref counted. Ref'd, never visited: the GC thread does not
//              read a refcounted referent, or even the member's bits for the RefCounted kind.
//  Dynamic:    either, decided per store while the referent is alive (isGCObject()); a
//              refcounted referent is tagged with bit 0 (refCountedTag) so that the destructor's
//              deref and the visitor never read the (possibly destroyed) referent to decide.
//
// No lock (Phase 4 H7). Stores and the GC thread's loads of a member's bits are relaxed atomics,
// a GC referent is barriered after the store, and a refcounted referent is invisible to the GC,
// so the mutator may deref (and destroy) an old refcounted referent while a visitor holds its
// stale bits. A trait must therefore not define a visitRefCounted() that reads the referent on the
// GC thread (static_asserted by GCMember::visit and GCMemberVector::visit): doing so needs the owner's cell lock
// in GCMember::set/visit and in every GCMemberVector mutation again, and a barrier for refcounted
// stores (see the history of this file before H7).
//
// T must be complete wherever a GCMember<T> member function is instantiated.
template<typename T> struct GCMemberTraits {
    static constexpr GCMemberKind kind = IsGCAllocated<T> ? GCMemberKind::GC : GCMemberKind::RefCounted;
    static void ref(T& object) { object.ref(); }
    static void deref(T& object) { object.deref(); }
};

// EventTarget is a mixed hierarchy forever (XHR, MessagePort, Window stay refcounted).
// A GC-allocated EventTarget must have its EventTarget subobject at offset 0 of its GC root,
// so that its cell is (EventTarget*) - 16 (asserted by GC EventTarget constructors). Every node is
// a GC object, so a refcounted target reports nothing.
template<> struct GCMemberTraits<EventTarget> {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    template<typename U = EventTarget> static bool isGCObject(const U& target) { return target.isGCAllocatedEventTarget(); }
    static JSC::JSCell* gcCellForGCObject(const EventTarget& target) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&target) - 16); }
    WEBCORE_EXPORT static void ref(EventTarget&);
    WEBCORE_EXPORT static void deref(EventTarget&);
};

// Phase 3 audit (spec §7 P12): window -> document must be traced from the window cell, or weak.
template<> struct GCMemberTraits<WindowProxy> {
    static constexpr GCMemberKind kind = GCMemberKind::RefCounted;
    template<typename U = WindowProxy> static void ref(U& object) { object.ref(); }
    template<typename U = WindowProxy> static void deref(U& object) { object.deref(); }
};

// TreeScope is a base of Document and ShadowRoot, at this offset from the start of either, so its cell
// is (TreeScope*) - treeScopeOffsetInRoot - 16 (phase3-spec §2.2; RELEASE_ASSERTed by both TreeScope
// constructors).
// sizeof(ContainerNode) in GC mode (Node is 88 bytes without the ScriptWrappable slot, phase3-spec §3.1; Debug builds add
// EventTarget's assertion-only state, as do ASan builds: both have security assertions). Static_asserted in TreeScope.cpp.
#if ASSERT_ENABLED || !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
inline constexpr ptrdiff_t treeScopeOffsetInRoot = 112;
#else
inline constexpr ptrdiff_t treeScopeOffsetInRoot = 104;
#endif
template<> struct GCMemberTraits<TreeScope> {
    static constexpr GCMemberKind kind = GCMemberKind::GC;
    static JSC::JSCell* gcCellForGCObject(const TreeScope& treeScope) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&treeScope) - treeScopeOffsetInRoot - 16); }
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
    if constexpr (kind == GCMemberKind::GC)
        return false;
    else if constexpr (kind == GCMemberKind::RefCounted)
        return true;
    else
        return bits & refCountedTag;
}

// Encodes a referent; takes a ref if it is refcounted.
template<typename T> ALWAYS_INLINE uintptr_t encodeAndRef(T& referent)
{
    constexpr auto kind = GCMemberTraits<T>::kind;
    uintptr_t bits = std::bit_cast<uintptr_t>(&referent);
    ASSERT(!(bits & refCountedTag));
    if constexpr (kind == GCMemberKind::GC)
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

// Encodes a referent, taking over the reference `value` holds if the referent is refcounted.
// A GC referent's pin is released when `value` goes out of scope.
template<typename T> ALWAYS_INLINE uintptr_t encodeAdopting(Ref<T>&& value)
{
    constexpr auto kind = GCMemberTraits<T>::kind;
    uintptr_t bits = std::bit_cast<uintptr_t>(value.ptr());
    ASSERT(!(bits & refCountedTag));
    if constexpr (kind == GCMemberKind::GC)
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

// Releases a ref taken by encodeAndRef. Deferred while in a GC destructor (D11).
template<typename T> ALWAYS_INLINE void derefBits(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind == GCMemberKind::GC)
        UNUSED_PARAM(bits);
    else {
        if (!hasReferent(bits) || !isRefCountedBits<T>(bits))
            return;
        auto* referent = pointer<T>(bits);
        if (isInGCDestructor()) [[unlikely]] {
            deferDeref(referent, [](void* object) { GCMemberTraits<T>::deref(*static_cast<T*>(object)); });
            return;
        }
        GCMemberTraits<T>::deref(*referent);
    }
}

// True if the bits name a GC referent: a store of them must be followed by a write barrier on the
// owner, and the visitor appends the referent's cell.
template<typename T> ALWAYS_INLINE bool isGCReferentBits(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind == GCMemberKind::RefCounted)
        return false;
    else
        return hasReferent(bits) && !isRefCountedBits<T>(bits);
}

// Instantiated by GCMember::visit and GCMemberVector::visit (see GCMemberTraits).
template<typename T, typename Visitor> constexpr void assertTraitDoesNotVisitRefCountedReferents()
{
    static_assert(!requires(Visitor& visitor, T& referent) { GCMemberTraits<T>::visitRefCounted(visitor, referent); },
        "GCMember takes no lock for refcounted referents (Phase 4 H7): a visitRefCounted() that reads the referent "
        "on the GC thread needs the owner's cell lock in GCMember::set/visit and in GCMemberVector, and a write "
        "barrier for refcounted stores, again");
}

// GC thread, no lock. Reads nothing but `bits`: a refcounted referent may already be destroyed.
template<typename T, typename Visitor> ALWAYS_INLINE void visitBits(Visitor& visitor, uintptr_t bits)
{
    if (isGCReferentBits<T>(bits))
        visitor.appendUnbarriered(gcCellForReferent(*pointer<T>(bits)));
}

#if ASSERT_ENABLED
template<typename T> ALWAYS_INLINE void checkReferentIsLive(uintptr_t bits)
{
    if constexpr (GCMemberTraits<T>::kind != GCMemberKind::RefCounted) {
        if (hasReferent(bits) && !isRefCountedBits<T>(bits) && isInGCDestructor())
            RELEASE_ASSERT(gcCellIsLiveForDebugging(gcCellForReferent(*pointer<T>(bits))));
    }
}
#endif

} // namespace GCMemberDetail

// A traced member of a GC object (or of a JS cell). Pin-free by construction.
template<typename T>
class GCMember {
    WTF_MAKE_NONCOPYABLE(GCMember);
public:
    GCMember() = default; // all-zero: valid in a zeroed body
    GCMember(GCOwner owner, T* value) { set(owner, value); } // barriered (constructors too)

    // GC: nothing. RefCounted/Dynamic-not-GC: deref, deferred (deferDeref) if isInGCDestructor().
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
    RefPtr<T> copyRef() const { return get(); } // A pin, for a GC referent.

    void set(GCOwner owner, T* value)
    {
        uintptr_t newBits = value ? GCMemberDetail::encodeAndRef(*value) : 0;
        uintptr_t oldBits = m_bits; // only the mutator writes
        storeBits(newBits);
        // Store-then-barrier, for GC referents only: a refcounted referent adds no edge the GC follows.
        if (GCMemberDetail::isGCReferentBits<T>(newBits))
            owner.heap().writeBarrier(owner.cell());
        GCMemberDetail::derefBits<T>(oldBits); // deferred in GC destructors
    }
    void set(GCOwner owner, T& value) { set(owner, &value); } // e.g. a new node from create(), without a pin
    void set(GCOwner owner, RefPtr<T>&& value) { set(owner, value.get()); }
    void set(GCOwner owner, Ref<T>&& value) { set(owner, value.ptr()); }
    // A Ref to a subclass, which would otherwise convert to both Ref<T> and RefPtr<T>.
    template<typename U> requires (!std::is_same_v<U, T> && std::is_convertible_v<U*, T*>)
    void set(GCOwner owner, Ref<U>&& value) { set(owner, value.ptr()); }
    void clear(GCOwner owner) { set(owner, nullptr); }

    // GC thread, no lock (see GCMemberTraits). `owner` is kept for symmetry with set() and GCMemberVector.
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

    uintptr_t m_bits { 0 }; // T*; bit 0 = "referent is refcounted" (Dynamic only)
};

// Out-of-line collection. If the GC visits it (GC or Dynamic kind), mutation takes the owner's cell
// lock, and so does visit(): the lock protects the buffer, which a mutation can reallocate or free while
// the GC thread iterates it. A RefCounted-kind vector is never read by the GC thread and takes no lock
// (Phase 4 H7; see GCMemberTraits). Mutator reads need no lock (only the mutator writes).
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

    void set(GCOwner owner, const Vector<Ref<T>>& values)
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

    // Adopts the references: a refcounted referent keeps the ref the Ref held, so building the
    // vector costs no extra ref/deref per item. GC referents are not pinned by the result.
    void set(GCOwner owner, Vector<Ref<T>>&& values)
    {
        // Take the buffer, so that the caller's vector is left empty, as after a Vector move.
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

    // From raw pointers that something else keeps alive until this returns (a query's matches, which the tree
    // holds): a GC referent is not pinned on the way in, a refcounted one is ref'd.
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

    // Inserts `value` before position `index` (<= size()).
    void insert(GCOwner owner, size_t index, T& value)
    {
        uintptr_t bits = GCMemberDetail::encodeAndRef(value);
        withLockIfVisited(owner, [&] {
            m_items.insert(index, bits);
        });
        if (GCMemberDetail::isGCReferentBits<T>(bits))
            owner.heap().writeBarrier(owner.cell());
    }

    // Removes the first occurrence of `value`; false if there is none. No barrier: removal adds no edge.
    bool removeFirst(GCOwner owner, T& value)
    {
        auto index = find(value);
        if (index == notFound)
            return false;
        removeAt(owner, index);
        return true;
    }

    // No barrier: removal adds no edge.
    void removeAt(GCOwner owner, size_t index)
    {
        uintptr_t removedBits = m_items[index];
        withLockIfVisited(owner, [&] {
            m_items.removeAt(index);
        });
        GCMemberDetail::derefBits<T>(removedBits);
    }

    // Vector::moveTo(). No barrier: the set of referents does not change.
    void moveTo(GCOwner owner, size_t oldPosition, size_t newPosition)
    {
        withLockIfVisited(owner, [&] {
            m_items.moveTo(oldPosition, newPosition);
        });
    }

    // Mutator only (no lock).
    size_t find(const T& value) const
    {
        return m_items.findIf([&](uintptr_t bits) { return GCMemberDetail::pointer<T>(bits) == &value; });
    }
    bool contains(const T& value) const { return find(value) != notFound; }

    size_t size() const { return m_items.size(); }
    size_t capacity() const { return m_items.capacity(); } // Any thread (memory reporting).
    bool isEmpty() const { return m_items.isEmpty(); }
    T& operator[](size_t i) const { return *at(i); }
    T* at(size_t i) const
    {
#if ASSERT_ENABLED
        GCMemberDetail::checkReferentIsLive<T>(m_items[i]);
#endif
        return GCMemberDetail::pointer<T>(m_items[i]);
    }

    // Index-based: pointer arithmetic is rejected by -Wunsafe-buffer-usage.
    class iterator {
    public:
        iterator(const Vector<uintptr_t>& items, size_t index) : m_items(&items), m_index(index) { }
        T& operator*() const { return *GCMemberDetail::pointer<T>((*m_items)[m_index]); }
        T* operator->() const { return GCMemberDetail::pointer<T>((*m_items)[m_index]); }
        iterator& operator++() { ++m_index; return *this; }
        bool operator==(const iterator&) const = default;
    private:
        const Vector<uintptr_t>* m_items;
        size_t m_index;
    };
    iterator begin() const { return iterator { m_items, 0 }; }
    iterator end() const { return iterator { m_items, m_items.size() }; }

    Vector<Ref<T>> toRefVector() const // for APIs returning Vector<Ref<T>>
    {
        return WTF::map(m_items, [](uintptr_t bits) {
            return Ref { *GCMemberDetail::pointer<T>(bits) };
        });
    }

    // GC thread.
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

    // After a mutation that stored m_items; store-then-barrier, for GC referents only.
    void barrierIfAnyGCReferent(GCOwner owner)
    {
        if constexpr (GCMemberTraits<T>::kind == GCMemberKind::GC) {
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
        if constexpr (GCMemberTraits<T>::kind != GCMemberKind::GC) {
            for (auto bits : items)
                GCMemberDetail::derefBits<T>(bits);
        } else
            UNUSED_PARAM(items);
    }

    Vector<uintptr_t> m_items; // same encoding as GCMember
};

} // namespace WebCore
