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
#include <concepts>
#include <type_traits>
#include <wtf/CanMakeWeakPtr.h>
#include <wtf/Compiler.h>
#include <wtf/Noncopyable.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TypeTraits.h>

namespace JSC {
class JSCell;
}

namespace WebCore {

class GCDOMHeap;
class TreeScope;
struct GCTypeInfo;

enum class GCObjectFlag : uint8_t {
    Exposed             = 1 << 0,
    WeakListed          = 1 << 2,
    ConditionallyRooted = 1 << 3,
};

template<typename T>
concept IsGCAllocated = requires {
    typename T::GCRootType;
    &T::s_gcTypeInfo;
};

class GCObject {
    WTF_MAKE_NONCOPYABLE(GCObject);
public:
    bool isGCExposed() const { return hasGCFlag(GCObjectFlag::Exposed); }
    void setGCExposed() const { setGCFlag(GCObjectFlag::Exposed); }

    WEBCORE_EXPORT void weakPtrFactoryDidCreateImpl() const;

    bool hasGCFlag(GCObjectFlag flag) const { return m_gcFlags & std::to_underlying(flag); }

    static constexpr ptrdiff_t gcFlagsByteOffset() { return 0; }

protected:
    GCObject() = default;

    ALWAYS_INLINE void setRootOffset(const void* rootThis) const
    {
        auto offset = std::bit_cast<uintptr_t>(this) - std::bit_cast<uintptr_t>(rootThis);
        ASSERT(!(offset % sizeof(uintptr_t)) && offset / sizeof(uintptr_t) + 1 < 16);
        ASSERT(!m_rootOffsetInWordsPlusOne);
        m_rootOffsetInWordsPlusOne = offset / sizeof(uintptr_t) + 1;
    }
    ALWAYS_INLINE void didConstructUnpinnedGCRoot(const void* rootThis) const;

    WEBCORE_EXPORT void appendToWeakListAtConstruction(JSC::JSCell*) const;
    WEBCORE_EXPORT void didConstructUnpinnedGCRootSlow(JSC::JSCell*) const;

    ~GCObject() = default;

private:
    friend class GCDOMHeap;

    WEBCORE_EXPORT JSC::JSCell* cellForGCObject() const;

    void appendToWeakListIfListedAtConstruction(JSC::JSCell*, GCDOMHeap&) const;

    void setGCFlag(GCObjectFlag flag) const { m_gcFlags = m_gcFlags | std::to_underlying(flag); }
    void clearGCFlag(GCObjectFlag flag) const { m_gcFlags = m_gcFlags & ~std::to_underlying(flag); }

    mutable uint8_t m_gcFlags : 4 { 0 };
    mutable uint8_t m_rootOffsetInWordsPlusOne : 4 { 0 };
};

static_assert(sizeof(GCObject) == 1);

static_assert(std::endian::native == std::endian::little);

template<typename T>
concept IsGCAllocatedOrGCBase =
    IsGCAllocated<std::remove_cv_t<T>>
    || std::derived_from<std::remove_cv_t<T>, GCObject>
    || std::same_as<std::remove_cv_t<T>, TreeScope>;

template<typename... Bases> struct GCWeakPtrBaseList { };

struct GCWeakPtrBaseAccess {
    template<typename Base, typename Class> requires requires(const Class& object) { static_cast<const Base&>(object); }
    static const Base& upcast(const Class& object) { return static_cast<const Base&>(object); }
};

namespace GCWeakPtrDetail {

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
template<> struct Concat<> {
    using type = GCWeakPtrBaseList<>;
};
template<typename... A> struct Concat<GCWeakPtrBaseList<A...>> {
    using type = GCWeakPtrBaseList<A...>;
};
template<typename... A, typename... B, typename... Rest> struct Concat<GCWeakPtrBaseList<A...>, GCWeakPtrBaseList<B...>, Rest...> {
    using type = typename Concat<GCWeakPtrBaseList<A..., B...>, Rest...>::type;
};

template<typename T> struct Flatten {
    using type = GCWeakPtrBaseList<T>;
};
template<typename... T> struct Flatten<GCWeakPtrBaseList<T...>> {
    using type = typename Concat<typename Flatten<T>::type...>::type;
};

template<typename Class> struct PrimaryWeakPtrBase {
    using type = GCWeakPtrBaseList<>;
};
template<typename Class> requires requires { typename Class::GCPrimaryWeakPtrBase; }
struct PrimaryWeakPtrBase<Class> {
    using type = GCWeakPtrBaseList<typename Class::GCPrimaryWeakPtrBase>;
};

template<typename Class> struct OtherWeakPtrBases {
    using type = GCWeakPtrBaseList<>;
};
template<typename Class> requires requires { typename Class::GCWeakPtrBases; }
struct OtherWeakPtrBases<Class> {
    using type = typename Flatten<typename Class::GCWeakPtrBases>::type;
};

template<typename Class, typename List> struct Operations;
template<typename Class, typename... Bases> struct Operations<Class, GCWeakPtrBaseList<Bases...>> {
    static constexpr size_t count = sizeof...(Bases);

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

template<typename... Bases, typename Object>
void gcClearWeakPtrFactories(const Object& object)
{
    GCWeakPtrDetail::Operations<Object, GCWeakPtrBaseList<Bases...>>::clearAll(object);
}

WEBCORE_EXPORT extern bool shouldVerifyGCWeakPtrFactories;
WEBCORE_EXPORT void verifyGCWeakPtrFactory(const void* factory);

template<typename Base> ALWAYS_INLINE void gcWeakPtrBaseDidCreateImpl(const Base& base)
{
    if (shouldVerifyGCWeakPtrFactories) [[unlikely]]
        verifyGCWeakPtrFactory(&GCWeakPtrDetail::weakPtrFactory(base));
}

namespace GCWeakPtrDetail {
template<typename Class, typename... Bases> consteval bool weakPtrBasesAreValid(GCWeakPtrBaseList<Bases...>)
{
    return (requires(const Class& object) {
        GCWeakPtrDetail::weakPtrFactory(GCWeakPtrBaseAccess::upcast<Bases>(object));
    } && ...);
}
} // namespace GCWeakPtrDetail

template<typename Class> consteval bool gcWeakPtrBasesAreValid()
{
    return GCWeakPtrDetail::weakPtrBasesAreValid<Class>(typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type { });
}

template<typename T>
class GCObjectAndCanMakeWeakPtr : public CanMakeWeakPtr<T>, public GCObject {
public:
    using GCPrimaryWeakPtrBase = CanMakeWeakPtr<T>;

protected:
    GCObjectAndCanMakeWeakPtr() = default;
};

template<typename T> requires IsGCAllocated<T>
ALWAYS_INLINE JSC::JSCell* gcCell(const T& object)
{
    return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const typename T::GCRootType*>(&object)) - 16);
}

ALWAYS_INLINE void gcKeepAliveHere(const void* pointer)
{
    asm volatile("" : : "r"(pointer));
}

WEBCORE_EXPORT bool isInGCDestructor();
#if ASSERT_ENABLED
WEBCORE_EXPORT bool isGCCellBeingDestroyedForDebugging(const JSC::JSCell*);
#endif

} // namespace WebCore

namespace WTF {

template<>
struct IsGCAllocatedType<WebCore::GCObject> : std::true_type { };

} // namespace WTF
