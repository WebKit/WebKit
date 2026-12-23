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

#include <WebCore/GCRootedMalloc.h>
#include <concepts>
#include <initializer_list>
#include <span>
#include <utility>
#include <wtf/Deque.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Vector.h>

namespace WebCore {

template<typename T, size_t inlineCapacity = 0, typename OverflowHandler = CrashOnOverflow, size_t minCapacity = 16>
class GCRootedVector final {
    WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW;
public:
    using StorageType = WTF::Vector<T, inlineCapacity, OverflowHandler, minCapacity, GCRootedMalloc>;
    using ValueType = T;
    using value_type = T;
    using iterator = typename StorageType::iterator;
    using const_iterator = typename StorageType::const_iterator;
    using reverse_iterator = typename StorageType::reverse_iterator;
    using const_reverse_iterator = typename StorageType::const_reverse_iterator;

    GCRootedVector() { checkOnStackIfInline(); }
    explicit GCRootedVector(size_t size) : m_impl(size) { checkOnStackIfInline(); }
    GCRootedVector(ReserveCapacityTag tag, size_t capacity) : m_impl(tag, capacity) { checkOnStackIfInline(); }
    GCRootedVector(std::initializer_list<T> list) : m_impl(list) { checkOnStackIfInline(); }
    GCRootedVector(const GCRootedVector& other) : m_impl(other.m_impl) { checkOnStackIfInline(); }
    GCRootedVector(GCRootedVector&& other) : m_impl(WTF::move(other.m_impl)) { checkOnStackIfInline(); }

    GCRootedVector& operator=(const GCRootedVector& other) { m_impl = other.m_impl; return *this; }
    GCRootedVector& operator=(GCRootedVector&& other) { m_impl = WTF::move(other.m_impl); return *this; }

    size_t size() const { return m_impl.size(); }
    size_t capacity() const { return m_impl.capacity(); }
    bool isEmpty() const { return m_impl.isEmpty(); }
    bool empty() const { return m_impl.isEmpty(); }

    iterator begin() LIFETIME_BOUND { return m_impl.begin(); }
    iterator end() LIFETIME_BOUND { return m_impl.end(); }
    const_iterator begin() const LIFETIME_BOUND { return m_impl.begin(); }
    const_iterator end() const LIFETIME_BOUND { return m_impl.end(); }
    reverse_iterator rbegin() LIFETIME_BOUND { return m_impl.rbegin(); }
    reverse_iterator rend() LIFETIME_BOUND { return m_impl.rend(); }
    const_reverse_iterator rbegin() const LIFETIME_BOUND { return m_impl.rbegin(); }
    const_reverse_iterator rend() const LIFETIME_BOUND { return m_impl.rend(); }

    std::span<const T> span() const LIFETIME_BOUND { return m_impl.span(); }
    std::span<T> mutableSpan() LIFETIME_BOUND { return m_impl.mutableSpan(); }
    std::span<const T> subspan(size_t offset, size_t count = std::dynamic_extent) const LIFETIME_BOUND { return m_impl.subspan(offset, count); }

    T& at(size_t i) LIFETIME_BOUND { return m_impl.at(i); }
    const T& at(size_t i) const LIFETIME_BOUND { return m_impl.at(i); }
    T& operator[](size_t i) LIFETIME_BOUND { return m_impl[i]; }
    const T& operator[](size_t i) const LIFETIME_BOUND { return m_impl[i]; }

    T& first() LIFETIME_BOUND { return m_impl.first(); }
    const T& first() const LIFETIME_BOUND { return m_impl.first(); }
    T& last() LIFETIME_BOUND { return m_impl.last(); }
    const T& last() const LIFETIME_BOUND { return m_impl.last(); }
    T takeLast() { return m_impl.takeLast(); }

    template<typename U> void append(U&& value) { m_impl.append(std::forward<U>(value)); }
    template<typename U> void uncheckedAppend(U&& value) { m_impl.uncheckedAppend(std::forward<U>(value)); }
    template<typename... Args> void constructAndAppend(Args&&... args) { m_impl.constructAndAppend(std::forward<Args>(args)...); }
    template<typename OtherVector> void appendVector(const OtherVector& other) { m_impl.appendVector(other); }
    template<typename OtherT, size_t otherInlineCapacity, typename OtherOverflowHandler, size_t otherMinCapacity>
    void appendVector(const GCRootedVector<OtherT, otherInlineCapacity, OtherOverflowHandler, otherMinCapacity>& other) { m_impl.appendVector(other.storage()); }
    template<typename InputIterator> void appendRange(InputIterator first, InputIterator last) { m_impl.appendRange(first, last); }
    template<typename U> void insert(size_t position, U&& value) { m_impl.insert(position, std::forward<U>(value)); }

    void removeAt(size_t position) { m_impl.removeAt(position); }
    void removeAt(size_t position, size_t length) { m_impl.removeAt(position, length); }
    void removeLast() { m_impl.removeLast(); }
    template<typename U> bool removeFirst(const U& value) { return m_impl.removeFirst(value); }
    template<typename Predicate> bool removeFirstMatching(NOESCAPE const Predicate& predicate, size_t startIndex = 0) { return m_impl.removeFirstMatching(predicate, startIndex); }
    template<typename U> size_t removeAll(const U& value) { return m_impl.removeAll(value); }
    template<typename Predicate> size_t removeAllMatching(NOESCAPE const Predicate& predicate) { return m_impl.removeAllMatching(predicate); }

    void clear() { m_impl.clear(); }
    void shrink(size_t size) { m_impl.shrink(size); }
    void grow(size_t size) { m_impl.grow(size); }
    void resize(size_t size) { m_impl.resize(size); }
    void reserveInitialCapacity(size_t capacity) { m_impl.reserveInitialCapacity(capacity); }
    void reserveCapacity(size_t capacity) { m_impl.reserveCapacity(capacity); }
    void shrinkToFit() { m_impl.shrinkToFit(); }
    void reverse() { m_impl.reverse(); }

    template<typename U> bool contains(const U& value) const { return m_impl.contains(value); }
    template<typename U> size_t find(const U& value) const { return m_impl.find(value); }
    template<typename Predicate> size_t findIf(NOESCAPE const Predicate& predicate) const { return m_impl.findIf(predicate); }
    template<typename U> size_t reverseFind(const U& value) const { return m_impl.reverseFind(value); }
    template<typename Predicate> size_t reverseFindIf(NOESCAPE const Predicate& predicate) const { return m_impl.reverseFindIf(predicate); }

    void swap(GCRootedVector& other) { m_impl.swap(other.m_impl); }

    StorageType& storage() LIFETIME_BOUND { return m_impl; }
    const StorageType& storage() const LIFETIME_BOUND { return m_impl; }

private:
    ALWAYS_INLINE void checkOnStackIfInline() const
    {
#if ASSERT_ENABLED
        if constexpr (inlineCapacity > 0)
            assertGCRootedContainerIsOnCurrentThreadStack(this);
#endif
    }

    StorageType m_impl;
};

template<typename ValueArg, typename HashArg = DefaultHash<ValueArg>, typename TraitsArg = HashTraits<ValueArg>>
class GCRootedHashSet final {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    using StorageType = WTF::HashSet<ValueArg, HashArg, TraitsArg, WTF::HashTableTraits, GCRootedMalloc>;
    using ValueType = typename StorageType::ValueType;
    using iterator = typename StorageType::iterator;
    using const_iterator = typename StorageType::const_iterator;
    using AddResult = typename StorageType::AddResult;

    GCRootedHashSet() = default;
    GCRootedHashSet(std::initializer_list<ValueArg> list)
        : m_impl(list)
    {
    }
    GCRootedHashSet(const GCRootedHashSet&) = default;
    GCRootedHashSet(GCRootedHashSet&&) = default;
    GCRootedHashSet& operator=(const GCRootedHashSet&) = default;
    GCRootedHashSet& operator=(GCRootedHashSet&&) = default;

    void swap(GCRootedHashSet& other) { m_impl.swap(other.m_impl); }

    unsigned size() const { return m_impl.size(); }
    unsigned capacity() const { return m_impl.capacity(); }
    bool isEmpty() const { return m_impl.isEmpty(); }
    void reserveInitialCapacity(unsigned keyCount) { m_impl.reserveInitialCapacity(keyCount); }

    iterator begin() const LIFETIME_BOUND { return m_impl.begin(); }
    iterator end() const LIFETIME_BOUND { return m_impl.end(); }

    iterator find(const ValueType& value) const LIFETIME_BOUND { return m_impl.find(value); }
    bool contains(const ValueType& value) const { return m_impl.contains(value); }

    AddResult add(const ValueType& value) LIFETIME_BOUND { return m_impl.add(value); }
    AddResult add(ValueType&& value) LIFETIME_BOUND { return m_impl.add(WTF::move(value)); }
    void addVoid(const ValueType& value) { m_impl.addVoid(value); }
    void addVoid(ValueType&& value) { m_impl.addVoid(WTF::move(value)); }
    void addAssumingAbsent(ValueType&& value) { m_impl.addAssumingAbsent(WTF::move(value)); }

    template<typename ContainerType> bool addAll(ContainerType&& container) { return m_impl.addAll(std::forward<ContainerType>(container)); }
    template<typename ContainerType> bool removeAll(const ContainerType& container) { return m_impl.removeAll(container); }

    bool remove(const ValueType& value) { return m_impl.remove(value); }
    bool remove(iterator it) { return m_impl.remove(it); }
    bool removeIf(NOESCAPE const Invocable<bool(const ValueType&)> auto& functor) { return m_impl.removeIf(functor); }
    void clear() { m_impl.clear(); }

    auto take(const ValueType& value) { return m_impl.take(value); }
    auto take(iterator it) { return m_impl.take(it); }
    auto takeAny() { return m_impl.takeAny(); }

    StorageType& storage() LIFETIME_BOUND { return m_impl; }
    const StorageType& storage() const LIFETIME_BOUND { return m_impl; }

private:
    StorageType m_impl;
};

template<typename KeyArg, typename MappedArg, typename HashArg = DefaultHash<KeyArg>, typename KeyTraitsArg = HashTraits<KeyArg>, typename MappedTraitsArg = HashTraits<MappedArg>>
class GCRootedHashMap final {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    using StorageType = WTF::HashMap<KeyArg, MappedArg, HashArg, KeyTraitsArg, MappedTraitsArg, WTF::HashTableTraits, GCRootedMalloc>;
    using KeyType = typename StorageType::KeyType;
    using MappedType = typename StorageType::MappedType;
    using KeyValuePairType = typename StorageType::KeyValuePairType;
    using iterator = typename StorageType::iterator;
    using const_iterator = typename StorageType::const_iterator;
    using AddResult = typename StorageType::AddResult;

    GCRootedHashMap() = default;
    GCRootedHashMap(std::initializer_list<KeyValuePairType> list)
        : m_impl(list)
    {
    }
    GCRootedHashMap(const GCRootedHashMap&) = default;
    GCRootedHashMap(GCRootedHashMap&&) = default;
    GCRootedHashMap& operator=(const GCRootedHashMap&) = default;
    GCRootedHashMap& operator=(GCRootedHashMap&&) = default;

    void swap(GCRootedHashMap& other) { m_impl.swap(other.m_impl); }

    unsigned size() const { return m_impl.size(); }
    unsigned capacity() const { return m_impl.capacity(); }
    bool isEmpty() const { return m_impl.isEmpty(); }
    void reserveInitialCapacity(unsigned keyCount) { m_impl.reserveInitialCapacity(keyCount); }

    iterator begin() LIFETIME_BOUND { return m_impl.begin(); }
    iterator end() LIFETIME_BOUND { return m_impl.end(); }
    const_iterator begin() const LIFETIME_BOUND { return m_impl.begin(); }
    const_iterator end() const LIFETIME_BOUND { return m_impl.end(); }

    auto keys() LIFETIME_BOUND { return m_impl.keys(); }
    auto keys() const LIFETIME_BOUND { return m_impl.keys(); }
    auto values() LIFETIME_BOUND { return m_impl.values(); }
    auto values() const LIFETIME_BOUND { return m_impl.values(); }

    iterator find(const KeyType& key) LIFETIME_BOUND { return m_impl.find(key); }
    const_iterator find(const KeyType& key) const LIFETIME_BOUND { return m_impl.find(key); }
    bool contains(const KeyType& key) const { return m_impl.contains(key); }

    auto get(const KeyType& key) const { return m_impl.get(key); }
    auto getOptional(const KeyType& key) const { return m_impl.getOptional(key); }
    auto inlineGet(const KeyType& key) const { return m_impl.inlineGet(key); }

    template<typename V> AddResult set(const KeyType& key, V&& value) LIFETIME_BOUND { return m_impl.set(key, std::forward<V>(value)); }
    template<typename V> AddResult set(KeyType&& key, V&& value) LIFETIME_BOUND { return m_impl.set(WTF::move(key), std::forward<V>(value)); }
    template<typename V> AddResult add(const KeyType& key, V&& value) LIFETIME_BOUND { return m_impl.add(key, std::forward<V>(value)); }
    template<typename V> AddResult add(KeyType&& key, V&& value) LIFETIME_BOUND { return m_impl.add(WTF::move(key), std::forward<V>(value)); }
    template<typename V> AddResult fastAdd(const KeyType& key, V&& value) LIFETIME_BOUND { return m_impl.fastAdd(key, std::forward<V>(value)); }
    template<typename V> AddResult fastAdd(KeyType&& key, V&& value) LIFETIME_BOUND { return m_impl.fastAdd(WTF::move(key), std::forward<V>(value)); }

    template<typename Functor> AddResult ensure(const KeyType& key, NOESCAPE Functor&& functor) LIFETIME_BOUND { return m_impl.ensure(key, std::forward<Functor>(functor)); }
    template<typename Functor> AddResult ensure(KeyType&& key, NOESCAPE Functor&& functor) LIFETIME_BOUND { return m_impl.ensure(WTF::move(key), std::forward<Functor>(functor)); }

    bool remove(const KeyType& key) { return m_impl.remove(key); }
    bool remove(iterator it) { return m_impl.remove(it); }
    template<typename Functor> bool removeIf(NOESCAPE const Functor& functor) { return m_impl.removeIf(functor); }
    void clear() { m_impl.clear(); }

    auto take(const KeyType& key) { return m_impl.take(key); }
    auto takeOptional(const KeyType& key) { return m_impl.takeOptional(key); }

    StorageType& storage() LIFETIME_BOUND { return m_impl; }
    const StorageType& storage() const LIFETIME_BOUND { return m_impl; }

private:
    StorageType m_impl;
};

template<typename T, size_t inlineCapacity = 0>
class GCRootedDeque final {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    using StorageType = WTF::Deque<T, inlineCapacity, GCRootedMalloc>;
    using ValueType = T;
    using iterator = typename StorageType::iterator;
    using const_iterator = typename StorageType::const_iterator;
    using reverse_iterator = typename StorageType::reverse_iterator;
    using const_reverse_iterator = typename StorageType::const_reverse_iterator;

    GCRootedDeque() { checkOnStackIfInline(); }
    GCRootedDeque(std::initializer_list<T> list) : m_impl(list) { checkOnStackIfInline(); }
    GCRootedDeque(const GCRootedDeque& other) : m_impl(other.m_impl) { checkOnStackIfInline(); }
    GCRootedDeque(GCRootedDeque&& other) : m_impl(WTF::move(other.m_impl)) { checkOnStackIfInline(); }

    GCRootedDeque& operator=(const GCRootedDeque& other) { m_impl = other.m_impl; return *this; }
    GCRootedDeque& operator=(GCRootedDeque&& other) { m_impl = WTF::move(other.m_impl); return *this; }

    void swap(GCRootedDeque& other) { m_impl.swap(other.m_impl); }

    size_t size() const { return m_impl.size(); }
    bool isEmpty() const { return m_impl.isEmpty(); }
    bool canAppendWithoutExpanding() const { return m_impl.canAppendWithoutExpanding(); }

    iterator begin() LIFETIME_BOUND { return m_impl.begin(); }
    iterator end() LIFETIME_BOUND { return m_impl.end(); }
    const_iterator begin() const LIFETIME_BOUND { return m_impl.begin(); }
    const_iterator end() const LIFETIME_BOUND { return m_impl.end(); }
    reverse_iterator rbegin() LIFETIME_BOUND { return m_impl.rbegin(); }
    reverse_iterator rend() LIFETIME_BOUND { return m_impl.rend(); }
    const_reverse_iterator rbegin() const LIFETIME_BOUND { return m_impl.rbegin(); }
    const_reverse_iterator rend() const LIFETIME_BOUND { return m_impl.rend(); }

    template<typename U> bool contains(const U& value) const { return m_impl.contains(value); }

    T& first() LIFETIME_BOUND { return m_impl.first(); }
    const T& first() const LIFETIME_BOUND { return m_impl.first(); }
    T takeFirst() { return m_impl.takeFirst(); }

    T& last() LIFETIME_BOUND { return m_impl.last(); }
    const T& last() const LIFETIME_BOUND { return m_impl.last(); }
    T takeLast() { return m_impl.takeLast(); }

    void append(T&& value) { m_impl.append(WTF::move(value)); }
    template<typename U> void append(U&& value) { m_impl.append(std::forward<U>(value)); }
    void uncheckedAppend(T&& value) { m_impl.uncheckedAppend(WTF::move(value)); }
    template<typename U> void uncheckedAppend(U&& value) { m_impl.uncheckedAppend(std::forward<U>(value)); }
    template<typename... Args> void constructAndAppend(Args&&... args) { m_impl.constructAndAppend(std::forward<Args>(args)...); }
    template<typename U> void prepend(U&& value) { m_impl.prepend(std::forward<U>(value)); }

    void removeFirst() { m_impl.removeFirst(); }
    void removeLast() { m_impl.removeLast(); }
    void remove(iterator& it) { m_impl.remove(it); }
    void remove(const_iterator& it) { m_impl.remove(it); }
    template<std::predicate<T&> Predicate> size_t removeAllMatching(NOESCAPE const Predicate& predicate) { return m_impl.removeAllMatching(predicate); }
    template<std::predicate<T&> Predicate> bool removeFirstMatching(NOESCAPE const Predicate& predicate) { return m_impl.removeFirstMatching(predicate); }

    void clear() { m_impl.clear(); }

    template<std::predicate<T&> Predicate> iterator findIf(NOESCAPE const Predicate& predicate) LIFETIME_BOUND { return m_impl.findIf(predicate); }
    template<std::predicate<const T&> Predicate> const_iterator findIf(NOESCAPE const Predicate& predicate) const LIFETIME_BOUND { return m_impl.findIf(predicate); }
    template<std::predicate<const T&> Predicate> bool containsIf(NOESCAPE const Predicate& predicate) const { return m_impl.containsIf(predicate); }

    StorageType& storage() LIFETIME_BOUND { return m_impl; }
    const StorageType& storage() const LIFETIME_BOUND { return m_impl; }

private:
    ALWAYS_INLINE void checkOnStackIfInline() const
    {
#if ASSERT_ENABLED
        if constexpr (inlineCapacity > 0)
            assertGCRootedContainerIsOnCurrentThreadStack(this);
#endif
    }

    StorageType m_impl;
};

} // namespace WebCore
