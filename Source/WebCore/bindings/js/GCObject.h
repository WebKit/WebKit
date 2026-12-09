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

#include <bit>
#include <wtf/CanMakeWeakPtr.h>
#include <wtf/Compiler.h>
#include <wtf/Noncopyable.h>
#include <wtf/StdLibExtras.h>

namespace JSC {
class JSCell;
}

namespace WebCore {

class GCDOMHeap;
struct GCTypeInfo;

// GC DOM: C++ DOM objects that live inside JSC cells (see GCAllocation.h).
//
// Cell layout:
//   cell+0   JSCell header
//   cell+8   butterfly (JSC::JSNonFinalObject)
//   cell+16  the GC root C++ object (for example Event or Node), then subclass fields.

enum class GCObjectFlag : uint8_t {
    Exposed             = 1 << 0, // main-world JS identity established (structure has a realm)
    PinListed           = 1 << 1, // currently in the heap's pin list
    WeakListed          = 1 << 2, // currently in the heap's weak list
    ConditionallyRooted = 1 << 3, // in the heap's conditional-reachability list
};

// A GC-allocated class: it (or a base) declares `using GCRootType = Root;`, and it uses
// WEBCORE_MAKE_GC_ALLOCATED(Class), which declares s_gcTypeInfo.
template<typename T> concept IsGCAllocated = requires { typename T::GCRootType; &T::s_gcTypeInfo; };

// Replaces RefCounted<T>. Layout: uint32_t pin count + one byte of flags (dsize 5), so
// derived bit-fields pack into the tail padding exactly as they do after RefCountedBase.
//
// ref()/deref() are pin/unpin; they never delete. The object is destroyed by the GC at
// sweep (destroyGCObject<Class>). Pins and flags are mutated only by the heap's current
// mutator thread. The GC reads them only from constraints and the GC-end hook, with the
// world stopped.
class GCObject {
    WTF_MAKE_NONCOPYABLE(GCObject);
public:
    // Ref/RefPtr/protect() surface. Pin semantics; never deletes.
    ALWAYS_INLINE void ref() const
    {
#if ASSERT_ENABLED
        assertIsOnCurrentThreadHeap();
#endif
        if (!m_pinCount++ && !hasGCFlag(GCObjectFlag::PinListed)) [[unlikely]]
            pinListAppendSlow();
    }

    ALWAYS_INLINE void deref() const
    {
        ASSERT(m_pinCount);
        --m_pinCount;
    }

    uint32_t refCount() const { return m_pinCount; } // == pin count
    bool hasOneRef() const { return m_pinCount == 1; } // kept for asserts only

    // CheckedPtr/CheckedRef surface: identical to pin/unpin (phase3-spec §2.3). It is what WTF's
    // CheckedPtr uses for Node and for every OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR forwarder, so a checked
    // pointer to a GC object is a pin. There is no deletion phase: the GC destroys the object at sweep.
    void incrementCheckedPtrCount() const { ref(); }
    void decrementCheckedPtrCount() const { deref(); }
    uint32_t checkedPtrCount() const { return m_pinCount; }
    uint32_t checkedPtrCountWithoutThreadCheck() const { return m_pinCount; }
    void decrementCheckedPtrCountWithoutThreadCheck() const { deref(); }
    void setDidBeginCheckedPtrDeletion() const { }

    // True if C++ or JS may hold this object outside the tree: it is pinned, or exposed to JS. This replaces
    // the refcount-as-observability checks (refCount() > 1) once a JS reference no longer counts (§5.2).
    bool mayBeObservedOutsideTree() const { return m_pinCount || isGCExposed(); }

    bool isGCExposed() const { return hasGCFlag(GCObjectFlag::Exposed); }
    void setGCExposed() const { setGCFlag(GCObjectFlag::Exposed); } // mutator only

    // WTF hook (WTF/WeakPtrFactory.h): append to the heap's weak list if not WeakListed.
    WEBCORE_EXPORT void weakPtrFactoryDidCreateImpl() const;

    bool hasGCFlag(GCObjectFlag flag) const { return m_gcFlags & std::to_underlying(flag); }

    // For JIT code (DOMJIT, phase3-spec §3.4): the byte that holds the GCObjectFlag bits, as an offset from the
    // GCObject subobject. A flag's bit in that byte is its GCObjectFlag value (checked below the class).
    static constexpr ptrdiff_t gcFlagsByteOffset() { return sizeof(uint32_t); }

protected:
    GCObject() = default; // m_pinCount = 0, flags = 0

    // Called exactly once, from the body of the GC *root* class's designated constructor,
    // with that constructor's `this` (which is cell + 16). Sets pin count 1 (the reference
    // adoptRef() adopts), sets PinListed, and appends to the pin list.
    WEBCORE_EXPORT void didConstructGCRoot(const void* rootThis) const;

    // Node::Node does what didConstructGCRoot() does, inline and without the pin. Node's create() functions return T&
    // (INTERFACE-CHANGES P4-H2): pin count 0 and no pin-list entry; the first Ref/RefPtr/CheckedPtr built from the object
    // pins it; never adoptRef() such an object (the adopted Ref would release a pin that was never taken). Node::Node
    // calls setRootOffset(), then, for the weak list at construction, appendToWeakListAtConstruction() when it knows its
    // class is weakListedAtConstruction, or didConstructUnpinnedGCRootSlow() when it cannot tell (Node.cpp).
    //
    // Records where this GCObject is inside its GC root object (rootThis: the root's `this`, cell + 16). Inline, so that a
    // root's constructor folds the base-class offset and the checks to constants: one byte store in Node::Node.
    ALWAYS_INLINE void setRootOffset(const void* rootThis) const
    {
        auto offset = std::bit_cast<uintptr_t>(this) - std::bit_cast<uintptr_t>(rootThis);
        RELEASE_ASSERT(!(offset % sizeof(uintptr_t)) && offset / sizeof(uintptr_t) + 1 < 16);
        RELEASE_ASSERT(!m_rootOffsetInWordsPlusOne);
        m_rootOffsetInWordsPlusOne = offset / sizeof(uintptr_t) + 1;
        ASSERT(!m_pinCount);
    }
    void appendToWeakListAtConstruction(JSC::JSCell*) const; // the class is weakListedAtConstruction
    void didConstructUnpinnedGCRootSlow(JSC::JSCell*) const; // looks the class up (GCDOMHeap::isWeakListedAtConstruction)

    ~GCObject() = default; // no checks: runs at sweep

private:
    friend class GCDOMHeap;

    // The cell that holds this object. Valid only after setRootOffset() (didConstructGCRoot(), Node::Node).
    WEBCORE_EXPORT JSC::JSCell* cellForGCObject() const;

    WEBCORE_EXPORT void pinListAppendSlow() const;
    void appendToWeakListIfListedAtConstruction(JSC::JSCell*, GCDOMHeap&) const;
#if ASSERT_ENABLED
    WEBCORE_EXPORT void assertIsOnCurrentThreadHeap() const;
#endif

    void setGCFlag(GCObjectFlag flag) const { m_gcFlags = m_gcFlags | std::to_underlying(flag); }
    void clearGCFlag(GCObjectFlag flag) const { m_gcFlags = m_gcFlags & ~std::to_underlying(flag); }

    mutable uint32_t m_pinCount { 0 };
    mutable uint8_t m_gcFlags : 4 { 0 }; // GCObjectFlag bits
    // (byte offset of this GCObject subobject inside its GC root object) / 8 + 1, or 0 before
    // setRootOffset(). Lets out-of-line code find the cell without knowing the root type.
    mutable uint8_t m_rootOffsetInWordsPlusOne : 4 { 0 };
};

// GCObject::gcFlagsByteOffset() assumes that m_gcFlags is the low nibble of the byte after m_pinCount, which is where
// the Itanium C++ ABI puts the first bit-field of a byte on a little-endian target.
static_assert(std::endian::native == std::endian::little);

// MARK: - Weak pointer factories in GC objects (phase3-spec §2.4, §7.4)
//
// The WeakPtrImpls of a GC object are cleared at the end of the GC that finds it dead, before sweep
// (GCTypeInfo::clearAllWeakPointers). Every WeakPtrFactory in the object must be known to its GCTypeInfo:
//  - The primary one, whose WTF hook (WeakPtrFactory.h) reaches GCObject::weakPtrFactoryDidCreateImpl(),
//    which puts the cell on the heap's weak list when the factory creates its first WeakPtrImpl. A class
//    names its base `using GCPrimaryWeakPtrBase = ...;` (GCObjectAndCanMakeWeakPtr<T> does it).
//  - The others, declared once by the class that adds them:
//        using GCWeakPtrBases = GCWeakPtrBaseList<FormListedElement, CachedImageClient>;
//    A subclass that adds more lists its base class's list first:
//        using GCWeakPtrBases = GCWeakPtrBaseList<HTMLElement::GCWeakPtrBases, ContextDestructionObserver>;
//    Their hooks need not reach the GCObject: a class with GCWeakPtrBases puts its cells on the weak list
//    at construction (didConstructGCRoot), because a base can create its factory's impl while it is being
//    constructed (ContextDestructionObserver registers with its context), before any virtual function of
//    the GC class can be called.
// A WebCore class that is such a base can call gcWeakPtrBaseDidCreateImpl(*this) from its own WTF hook:
// with the verifier enabled (Debug, or JSC_verifyEmbedderTracing), that checks that a factory inside a GC
// cell is one its GCTypeInfo knows.

template<typename... Bases> struct GCWeakPtrBaseList { };

// Converts a GC object to one of its GCWeakPtrBases. A class whose listed bases are private or protected
// declares `friend struct GCWeakPtrBaseAccess;`. The constraint makes an inaccessible or ambiguous base a
// substitution failure rather than an error, for gcWeakPtrBasesAreValid().
struct GCWeakPtrBaseAccess {
    template<typename Base, typename Class> requires requires(const Class& object) { static_cast<const Base&>(object); }
    static const Base& upcast(const Class& object) { return static_cast<const Base&>(object); }
};

namespace GCWeakPtrDetail {

// CanMakeWeakPtrBase::weakPtrFactory() is protected. Forming the member pointer through a derived class
// is allowed, and applying it to the base object needs no further access.
template<typename FactoryType, WTF::WeakPtrFactoryInitialization initializationMode>
const FactoryType& weakPtrFactory(const WTF::CanMakeWeakPtrBase<FactoryType, initializationMode>& base)
{
    using Base = WTF::CanMakeWeakPtrBase<FactoryType, initializationMode>;
    struct Accessor : Base {
        static const FactoryType& get(const Base& base)
        {
            constexpr auto getter = static_cast<const FactoryType& (Base::*)() const>(&Accessor::weakPtrFactory);
            return (base.*getter)();
        }
    };
    return Accessor::get(base);
}

template<typename... Lists> struct Concat;
template<> struct Concat<> { using type = GCWeakPtrBaseList<>; };
template<typename... A> struct Concat<GCWeakPtrBaseList<A...>> { using type = GCWeakPtrBaseList<A...>; };
template<typename... A, typename... B, typename... Rest> struct Concat<GCWeakPtrBaseList<A...>, GCWeakPtrBaseList<B...>, Rest...> {
    using type = typename Concat<GCWeakPtrBaseList<A..., B...>, Rest...>::type;
};

template<typename T> struct Flatten { using type = GCWeakPtrBaseList<T>; };
template<typename... T> struct Flatten<GCWeakPtrBaseList<T...>> { using type = typename Concat<typename Flatten<T>::type...>::type; };

template<typename Class> struct PrimaryWeakPtrBase { using type = GCWeakPtrBaseList<>; };
template<typename Class> requires requires { typename Class::GCPrimaryWeakPtrBase; }
struct PrimaryWeakPtrBase<Class> { using type = GCWeakPtrBaseList<typename Class::GCPrimaryWeakPtrBase>; };

template<typename Class> struct OtherWeakPtrBases { using type = GCWeakPtrBaseList<>; };
template<typename Class> requires requires { typename Class::GCWeakPtrBases; }
struct OtherWeakPtrBases<Class> { using type = typename Flatten<typename Class::GCWeakPtrBases>::type; };

template<typename Class, typename List> struct Operations;
template<typename Class, typename... Bases> struct Operations<Class, GCWeakPtrBaseList<Bases...>> {
    static constexpr size_t count = sizeof...(Bases);

    // A plain store per factory, safe on any thread.
    static void clearAll(const Class& object)
    {
        auto clear = [](auto& factory) {
            if (auto* impl = factory.impl())
                impl->clear();
        };
        (clear(weakPtrFactory(GCWeakPtrBaseAccess::upcast<Bases>(object))), ...);
    }

    static bool owns(const Class& object, const void* factory)
    {
        return ((static_cast<const void*>(&weakPtrFactory(GCWeakPtrBaseAccess::upcast<Bases>(object))) == factory) || ...);
    }
};

} // namespace GCWeakPtrDetail

// MARK: - Weak pointers into memory a GC object owns (INTERFACE-CHANGES P4-XC)
//
// Memory a GC object owns (a "part": a canvas's rendering context, a media element's controls host, an element's
// image loader, a DataTransfer's item list) is destroyed when the owner is swept, but the owner is dead, and its own
// weak pointers are null, from the end of the GC that finds it unmarked. A part that other objects reach through its
// own weak pointers (a ScriptExecutionContext's destruction observers and active DOM objects, a CachedResource's
// clients, a MediaSession's observers, a WeakPtr in a task) must disappear from them at that same moment: in between,
// they would call into the part, whose ref() forwards to the dead owner (through a WeakRef: a crash; through a
// GCOwnedRef: a pin of a dead cell, which outlives its sweep), and whose owner's members may already be swept.
// The owner declares, public,
//     void gcClearWeakPointersOfOwnedObjects() const;
// and GCTypeInfo::clearAllWeakPointers calls it right after clearing the owner's own factories: at GC end, with the
// world stopped, maybe on a GC thread. It only reads the owner's pointers to its parts and calls
// gcClearWeakPtrFactories<Bases...>(part) (a plain store per factory), directly or through a virtual function that
// does nothing else: no ref(), no lock, no allocation. A subclass that owns more parts calls its base class's hook.
// A class with the hook is on the weak list from construction. Raw-pointer registries of parts (a static set of
// instances) cannot be cleared this way: they must skip a part whose owner the GC found dead.
template<typename... Bases, typename Object>
void gcClearWeakPtrFactories(const Object& object)
{
    GCWeakPtrDetail::Operations<Object, GCWeakPtrBaseList<Bases...>>::clearAll(object);
}

// The verifier (see above). Set when the first DOM VM is initialized.
WEBCORE_EXPORT extern bool g_shouldVerifyGCWeakPtrFactories;
WEBCORE_EXPORT void verifyGCWeakPtrFactory(const void* factory);

template<typename Base> ALWAYS_INLINE void gcWeakPtrBaseDidCreateImpl(const Base& base)
{
    if (g_shouldVerifyGCWeakPtrFactories) [[unlikely]]
        verifyGCWeakPtrFactory(&GCWeakPtrDetail::weakPtrFactory(base));
}

// A compile-time check of a class's GCWeakPtrBases: true if every entry is an accessible, unambiguous weak
// pointer base of Class. Use as static_assert(gcWeakPtrBasesAreValid<Class>()) next to the class's definition. It cannot
// tell whether the list is complete; the runtime verifier does that once the class is GC allocated.
template<typename Class> consteval bool gcWeakPtrBasesAreValid()
{
    return []<typename... Bases>(GCWeakPtrBaseList<Bases...>) {
        return (requires(const Class& object) { GCWeakPtrDetail::weakPtrFactory(GCWeakPtrBaseAccess::upcast<Bases>(object)); } && ...);
    }(typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type { });
}

template<typename T>
class GCObjectAndCanMakeWeakPtr : public CanMakeWeakPtr<T>, public GCObject {
public:
    // The factory whose hook registers the cell for weak clearing (see above).
    using GCPrimaryWeakPtrBase = CanMakeWeakPtr<T>;

    void ref() const { GCObject::ref(); }
    void deref() const { GCObject::deref(); }

protected:
    GCObjectAndCanMakeWeakPtr() = default;
};

// Cell <-> object. Valid only for the GC root type or a subclass that has the root at
// offset 0 (enforced by the root's designated constructor).
template<typename T> requires IsGCAllocated<T>
ALWAYS_INLINE JSC::JSCell* gcCell(const T& object)
{
    return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const typename T::GCRootType*>(&object)) - 16);
}

} // namespace WebCore
