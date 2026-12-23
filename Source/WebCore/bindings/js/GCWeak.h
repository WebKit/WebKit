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

#include <WebCore/GCObject.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/GCRootedContainers.h>
#include <algorithm>
#include <concepts>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <type_traits>
#include <wtf/CurrentThread.h>
#include <wtf/Function.h>
#include <wtf/GetPtr.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/HashTraits.h>
#include <wtf/ListHashSet.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/TypeTraits.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class EventTarget;
class ScriptExecutionContext;

namespace GCWeakDetail {

template<typename T, typename Base>
consteval bool isDerivedFromIfComplete()
{
    if constexpr (requires(const Base* p) { sizeof(*p); })
        return std::derived_from<T, Base>;
    else
        return false;
}

template<typename T>
consteval bool isValidGCWeakTarget()
{
    using BareT = std::remove_cv_t<T>;
    if constexpr (IsGCAllocatedOrGCBase<BareT>)
        return true;
    else if constexpr (isDerivedFromIfComplete<BareT, EventTarget>())
        return true;
    else if constexpr (isDerivedFromIfComplete<BareT, ScriptExecutionContext>())
        return true;
    else
        return false;
}

} // namespace GCWeakDetail

template<typename T, typename WeakPtrImpl = WTF::DefaultWeakPtrImpl>
class GCWeak {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(GCWeak);
public:
    GCWeak() = default;
    GCWeak(std::nullptr_t) { }
    GCWeak(const GCWeak&) = default;
    GCWeak(GCWeak&&) = default;

    GCWeak(const T* object, EnableWeakPtrThreadingAssertions shouldEnableAssertions = EnableWeakPtrThreadingAssertions::Yes) requires (!WTF::IsSmartPtr<T>::value)
        : m_impl(object ? &object->weakImpl() : nullptr)
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(shouldEnableAssertions == EnableWeakPtrThreadingAssertions::Yes)
#endif
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCWeakDetail::isValidGCWeakTarget<T>(), "GCWeak<T> requires a GC-allocated or dynamically GC-capable target type");
        UNUSED_PARAM(shouldEnableAssertions);
        ASSERT_WITH_SECURITY_IMPLICATION(!object || object == m_impl->template get<T>());
    }

    template<typename U = T> requires (!WTF::IsSmartPtr<U>::value && !std::is_pointer_v<U>)
    GCWeak(const std::type_identity_t<U>& object, EnableWeakPtrThreadingAssertions shouldEnableAssertions = EnableWeakPtrThreadingAssertions::Yes)
        : m_impl(&object.weakImpl())
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(shouldEnableAssertions == EnableWeakPtrThreadingAssertions::Yes)
#endif
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCWeakDetail::isValidGCWeakTarget<T>(), "GCWeak<T> requires a GC-allocated or dynamically GC-capable target type");
        UNUSED_PARAM(shouldEnableAssertions);
        ASSERT_WITH_SECURITY_IMPLICATION(&object == m_impl->template get<T>());
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && !IsGCAllocatedOrGCBase<std::remove_cv_t<U>>)
    GCWeak(const Ref<U, PtrTraits, RefDerefTraits>& object, EnableWeakPtrThreadingAssertions shouldEnableAssertions = EnableWeakPtrThreadingAssertions::Yes)
        : GCWeak(static_cast<const T*>(object.ptr()), shouldEnableAssertions)
    {
    }

    template<typename U, typename PtrTraits, typename RefDerefTraits> requires (std::convertible_to<U*, T*> && !IsGCAllocatedOrGCBase<std::remove_cv_t<U>>)
    GCWeak(const RefPtr<U, PtrTraits, RefDerefTraits>& object, EnableWeakPtrThreadingAssertions shouldEnableAssertions = EnableWeakPtrThreadingAssertions::Yes)
        : GCWeak(static_cast<const T*>(object.get()), shouldEnableAssertions)
    {
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCWeak(const GCWeak<U, WeakPtrImpl>& other)
        : m_impl(WTF::weak_ptr_impl_cast<T, U>(other.m_impl.get()))
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(other.m_shouldEnableAssertions)
#endif
    {
    }

    template<typename U> requires std::convertible_to<U*, T*>
    GCWeak(GCWeak<U, WeakPtrImpl>&& other)
        : m_impl(adoptRef(WTF::weak_ptr_impl_cast<T, U>(other.m_impl.leakRef())))
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(other.m_shouldEnableAssertions)
#endif
    {
    }

    template<typename U, typename PtrTraits> requires std::convertible_to<U*, T*>
    explicit GCWeak(const WeakPtr<U, WeakPtrImpl, PtrTraits>& other)
        : GCWeak(static_cast<const T*>(other.get()), other.enableWeakPtrThreadingAssertions())
    {
    }

    template<typename U, typename PtrTraits> requires std::convertible_to<U*, T*>
    explicit GCWeak(WeakPtr<U, WeakPtrImpl, PtrTraits>&& other)
        : m_impl(adoptRef(WTF::weak_ptr_impl_cast<T, U>(other.releaseImpl().leakRef())))
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(other.enableWeakPtrThreadingAssertions() == EnableWeakPtrThreadingAssertions::Yes)
#endif
    {
    }

    explicit GCWeak(RefPtr<WeakPtrImpl>&& impl, EnableWeakPtrThreadingAssertions shouldEnableAssertions = EnableWeakPtrThreadingAssertions::Yes)
        : m_impl(WTF::move(impl))
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        , m_shouldEnableAssertions(shouldEnableAssertions == EnableWeakPtrThreadingAssertions::Yes)
#endif
    {
        UNUSED_PARAM(shouldEnableAssertions);
    }

    GCWeak(WTF::HashTableDeletedValueType)
        : m_impl(WTF::HashTableDeletedValue)
    {
    }

    GCWeak(WTF::HashTableEmptyValueType)
        : m_impl(WTF::HashTableEmptyValue)
    {
    }

    NODELETE SUPPRESS_NODELETE GCWeak& operator=(const GCWeak&) = default;
    NODELETE SUPPRESS_NODELETE GCWeak& operator=(GCWeak&&) = default;
    NODELETE SUPPRESS_NODELETE GCWeak& operator=(std::nullptr_t) { m_impl = nullptr; return *this; }

    template<typename U> requires std::convertible_to<U*, T*>
    NODELETE SUPPRESS_NODELETE GCWeak& operator=(const GCWeak<U, WeakPtrImpl>& other)
    {
        m_impl = WTF::weak_ptr_impl_cast<T, U>(other.m_impl.get());
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        m_shouldEnableAssertions = other.m_shouldEnableAssertions;
#endif
        return *this;
    }

    template<typename U> requires std::convertible_to<U*, T*>
    NODELETE SUPPRESS_NODELETE GCWeak& operator=(GCWeak<U, WeakPtrImpl>&& other)
    {
        m_impl = adoptRef(WTF::weak_ptr_impl_cast<T, U>(other.m_impl.leakRef()));
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        m_shouldEnableAssertions = other.m_shouldEnableAssertions;
#endif
        return *this;
    }

    bool isHashTableDeletedValue() const { return m_impl.isHashTableDeletedValue(); }
    bool isHashTableEmptyValue() const { return !m_impl; }
    bool isWeakNullValue() const { return !*m_impl; }

    T* ptrAllowingHashTableEmptyValue() const
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCWeakDetail::isValidGCWeakTarget<T>(), "GCWeak<T> requires a GC-allocated or dynamically GC-capable target type");
        return !m_impl.isHashTableEmptyValue() ? static_cast<T*>(m_impl->template get<T>()) : nullptr;
    }

    T* get() const
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type (are you missing an #include?)");
        static_assert(GCWeakDetail::isValidGCWeakTarget<T>(), "GCWeak<T> requires a GC-allocated or dynamically GC-capable target type");
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        ASSERT_WITH_SECURITY_IMPLICATION(canSafelyBeUsed());
#endif
        ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not dereference GCWeak");
        return m_impl ? static_cast<T*>(m_impl->template get<T>()) : nullptr;
    }

    RefPtr<T> lock() const requires (!IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
    {
        ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not lock GCWeak");
        return RefPtr<T> { get() };
    }

    T* unsafeGetForGCThread() const
    {
        static_assert(WTF::IsCompleteType<T>, "T must be a complete type");
        static_assert(GCWeakDetail::isValidGCWeakTarget<T>(), "GCWeak<T> requires a GC-allocated or dynamically GC-capable target type");
        return m_impl ? static_cast<T*>(m_impl->template get<T>()) : nullptr;
    }

    bool isNull() const { return !m_impl || !*m_impl; }
    bool operator!() const { return isNull(); }
    explicit operator bool() const { return !isNull(); }

    void clear() { m_impl = nullptr; }

    WeakPtrImpl* impl() const LIFETIME_BOUND { return m_impl.get(); }
    RefPtr<WeakPtrImpl> releaseImpl() { return WTF::move(m_impl); }

    EnableWeakPtrThreadingAssertions enableWeakPtrThreadingAssertions() const
    {
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
        return m_shouldEnableAssertions ? EnableWeakPtrThreadingAssertions::Yes : EnableWeakPtrThreadingAssertions::No;
#else
        return EnableWeakPtrThreadingAssertions::No;
#endif
    }

private:
    template<typename, typename> friend class GCWeak;

#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
    inline bool canSafelyBeUsed() const
    {
        return !m_impl
            || !m_shouldEnableAssertions
            || m_impl->threadAssertion().isCurrent()
            || currentThreadMayBeGCThread();
    }
#endif

    RefPtr<WeakPtrImpl> m_impl;
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
    bool m_shouldEnableAssertions { true };
#endif
};

template<typename T> requires (!WTF::IsSmartPtr<T>::value)
GCWeak(const T*, EnableWeakPtrThreadingAssertions = EnableWeakPtrThreadingAssertions::Yes) -> GCWeak<T, typename T::WeakPtrImplType>;

template<typename T> requires (!WTF::IsSmartPtr<T>::value && !std::is_pointer_v<T>)
GCWeak(const T&, EnableWeakPtrThreadingAssertions = EnableWeakPtrThreadingAssertions::Yes) -> GCWeak<T, typename T::WeakPtrImplType>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (!IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
GCWeak(const Ref<T, PtrTraits, RefDerefTraits>&, EnableWeakPtrThreadingAssertions = EnableWeakPtrThreadingAssertions::Yes) -> GCWeak<T, typename T::WeakPtrImplType>;

template<typename T, typename PtrTraits, typename RefDerefTraits> requires (!IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
GCWeak(const RefPtr<T, PtrTraits, RefDerefTraits>&, EnableWeakPtrThreadingAssertions = EnableWeakPtrThreadingAssertions::Yes) -> GCWeak<T, typename T::WeakPtrImplType>;

template<typename T, typename U, typename WeakPtrImpl>
inline bool operator==(const GCWeak<T, WeakPtrImpl>& a, const GCWeak<U, WeakPtrImpl>& b)
{
    return a.get() == b.get();
}

template<typename T, typename U, typename WeakPtrImpl>
inline bool operator==(const GCWeak<T, WeakPtrImpl>& a, const U* b)
{
    return a.get() == b;
}

template<typename T, typename WeakPtrImpl>
inline bool operator==(const GCWeak<T, WeakPtrImpl>& a, std::nullptr_t)
{
    return a.isNull();
}

template<typename T>
using SingleThreadGCWeak = GCWeak<T, SingleThreadWeakPtrImpl>;

} // namespace WebCore

namespace WTF {

template<typename ExpectedType, typename ArgType, typename WeakPtrImpl>
inline bool is(WebCore::GCWeak<ArgType, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return is<ExpectedType>(pointer);
}

template<typename ExpectedType, typename ArgType, typename WeakPtrImpl>
inline bool is(const WebCore::GCWeak<ArgType, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return is<ExpectedType>(pointer);
}

template<typename... ExpectedTypes, typename ArgType, typename WeakPtrImpl>
inline bool isAnyOf(WebCore::GCWeak<ArgType, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return isAnyOf<ExpectedTypes...>(pointer);
}

template<typename... ExpectedTypes, typename ArgType, typename WeakPtrImpl>
inline bool isAnyOf(const WebCore::GCWeak<ArgType, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return isAnyOf<ExpectedTypes...>(pointer);
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline match_constness_t<Source, Target>* downcast(WebCore::GCWeak<Source, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return downcast<Target>(pointer);
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline match_constness_t<Source, Target>* downcast(const WebCore::GCWeak<Source, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return downcast<Target>(pointer);
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline WebCore::GCWeak<match_constness_t<Source, Target>, WeakPtrImpl> downcast(WebCore::GCWeak<Source, WeakPtrImpl>&& source)
{
    static_assert(!std::same_as<Source, Target>, "Unnecessary cast to same type");
    static_assert(std::derived_from<Target, Source>, "Should be a downcast");
    auto* ptr = source.get();
    RELEASE_ASSERT(!ptr || is<Target>(*ptr));
    return WebCore::GCWeak<match_constness_t<Source, Target>, WeakPtrImpl>(source.releaseImpl(), source.enableWeakPtrThreadingAssertions());
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline match_constness_t<Source, Target>* dynamicDowncast(WebCore::GCWeak<Source, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return dynamicDowncast<Target>(pointer);
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline match_constness_t<Source, Target>* dynamicDowncast(const WebCore::GCWeak<Source, WeakPtrImpl>& source)
{
    auto* pointer = source.get();
    return dynamicDowncast<Target>(pointer);
}

template<typename Target, typename Source, typename WeakPtrImpl>
inline WebCore::GCWeak<match_constness_t<Source, Target>, WeakPtrImpl> dynamicDowncast(WebCore::GCWeak<Source, WeakPtrImpl>&& source)
{
    static_assert(!std::same_as<Source, Target>, "Unnecessary cast to same type");
    static_assert(std::derived_from<Target, Source>, "Should be a downcast");
    if (!is<Target>(source))
        return nullptr;
    return WebCore::GCWeak<match_constness_t<Source, Target>, WeakPtrImpl>(source.releaseImpl(), source.enableWeakPtrThreadingAssertions());
}

template<typename T, typename WeakPtrImpl> requires (!WebCore::IsGCAllocatedOrGCBase<std::remove_cv_t<T>>)
ALWAYS_INLINE RefPtr<T> protect(const WebCore::GCWeak<T, WeakPtrImpl>& weak)
{
    return weak.lock();
}

template<typename T, typename WeakPtrImpl>
struct GetPtrHelper<WebCore::GCWeak<T, WeakPtrImpl>> {
    using PtrType = T*;
    using UnderlyingType = T;
    static T* getPtr(const WebCore::GCWeak<T, WeakPtrImpl>& p) { return const_cast<T*>(p.get()); }
};

template<typename T, typename WeakPtrImpl>
struct IsSmartPtr<WebCore::GCWeak<T, WeakPtrImpl>> {
    static constexpr bool value = true;
    static constexpr bool isNullable = true;
};

template<typename P, typename WeakPtrImpl>
struct GCWeakHashTraits : SimpleClassHashTraits<WebCore::GCWeak<P, WeakPtrImpl>> {
    static constexpr bool emptyValueIsZero = true;
    static P* emptyValue() { return nullptr; }

    template<typename>
    static void constructEmptyValue(WebCore::GCWeak<P, WeakPtrImpl>& slot)
    {
        new (NotNull, std::addressof(slot)) WebCore::GCWeak<P, WeakPtrImpl>();
    }

    static constexpr bool hasIsEmptyValueFunction = true;
    static bool isEmptyValue(const WebCore::GCWeak<P, WeakPtrImpl>& value) { return value.isHashTableEmptyValue(); }

    static constexpr bool hasIsWeakNullValueFunction = true;
    static bool isWeakNullValue(const WebCore::GCWeak<P, WeakPtrImpl>& value) { return value.isWeakNullValue(); }

    using PeekType = P*;
    static PeekType peek(const WebCore::GCWeak<P, WeakPtrImpl>& value) { return const_cast<PeekType>(value.ptrAllowingHashTableEmptyValue()); }
    static PeekType peek(P* value) { return value; }

    using TakeType = WebCore::GCWeak<P, WeakPtrImpl>;
    static TakeType take(WebCore::GCWeak<P, WeakPtrImpl>&& value) { return isEmptyValue(value) ? nullptr : WebCore::GCWeak<P, WeakPtrImpl>(WTF::move(value)); }
};

template<typename P, typename WeakPtrImpl>
struct HashTraits<WebCore::GCWeak<P, WeakPtrImpl>> : GCWeakHashTraits<P, WeakPtrImpl> { };

template<typename P, typename WeakPtrImpl>
struct PtrHash<WebCore::GCWeak<P, WeakPtrImpl>> : PtrHashBase<WebCore::GCWeak<P, WeakPtrImpl>, IsSmartPtr<WebCore::GCWeak<P, WeakPtrImpl>>::value> {
    static constexpr bool safeToCompareToEmptyOrDeleted = false;
};

template<typename P, typename WeakPtrImpl>
struct DefaultHash<WebCore::GCWeak<P, WeakPtrImpl>> : PtrHash<WebCore::GCWeak<P, WeakPtrImpl>> { };

} // namespace WTF

namespace WebCore {

template<typename T, typename WeakPtrImplType = WTF::DefaultWeakPtrImpl>
class GCWeakHashSet final {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(GCWeakHashSet);
public:
    using KeyType = GCWeak<T, WeakPtrImplType>;
    using SetType = HashSet<KeyType>;
    using AddResult = typename SetType::AddResult;

    class WTF_VIEW_TYPE ConstIterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = KeyType;
        using difference_type = ptrdiff_t;
        using pointer = const KeyType*;
        using reference = const KeyType&;

        ConstIterator() = default;

        const KeyType& operator*() const { return *m_position; }
        T* get() const { return m_position->get(); }
        RefPtr<T> lock() const { return m_position->lock(); }

        ConstIterator& operator++()
        {
            ASSERT(m_position != m_endPosition);
            ++m_position;
            m_set->increaseOperationCountSinceLastCleanup();
            return *this;
        }

        ConstIterator operator++(int)
        {
            ConstIterator temp = *this;
            ++(*this);
            return temp;
        }

        bool operator==(const ConstIterator& other) const { return m_position == other.m_position; }

    private:
        friend class GCWeakHashSet;

        ConstIterator(const GCWeakHashSet& set, typename SetType::const_iterator position)
            : m_set(&set)
            , m_position(position)
            , m_endPosition(set.m_set.end())
        {
        }

        const GCWeakHashSet* m_set { nullptr };
        typename SetType::const_iterator m_position;
        typename SetType::const_iterator m_endPosition;
    };
    using const_iterator = ConstIterator;

    GCWeakHashSet() = default;

    const_iterator begin() const LIFETIME_BOUND { return ConstIterator(*this, m_set.begin()); }
    const_iterator end() const LIFETIME_BOUND { return ConstIterator(*this, m_set.end()); }

    const_iterator find(const T* value) const LIFETIME_BOUND
    {
        increaseOperationCountSinceLastCleanup();
        return ConstIterator(*this, m_set.find(value));
    }

    const_iterator find(const T& value) const LIFETIME_BOUND { return find(&value); }

    AddResult add(const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.add(value);
    }

    AddResult add(const T& value) LIFETIME_BOUND { return add(&value); }

    AddResult add(const KeyType& value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.add(value);
    }

    AddResult add(KeyType&& value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.add(WTF::move(value));
    }

    T* takeAny()
    {
        auto it = begin();
        if (it == end())
            return nullptr;
        return m_set.take(it.m_position).get();
    }

    bool remove(const T* value)
    {
        amortizedCleanupIfNeeded();
        return m_set.remove(value);
    }

    bool remove(const T& value) { return remove(&value); }

    bool remove(const_iterator iterator)
    {
        bool removed = m_set.remove(iterator.m_position);
        amortizedCleanupIfNeeded();
        return removed;
    }

    template<typename Functor>
    bool removeIf(NOESCAPE const Functor& functor)
    {
        bool result = m_set.removeIf([&](const KeyType& item) {
            auto* pointer = item.get();
            return !pointer || functor(*pointer);
        });
        cleanupHappened();
        return result;
    }

    void clear()
    {
        m_set.clear();
        cleanupHappened();
    }

    bool contains(const T* value) const
    {
        increaseOperationCountSinceLastCleanup();
        return m_set.contains(value);
    }

    bool contains(const T& value) const { return contains(&value); }

    unsigned capacity() const { return m_set.capacity(); }

    bool hasNullReferences() const
    {
        unsigned count = 0;
        for (auto& entry : m_set) {
            UNUSED_VARIABLE(entry);
            ++count;
        }
        bool result = count != m_set.size();
        if (result)
            increaseOperationCountSinceLastCleanup(count);
        else
            cleanupHappened();
        return result;
    }

    unsigned computeSize() const { return m_set.computeSize(); }
    unsigned computeSize()
    {
        unsigned result = m_set.computeSize();
        cleanupHappened();
        return result;
    }

    bool computeIsEmpty() const { return m_set.computeIsEmpty(); }
    bool computeIsEmpty()
    {
        bool result = m_set.computeIsEmpty();
        if (result)
            cleanupHappened();
        return result;
    }

    void removeNullReferences()
    {
        m_set.removeWeakNullEntries();
        cleanupHappened();
    }

    void removeWeakNullEntries() { removeNullReferences(); }

    void forEach(NOESCAPE const Function<void(T&)>& callback)
    {
        if constexpr (IsGCAllocatedOrGCBase<std::remove_cv_t<T>>) {
            GCRootedVector<T*> items;
            items.reserveInitialCapacity(m_set.size());
            for (const auto& item : m_set) {
                if (auto* ptr = item.get())
                    items.append(ptr);
            }
            for (auto* item : items)
                callback(*item);
        } else {
            Vector<GCPersistent<T>> items;
            items.reserveInitialCapacity(m_set.size());
            for (const auto& item : m_set) {
                if (auto* ptr = item.get())
                    items.append(ptr);
            }
            for (auto& item : items)
                callback(*item);
        }
    }

private:
    ALWAYS_INLINE unsigned maxOperationCountWithoutCleanup() const
    {
        return std::min(std::numeric_limits<unsigned>::max() / 2, m_set.size()) * 2;
    }

    ALWAYS_INLINE void increaseOperationCountSinceLastCleanup(unsigned operationsPerformed = 1) const
    {
        m_operationCountSinceLastCleanup += operationsPerformed;
    }

    ALWAYS_INLINE void cleanupHappened() const
    {
        m_operationCountSinceLastCleanup = 0;
        m_maxOperationCountWithoutCleanup = maxOperationCountWithoutCleanup();
    }

    ALWAYS_INLINE void amortizedCleanupIfNeeded()
    {
        unsigned operations = ++m_operationCountSinceLastCleanup;
        if (operations > m_maxOperationCountWithoutCleanup)
            removeNullReferences();
    }

    SetType m_set;
    mutable unsigned m_operationCountSinceLastCleanup { 0 };
    mutable unsigned m_maxOperationCountWithoutCleanup { 0 };
};

template<typename KeyType, typename ValueType, typename WeakPtrImplType = WTF::DefaultWeakPtrImpl>
class GCWeakHashMap final {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(GCWeakHashMap);
public:
    using WeakKeyType = GCWeak<KeyType, WeakPtrImplType>;
    using ValueTraits = HashTraits<ValueType>;
    using MapType = HashMap<WeakKeyType, ValueType>;
    static constexpr bool hasLifetimeBoundPeek = WTF::HasLifetimeBoundPeek<ValueTraits>;

    struct WTF_VIEW_TYPE PeekType {
        const WeakKeyType& key;
        ValueType& value;
    };

    struct WTF_VIEW_TYPE ConstPeekType {
        const WeakKeyType& key;
        const ValueType& value;
    };

    template<typename Peek>
    struct WTF_VIEW_TYPE PeekPtr {
        explicit PeekPtr(const Peek& peek)
            : m_peek(peek)
        {
        }
        const Peek& operator*() const { return m_peek; }
        Peek& operator*() { return m_peek; }
        const Peek* operator->() const { return &m_peek; }
        Peek* operator->() { return &m_peek; }
    private:
        Peek m_peek;
    };

    template<typename MapRef, typename IteratorType, typename IteratorPeek>
    class IteratorBase {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = IteratorPeek;
        using difference_type = ptrdiff_t;
        using pointer = PeekPtr<IteratorPeek>;
        using reference = IteratorPeek;

    protected:
        IteratorBase() = default;
        IteratorBase(MapRef& map, IteratorType position)
            : m_map(&map)
            , m_position(position)
            , m_endPosition(map.m_map.end())
        {
        }

        void advance()
        {
            ASSERT(m_position != m_endPosition);
            ++m_position;
            m_map->increaseOperationCountSinceLastCleanup();
        }

        const MapRef* m_map { nullptr };
        IteratorType m_position;
        IteratorType m_endPosition;
    };

    class WTF_VIEW_TYPE Iterator : public IteratorBase<GCWeakHashMap, typename MapType::iterator, PeekType> {
    public:
        using Base = IteratorBase<GCWeakHashMap, typename MapType::iterator, PeekType>;
        Iterator() = default;

        bool operator==(const Iterator& other) const { return Base::m_position == other.Base::m_position; }
        PeekType operator*() const { return { Base::m_position->key, Base::m_position->value }; }
        PeekPtr<PeekType> operator->() const { return PeekPtr<PeekType>(**this); }

        Iterator& operator++() { Base::advance(); return *this; }
        Iterator operator++(int) { auto result = *this; ++*this; return result; }

    private:
        friend class GCWeakHashMap;
        Iterator(GCWeakHashMap& map, typename MapType::iterator position)
            : Base(map, position)
        {
        }
    };

    class WTF_VIEW_TYPE ConstIterator : public IteratorBase<const GCWeakHashMap, typename MapType::const_iterator, ConstPeekType> {
    public:
        using Base = IteratorBase<const GCWeakHashMap, typename MapType::const_iterator, ConstPeekType>;
        ConstIterator() = default;

        bool operator==(const ConstIterator& other) const { return Base::m_position == other.Base::m_position; }
        ConstPeekType operator*() const { return { Base::m_position->key, Base::m_position->value }; }
        PeekPtr<ConstPeekType> operator->() const { return PeekPtr<ConstPeekType>(**this); }

        ConstIterator& operator++() { Base::advance(); return *this; }
        ConstIterator operator++(int) { auto result = *this; ++*this; return result; }

    private:
        friend class GCWeakHashMap;
        ConstIterator(const GCWeakHashMap& map, typename MapType::const_iterator position)
            : Base(map, position)
        {
        }
    };

    struct WTF_VIEW_TYPE AddResult {
        AddResult() = default;
        AddResult(Iterator&& it, bool isNew)
            : iterator(WTF::move(it))
            , isNewEntry(isNew)
        {
        }
        Iterator iterator;
        bool isNewEntry { false };
        explicit operator bool() const { return isNewEntry; }
    };

    using iterator = Iterator;
    using const_iterator = ConstIterator;

    iterator begin() LIFETIME_BOUND { return Iterator(*this, m_map.begin()); }
    iterator end() LIFETIME_BOUND { return Iterator(*this, m_map.end()); }
    const_iterator begin() const LIFETIME_BOUND { return ConstIterator(*this, m_map.begin()); }
    const_iterator end() const LIFETIME_BOUND { return ConstIterator(*this, m_map.end()); }

    template<typename Functor>
    AddResult ensure(const KeyType* key, NOESCAPE const Functor& functor) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        auto result = m_map.ensure(key, functor);
        return AddResult { Iterator(*this, result.iterator), result.isNewEntry };
    }

    template<typename Functor>
    AddResult ensure(const KeyType& key, NOESCAPE const Functor& functor) LIFETIME_BOUND { return ensure(&key, functor); }

    template<typename V>
    AddResult add(const KeyType* key, V&& value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        auto result = m_map.add(key, std::forward<V>(value));
        return AddResult { Iterator(*this, result.iterator), result.isNewEntry };
    }

    template<typename V>
    AddResult add(const KeyType& key, V&& value) LIFETIME_BOUND { return add(&key, std::forward<V>(value)); }

    template<typename V>
    AddResult set(const KeyType* key, V&& value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        auto result = m_map.set(key, std::forward<V>(value));
        return AddResult { Iterator(*this, result.iterator), result.isNewEntry };
    }

    template<typename V>
    AddResult set(const KeyType& key, V&& value) LIFETIME_BOUND { return set(&key, std::forward<V>(value)); }

    iterator find(const KeyType* key) LIFETIME_BOUND
    {
        increaseOperationCountSinceLastCleanup();
        return Iterator(*this, m_map.find(key));
    }

    iterator find(const KeyType& key) LIFETIME_BOUND { return find(&key); }

    const_iterator find(const KeyType* key) const LIFETIME_BOUND
    {
        increaseOperationCountSinceLastCleanup();
        return ConstIterator(*this, m_map.find(key));
    }

    const_iterator find(const KeyType& key) const LIFETIME_BOUND { return find(&key); }

    bool contains(const KeyType* key) const
    {
        increaseOperationCountSinceLastCleanup();
        return m_map.contains(key);
    }

    bool contains(const KeyType& key) const { return contains(&key); }

    typename ValueTraits::TakeType take(const KeyType* key)
    {
        amortizedCleanupIfNeeded();
        return m_map.take(key);
    }

    typename ValueTraits::TakeType take(const KeyType& key) { return take(&key); }

    std::optional<ValueType> takeOptional(const KeyType* key)
    {
        amortizedCleanupIfNeeded();
        return m_map.takeOptional(key);
    }

    std::optional<ValueType> takeOptional(const KeyType& key) { return takeOptional(&key); }

    template<bool lifetimeBound = hasLifetimeBoundPeek> typename ValueTraits::PeekType get(const KeyType* key) const LIFETIME_BOUND requires (lifetimeBound) { return getImpl(key); }
    template<bool lifetimeBound = hasLifetimeBoundPeek> typename ValueTraits::PeekType get(const KeyType* key) const requires (!lifetimeBound) { return getImpl(key); }
    template<bool lifetimeBound = hasLifetimeBoundPeek> typename ValueTraits::PeekType get(const KeyType& key) const LIFETIME_BOUND requires (lifetimeBound) { return getImpl(&key); }
    template<bool lifetimeBound = hasLifetimeBoundPeek> typename ValueTraits::PeekType get(const KeyType& key) const requires (!lifetimeBound) { return getImpl(&key); }

    std::optional<ValueType> getOptional(const KeyType* key) const
    {
        increaseOperationCountSinceLastCleanup();
        return m_map.getOptional(key);
    }

    std::optional<ValueType> getOptional(const KeyType& key) const { return getOptional(&key); }

    bool remove(iterator it)
    {
        bool didRemove = m_map.remove(it.m_position);
        amortizedCleanupIfNeeded();
        return didRemove;
    }

    bool remove(const KeyType* key)
    {
        amortizedCleanupIfNeeded();
        return m_map.remove(key);
    }

    bool remove(const KeyType& key) { return remove(&key); }

    template<typename Functor>
    bool removeIf(NOESCAPE const Functor& functor)
    {
        bool result = m_map.removeIf([&](auto& entry) {
            return !entry.key || functor(entry);
        });
        cleanupHappened();
        return result;
    }

    void clear()
    {
        m_map.clear();
        cleanupHappened();
    }

    unsigned capacity() const { return m_map.capacity(); }

    unsigned computeSize() const { return m_map.computeSize(); }
    unsigned computeSize()
    {
        unsigned result = m_map.computeSize();
        cleanupHappened();
        return result;
    }

    bool computeIsEmpty() const { return m_map.computeIsEmpty(); }
    bool computeIsEmpty()
    {
        bool result = m_map.computeIsEmpty();
        if (result)
            cleanupHappened();
        return result;
    }

    void removeNullReferences()
    {
        m_map.removeWeakNullEntries();
        cleanupHappened();
    }

    void removeWeakNullEntries() { removeNullReferences(); }

private:
    typename ValueTraits::PeekType getImpl(const KeyType* key) const
    {
        increaseOperationCountSinceLastCleanup();
        return m_map.get(key);
    }

    ALWAYS_INLINE unsigned maxOperationCountWithoutCleanup() const
    {
        return std::min(std::numeric_limits<unsigned>::max() / 2, m_map.size()) * 2;
    }

    ALWAYS_INLINE void increaseOperationCountSinceLastCleanup(unsigned operationsPerformed = 1) const
    {
        m_operationCountSinceLastCleanup += operationsPerformed;
    }

    ALWAYS_INLINE void cleanupHappened() const
    {
        m_operationCountSinceLastCleanup = 0;
        m_maxOperationCountWithoutCleanup = maxOperationCountWithoutCleanup();
    }

    ALWAYS_INLINE void amortizedCleanupIfNeeded()
    {
        unsigned operations = ++m_operationCountSinceLastCleanup;
        if (operations > m_maxOperationCountWithoutCleanup)
            removeNullReferences();
    }

    MapType m_map;
    mutable unsigned m_operationCountSinceLastCleanup { 0 };
    mutable unsigned m_maxOperationCountWithoutCleanup { 0 };
};

template<typename T, typename WeakPtrImplType = WTF::DefaultWeakPtrImpl>
class GCWeakListHashSet final {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(GCWeakListHashSet);
public:
    using KeyType = GCWeak<T, WeakPtrImplType>;
    using SetType = ListHashSet<KeyType>;
    using AddResult = typename SetType::AddResult;

    template<typename SetRef, typename IteratorType>
    class IteratorBase {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = KeyType;
        using difference_type = ptrdiff_t;
        using pointer = const KeyType*;
        using reference = const KeyType&;

    protected:
        IteratorBase() = default;
        IteratorBase(SetRef& set, IteratorType position)
            : m_set(&set)
            , m_position(position)
            , m_beginPosition(set.m_set.begin())
            , m_endPosition(set.m_set.end())
        {
        }

        const KeyType& operator*() const { return *m_position; }
        T* get() const { return m_position->get(); }
        RefPtr<T> lock() const { return m_position->lock(); }

        void advance()
        {
            ASSERT(m_position != m_endPosition);
            ++m_position;
            m_set->increaseOperationCountSinceLastCleanup();
        }

        void advanceBackwards()
        {
            ASSERT(m_position != m_beginPosition);
            --m_position;
            while (m_position != m_beginPosition && !get())
                --m_position;
            m_set->increaseOperationCountSinceLastCleanup();
        }

        const SetRef* m_set { nullptr };
        IteratorType m_position;
        IteratorType m_beginPosition;
        IteratorType m_endPosition;
    };

    class WTF_VIEW_TYPE Iterator : public IteratorBase<GCWeakListHashSet, typename SetType::iterator> {
    public:
        using Base = IteratorBase<GCWeakListHashSet, typename SetType::iterator>;
        Iterator() = default;

        bool operator==(const Iterator& other) const { return Base::m_position == other.Base::m_position; }
        using Base::operator*;
        using Base::get;
        using Base::lock;

        Iterator& operator++() { Base::advance(); return *this; }
        Iterator operator++(int) { auto result = *this; ++*this; return result; }
        Iterator& operator--() { Base::advanceBackwards(); return *this; }

    private:
        friend class GCWeakListHashSet;
        Iterator(GCWeakListHashSet& set, typename SetType::iterator position)
            : Base(set, position)
        {
        }
    };

    class WTF_VIEW_TYPE ConstIterator : public IteratorBase<const GCWeakListHashSet, typename SetType::const_iterator> {
    public:
        using Base = IteratorBase<const GCWeakListHashSet, typename SetType::const_iterator>;
        ConstIterator() = default;

        bool operator==(const ConstIterator& other) const { return Base::m_position == other.Base::m_position; }
        using Base::operator*;
        using Base::get;
        using Base::lock;

        ConstIterator& operator++() { Base::advance(); return *this; }
        ConstIterator operator++(int) { auto result = *this; ++*this; return result; }
        ConstIterator& operator--() { Base::advanceBackwards(); return *this; }

    private:
        friend class GCWeakListHashSet;
        ConstIterator(const GCWeakListHashSet& set, typename SetType::const_iterator position)
            : Base(set, position)
        {
        }
    };

    using iterator = Iterator;
    using const_iterator = ConstIterator;

    iterator begin() LIFETIME_BOUND { return Iterator(*this, m_set.begin()); }
    iterator end() LIFETIME_BOUND { return Iterator(*this, m_set.end()); }
    const_iterator begin() const LIFETIME_BOUND { return ConstIterator(*this, m_set.begin()); }
    const_iterator end() const LIFETIME_BOUND { return ConstIterator(*this, m_set.end()); }

    iterator find(const T* value) LIFETIME_BOUND
    {
        increaseOperationCountSinceLastCleanup();
        return Iterator(*this, m_set.find(value));
    }

    iterator find(const T& value) LIFETIME_BOUND { return find(&value); }

    const_iterator find(const T* value) const LIFETIME_BOUND
    {
        increaseOperationCountSinceLastCleanup();
        return ConstIterator(*this, m_set.find(value));
    }

    const_iterator find(const T& value) const LIFETIME_BOUND { return find(&value); }

    bool contains(const T* value) const
    {
        increaseOperationCountSinceLastCleanup();
        return m_set.contains(value);
    }

    bool contains(const T& value) const { return contains(&value); }

    AddResult add(const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.add(value);
    }

    AddResult add(const T& value) LIFETIME_BOUND { return add(&value); }

    AddResult appendOrMoveToLast(const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.appendOrMoveToLast(value);
    }

    AddResult appendOrMoveToLast(const T& value) LIFETIME_BOUND { return appendOrMoveToLast(&value); }

    AddResult prependOrMoveToFirst(const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.prependOrMoveToFirst(value);
    }

    AddResult prependOrMoveToFirst(const T& value) LIFETIME_BOUND { return prependOrMoveToFirst(&value); }

    AddResult insertBefore(const T* beforeValue, const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.insertBefore(beforeValue, value);
    }

    AddResult insertBefore(const T& beforeValue, const T& value) LIFETIME_BOUND { return insertBefore(&beforeValue, &value); }

    AddResult insertBefore(iterator it, const T* value) LIFETIME_BOUND
    {
        amortizedCleanupIfNeeded();
        return m_set.insertBefore(it.m_position, value);
    }

    AddResult insertBefore(iterator it, const T& value) LIFETIME_BOUND { return insertBefore(it, &value); }

    bool remove(const T* value)
    {
        amortizedCleanupIfNeeded();
        return m_set.remove(value);
    }

    bool remove(const T& value) { return remove(&value); }

    bool remove(iterator it)
    {
        if (it == end() || !it.get())
            return false;
        bool result = m_set.remove(it.m_position);
        amortizedCleanupIfNeeded();
        return result;
    }

    template<typename Functor>
    bool removeIf(NOESCAPE const Functor& functor)
    {
        bool result = m_set.removeIf([&](const KeyType& item) {
            auto* pointer = item.get();
            return !pointer || functor(*pointer);
        });
        cleanupHappened();
        return result;
    }

    T* first() const
    {
        auto it = begin();
        return it == end() ? nullptr : it.get();
    }

    T* last() const
    {
        auto it = end();
        if (it == begin())
            return nullptr;
        --it;
        return it.get();
    }

    T* takeFirst()
    {
        auto it = begin();
        if (it == end())
            return nullptr;
        T* result = it.get();
        m_set.remove(it.m_position);
        amortizedCleanupIfNeeded();
        return result;
    }

    void clear()
    {
        m_set.clear();
        cleanupHappened();
    }

    unsigned capacity() const { return m_set.capacity(); }

    unsigned computeSize() const { return m_set.computeSize(); }
    unsigned computeSize()
    {
        unsigned result = m_set.computeSize();
        cleanupHappened();
        return result;
    }

    bool computeIsEmpty() const { return m_set.computeIsEmpty(); }
    bool computeIsEmpty()
    {
        bool result = m_set.computeIsEmpty();
        if (result)
            cleanupHappened();
        return result;
    }

    void removeNullReferences()
    {
        m_set.removeWeakNullEntries();
        cleanupHappened();
    }

    void removeWeakNullEntries() { removeNullReferences(); }

    void forEach(NOESCAPE const Function<void(T&)>& callback)
    {
        if constexpr (IsGCAllocatedOrGCBase<std::remove_cv_t<T>>) {
            GCRootedVector<T*> items;
            items.reserveInitialCapacity(m_set.size());
            for (const auto& item : m_set) {
                if (auto* ptr = item.get())
                    items.append(ptr);
            }
            for (auto* item : items)
                callback(*item);
        } else {
            Vector<GCPersistent<T>> items;
            items.reserveInitialCapacity(m_set.size());
            for (const auto& item : m_set) {
                if (auto* ptr = item.get())
                    items.append(ptr);
            }
            for (auto& item : items)
                callback(*item);
        }
    }

private:
    ALWAYS_INLINE unsigned maxOperationCountWithoutCleanup() const
    {
        return std::min(std::numeric_limits<unsigned>::max() / 2, m_set.size()) * 2;
    }

    ALWAYS_INLINE void increaseOperationCountSinceLastCleanup(unsigned operationsPerformed = 1) const
    {
        m_operationCountSinceLastCleanup += operationsPerformed;
    }

    ALWAYS_INLINE void cleanupHappened() const
    {
        m_operationCountSinceLastCleanup = 0;
        m_maxOperationCountWithoutCleanup = maxOperationCountWithoutCleanup();
    }

    ALWAYS_INLINE void amortizedCleanupIfNeeded()
    {
        unsigned operations = ++m_operationCountSinceLastCleanup;
        if (operations > m_maxOperationCountWithoutCleanup)
            removeNullReferences();
    }

    SetType m_set;
    mutable unsigned m_operationCountSinceLastCleanup { 0 };
    mutable unsigned m_maxOperationCountWithoutCleanup { 0 };
};

template<typename T>
using SingleThreadGCWeakHashSet = GCWeakHashSet<T, SingleThreadWeakPtrImpl>;

template<typename KeyType, typename ValueType>
using SingleThreadGCWeakHashMap = GCWeakHashMap<KeyType, ValueType, SingleThreadWeakPtrImpl>;

template<typename T>
using SingleThreadGCWeakListHashSet = GCWeakListHashSet<T, SingleThreadWeakPtrImpl>;

} // namespace WebCore
