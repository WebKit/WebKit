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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <utility>
#include <wtf/CheckedArithmetic.h>
#include <wtf/Compiler.h>
#include <wtf/FastMalloc.h>
#include <wtf/Forward.h>
#include <wtf/HashTraits.h>
#include <wtf/MathExtras.h>
#include <wtf/StdLibExtras.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace WTF {

template<typename Key, typename Value, typename Extractor, typename HashFunctions, typename Traits, typename KeyTraits, typename Malloc>
class OrderedHashTable;

template<typename TableType, typename ValueType>
class OrderedHashTableIterator;

template<typename TableType, typename ValueType>
class OrderedHashTableConstIterator;

template<typename TableType, typename ValueType>
class OrderedHashTableReverseIterator;

template<typename TableType, typename ValueType>
class OrderedHashTableConstReverseIterator;

// An insertion-ordered hash table. Entries are appended to a dense array in insertion order and
// an open-addressed bucket array maps hashes to entry indices. Removal marks the entry deleted
// in place; deleted entries are squeezed out when the table is compacted or rehashed.
//
// The object itself is a single pointer. Everything else lives in one allocation:
//
//     [ TableHeader | uint32_t buckets[bucketCount] | pad | ValueType entries[entriesCapacity] ]
//
// where entriesCapacity is derived from bucketCount. The buckets sit at a fixed offset, and the
// padding is empty unless alignof(ValueType) > sizeof(TableHeader).
template<typename Key, typename Value, typename Extractor, typename HashFunctions, typename Traits, typename KeyTraits, typename Malloc>
class OrderedHashTable final {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(OrderedHashTable);
public:
    using KeyType = Key;
    using ValueType = Value;

    struct WTF_VIEW_TYPE AddResult {
        using IteratorType = OrderedHashTableIterator<OrderedHashTable, ValueType>;
        IteratorType iterator;
        bool isNewEntry;
    };

    using iterator = OrderedHashTableIterator<OrderedHashTable, ValueType>;
    using const_iterator = OrderedHashTableConstIterator<OrderedHashTable, ValueType>;
    using reverse_iterator = OrderedHashTableReverseIterator<OrderedHashTable, ValueType>;
    using const_reverse_iterator = OrderedHashTableConstReverseIterator<OrderedHashTable, ValueType>;

    OrderedHashTable() = default;

    OrderedHashTable(const OrderedHashTable& other)
    {
        uint32_t otherLiveCount = other.liveCount();
        if (!otherLiveCount)
            return;
        uint32_t newBucketCount = bucketCountForKeyCount(otherLiveCount);
        TableHeader* table = allocateTable(newBucketCount);
        m_table = table;
        uint32_t* newBuckets = bucketsForTable(table);
        ValueType* newEntries = entriesForTable(table, newBucketCount);
        const ValueType* otherEntries = entriesForTable(other.m_table);
        uint32_t otherEntriesLength = other.m_table->entriesLength;
        uint32_t newLength = 0;
        for (uint32_t i = other.m_table->firstAliveIndex; i < otherEntriesLength; ++i) {
            if (isDeletedEntry(otherEntries[i]))
                continue;
            new (NotNull, std::addressof(newEntries[newLength])) ValueType(otherEntries[i]);
            insertIntoFreshBuckets(newBuckets, newBucketCount, newEntries[newLength], newLength);
            ++newLength;
        }
        // Entries are packed at [0, entriesLength), so firstAliveIndex stays 0.
        table->entriesLength = newLength;
        table->liveCount = newLength;
        ASSERT(!table->firstAliveIndex);
    }

    OrderedHashTable(OrderedHashTable&& other) noexcept
        : m_table(std::exchange(other.m_table, nullptr))
    {
    }

    OrderedHashTable& operator=(const OrderedHashTable& other)
    {
        if (this != &other) {
            OrderedHashTable tmp(other);
            swap(tmp);
        }
        return *this;
    }

    OrderedHashTable& operator=(OrderedHashTable&& other) noexcept
    {
        OrderedHashTable tmp(WTF::move(other));
        swap(tmp);
        return *this;
    }

    ~OrderedHashTable()
    {
        if (m_table)
            deallocateTable(std::exchange(m_table, nullptr));
    }

    void swap(OrderedHashTable& other)
    {
        std::swap(m_table, other.m_table);
    }

    unsigned size() const { return liveCount(); }
    unsigned capacity() const { return entriesCapacity(); }
    bool isEmpty() const { return !liveCount(); }

    iterator begin() LIFETIME_BOUND
    {
        if (isEmpty())
            return end();
        assertFirstAliveIndexIsValid();
        return iterator(this, entriesForTable(m_table), m_table->firstAliveIndex);
    }

    iterator end() LIFETIME_BOUND
    {
        return iterator(this, entries(), entriesLength());
    }

    const_iterator begin() const LIFETIME_BOUND
    {
        if (isEmpty())
            return end();
        assertFirstAliveIndexIsValid();
        return const_iterator(this, entriesForTable(m_table), m_table->firstAliveIndex);
    }

    const_iterator end() const LIFETIME_BOUND
    {
        return const_iterator(this, entries(), entriesLength());
    }

    reverse_iterator rbegin() LIFETIME_BOUND
    {
        if (isEmpty())
            return rend();
        return reverse_iterator(this, m_table->entriesLength);
    }

    reverse_iterator rend() LIFETIME_BOUND
    {
        return reverse_iterator(this, 0);
    }

    const_reverse_iterator rbegin() const LIFETIME_BOUND
    {
        if (isEmpty())
            return rend();
        return const_reverse_iterator(this, m_table->entriesLength);
    }

    const_reverse_iterator rend() const LIFETIME_BOUND
    {
        return const_reverse_iterator(this, 0);
    }

    ValueType* lookup(const KeyType& key) LIFETIME_BOUND
    {
        return entryAtIndexOrNull(lookupIndex<HashFunctions>(key));
    }

    const ValueType* lookup(const KeyType& key) const LIFETIME_BOUND
    {
        return const_cast<OrderedHashTable*>(this)->lookup(key);
    }

    template<typename HashTranslator, typename T>
    ValueType* lookup(const T& key) LIFETIME_BOUND
    {
        return entryAtIndexOrNull(lookupIndex<HashTranslator>(key));
    }

    template<typename HashTranslator, typename T>
    const ValueType* lookup(const T& key) const LIFETIME_BOUND
    {
        return const_cast<OrderedHashTable*>(this)->template lookup<HashTranslator>(key);
    }

    iterator find(const KeyType& key) LIFETIME_BOUND
    {
        uint32_t index = lookupIndex<HashFunctions>(key);
        if (index == noEntry)
            return end();
        return iterator(this, entriesForTable(m_table), index);
    }

    const_iterator find(const KeyType& key) const LIFETIME_BOUND
    {
        uint32_t index = lookupIndex<HashFunctions>(key);
        if (index == noEntry)
            return end();
        return const_iterator(this, entriesForTable(m_table), index);
    }

    template<typename HashTranslator, typename T>
    iterator find(const T& key) LIFETIME_BOUND
    {
        uint32_t index = lookupIndex<HashTranslator>(key);
        if (index == noEntry)
            return end();
        return iterator(this, entriesForTable(m_table), index);
    }

    template<typename HashTranslator, typename T>
    const_iterator find(const T& key) const LIFETIME_BOUND
    {
        return const_cast<OrderedHashTable*>(this)->template find<HashTranslator>(key);
    }

    bool contains(const KeyType& key) const
    {
        return lookupIndex<HashFunctions>(key) != noEntry;
    }

    template<typename HashTranslator, typename T>
    bool contains(const T& key) const
    {
        return lookupIndex<HashTranslator>(key) != noEntry;
    }

    AddResult add(const KeyType& key, NOESCAPE const auto& valueFunctor) LIFETIME_BOUND
    {
        return internalAdd(key, valueFunctor);
    }

    AddResult add(KeyType&& key, NOESCAPE const auto& valueFunctor) LIFETIME_BOUND
    {
        return internalAdd(std::forward<KeyType>(key), valueFunctor);
    }

    template<typename HashTranslator, typename K>
    AddResult add(K&& key, NOESCAPE const auto& valueFunctor) LIFETIME_BOUND
    {
        if (!m_table) [[unlikely]]
            m_table = allocateTable(initialBucketCount);

        TableHeader* table = m_table;
        uint32_t bucketCount = table->bucketCount;
        uint32_t entriesLength = table->entriesLength;
        uint32_t liveCount = table->liveCount;
        uint32_t* buckets = bucketsForTable(table);
        ValueType* entries = entriesForTable(table, bucketCount);
        uint32_t hash = HashTranslator::hash(key);
        auto [existingIndex, insertSlot] = probeForAdd<HashTranslator>(entries, buckets, bucketCount, key, hash);
        if (existingIndex != noEntry)
            return { iterator(this, entries, existingIndex), false };

        if (entriesLength == entriesCapacityFromBucketCount(bucketCount)) [[unlikely]]
            return translatorAddAfterRehash<HashTranslator>(hash, std::forward<K>(key), valueFunctor);

        // When the table has no live entries, firstAliveIndex == entriesLength already, so
        // appending keeps the invariant without touching it.
        ASSERT(liveCount || table->firstAliveIndex == entriesLength);
        ValueType& slot = entries[entriesLength];
        // translate call may assume that entry is empty-initialized.
        constructEmptyEntry(slot);
        HashTranslator::translate(slot, std::forward<K>(key), valueFunctor);
        buckets[insertSlot] = entriesLength;
        table->entriesLength = entriesLength + 1;
        table->liveCount = liveCount + 1;
        return { iterator(this, entries, entriesLength), true };
    }

    void remove(iterator it)
    {
        ASSERT(it.m_table == this);
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(it.m_index < entriesLength());
        removeEntryAtIndex(it.m_index);
    }

    void remove(const_iterator it)
    {
        ASSERT(it.m_table == this);
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(it.m_index < entriesLength());
        removeEntryAtIndex(it.m_index);
    }

    void remove(const KeyType& key)
    {
        auto it = find(key);
        if (it != end())
            remove(it);
    }

    bool removeIf(NOESCAPE const auto& functor)
    {
        if (!m_table)
            return false;

        // Defer shrinkIfNeeded until after the loop. Shrinking reallocates the table
        // and resets entriesLength, which would invalidate iteration.
        ValueType* entries = entriesForTable(m_table);
        bool changed = false;
        for (uint32_t i = m_table->firstAliveIndex; i < m_table->entriesLength; ++i) {
            if (!isDeletedEntry(entries[i]) && functor(entries[i])) {
                hashTraitsDeleteBucket<Traits>(entries[i]);
                --m_table->liveCount;
                changed = true;
            }
        }
        if (changed) {
            advanceFirstAliveIndex();
            shrinkIfNeeded();
        }
        return changed;
    }

    void clear()
    {
        // Detach the storage before destroying entries, so a destructor that looks at
        // this table sees it empty rather than half torn down.
        OrderedHashTable().swap(*this);
    }

    void reserveInitialCapacity(unsigned keyCount)
    {
        ASSERT(isEmpty());
        ASSERT(!entriesLength());
        if (!keyCount)
            return;
        uint32_t newBucketCount = bucketCountForKeyCount(keyCount);
        if (newBucketCount > bucketCount())
            deallocateTable(std::exchange(m_table, allocateTable(newBucketCount)));
    }

    // Internal accessors used by iterators
    ValueType* entries() { return m_table ? entriesForTable(m_table) : nullptr; }
    const ValueType* entries() const { return m_table ? entriesForTable(m_table) : nullptr; }
    uint32_t entriesLength() const { return m_table ? m_table->entriesLength : 0; }

    static bool isDeletedEntry(const ValueType& value)
    {
        return KeyTraits::isDeletedValue(Extractor::extract(value));
    }

private:
    // Invariant, whenever m_table is non-null:
    //   - liveCount == 0 implies firstAliveIndex == entriesLength.
    //   - liveCount > 0 implies firstAliveIndex < entriesLength, entries[firstAliveIndex] is live,
    //     and every entry before firstAliveIndex is deleted.
    // Within one allocation firstAliveIndex only moves forward, so skipping deleted entries costs
    // amortized O(1) per removal and begin() is O(1).
    struct TableHeader {
        uint32_t bucketCount;
        uint32_t entriesLength;
        uint32_t liveCount;
        uint32_t firstAliveIndex;
    };
    static_assert(sizeof(TableHeader) == 4 * sizeof(uint32_t));
    static_assert(alignof(TableHeader) == alignof(uint32_t));

    static constexpr uint32_t emptyBucket = UINT32_MAX;
    static constexpr uint32_t noEntry = UINT32_MAX;
    static constexpr uint32_t initialBucketCount = 8;
    // Keeps bucketCount << 1 from wrapping, and every entry index (< entriesCapacity) distinct
    // from emptyBucket.
    static constexpr uint32_t maxBucketCount = 1u << 30;

    static constexpr uint32_t entriesCapacityFromBucketCount(uint32_t bucketCount)
    {
        // Match WTF::HashTable's load factor policy (HashTable.h):
        //   small tables (<= 1024 buckets): 3/4 max load
        //   large tables (>  1024 buckets): 1/2 max load
        // Larger tables use a lower load factor so probe sequences stay short
        // once the bucket array exceeds the L1/L2 footprint.
        constexpr uint32_t maxSmallTableCapacity = 1024;
        if (bucketCount <= maxSmallTableCapacity)
            return (bucketCount * 3) / 4;
        return bucketCount / 2;
    }

    static uint32_t bucketCountForKeyCount(uint32_t keyCount)
    {
        RELEASE_ASSERT(keyCount <= entriesCapacityFromBucketCount(maxBucketCount));
        uint32_t bucketCount = initialBucketCount;
        while (entriesCapacityFromBucketCount(bucketCount) < keyCount)
            bucketCount <<= 1;
        return bucketCount;
    }

    // Every bucketCount is a power of two >= initialBucketCount, so the bucket array is a multiple of
    // sizeof(TableHeader) bytes and the entries start sizeof(TableHeader)-aligned with no padding.
    static_assert(!((initialBucketCount * sizeof(uint32_t)) % sizeof(TableHeader)));
    static_assert(hasOneBitSet(sizeof(TableHeader)));

    static constexpr size_t entriesOffset(uint32_t bucketCount)
    {
        size_t offset = sizeof(TableHeader) + static_cast<size_t>(bucketCount) * sizeof(uint32_t);
        if constexpr (alignof(ValueType) <= sizeof(TableHeader))
            return offset;
        else
            return roundUpToMultipleOf<alignof(ValueType)>(offset);
    }

    static size_t allocationSize(uint32_t bucketCount)
    {
        // Bound the unchecked arithmetic in entriesOffset() before relying on it.
        CheckedSize size = sizeof(TableHeader);
        size += CheckedSize(bucketCount) * sizeof(uint32_t);
        size += alignof(ValueType) - 1;
        size += CheckedSize(entriesCapacityFromBucketCount(bucketCount)) * sizeof(ValueType);
        RELEASE_ASSERT(!size.hasOverflowed());
        return entriesOffset(bucketCount) + static_cast<size_t>(entriesCapacityFromBucketCount(bucketCount)) * sizeof(ValueType);
    }

    static ValueType* entriesForTable(TableHeader* table, uint32_t bucketCount)
    {
        ASSERT(table->bucketCount == bucketCount);
        return reinterpret_cast_ptr<ValueType*>(reinterpret_cast<uint8_t*>(table) + entriesOffset(bucketCount));
    }

    static const ValueType* entriesForTable(const TableHeader* table, uint32_t bucketCount)
    {
        ASSERT(table->bucketCount == bucketCount);
        return reinterpret_cast_ptr<const ValueType*>(reinterpret_cast<const uint8_t*>(table) + entriesOffset(bucketCount));
    }

    static ValueType* entriesForTable(TableHeader* table) { return entriesForTable(table, table->bucketCount); }
    static const ValueType* entriesForTable(const TableHeader* table) { return entriesForTable(table, table->bucketCount); }

    static uint32_t* bucketsForTable(TableHeader* table)
    {
        return reinterpret_cast_ptr<uint32_t*>(table + 1);
    }

    static const uint32_t* bucketsForTable(const TableHeader* table)
    {
        return reinterpret_cast_ptr<const uint32_t*>(table + 1);
    }

    NEVER_INLINE static TableHeader* allocateTable(uint32_t bucketCount)
    {
        ASSERT(hasOneBitSet(bucketCount));
        ASSERT(bucketCount >= initialBucketCount);
        RELEASE_ASSERT(bucketCount <= maxBucketCount);

        size_t size = allocationSize(bucketCount);
        void* memory;
        if constexpr (alignof(ValueType) > alignof(std::max_align_t))
            memory = Malloc::alignedMalloc(alignof(ValueType), size);
        else
            memory = Malloc::malloc(size);

        auto* table = new (NotNull, memory) TableHeader { bucketCount, 0, 0, 0 };
        clearBuckets(bucketsForTable(table), bucketCount);
        return table;
    }

    static void clearBuckets(uint32_t* buckets, uint32_t bucketCount)
    {
        static_assert(emptyBucket == UINT32_MAX);
        memsetSpan(std::span { buckets, bucketCount }, 0xff);
    }

    NEVER_INLINE static void deallocateTable(TableHeader* table)
    {
        if (!table)
            return;
        if constexpr (!std::is_trivially_destructible_v<ValueType>) {
            ValueType* entries = entriesForTable(table);
            uint32_t entriesLength = table->entriesLength;
            for (uint32_t i = table->firstAliveIndex; i < entriesLength; ++i) {
                if (!isDeletedEntry(entries[i]))
                    std::destroy_at(std::addressof(entries[i]));
            }
        }
        Malloc::free(table);
    }

    uint32_t bucketCount() const { return m_table ? m_table->bucketCount : 0; }
    uint32_t entriesCapacity() const { return m_table ? entriesCapacityFromBucketCount(m_table->bucketCount) : 0; }
    uint32_t liveCount() const { return m_table ? m_table->liveCount : 0; }

    ValueType* entryAtIndexOrNull(uint32_t index)
    {
        if (index == noEntry)
            return nullptr;
        return std::addressof(entriesForTable(m_table)[index]);
    }

    static void constructEmptyEntry(ValueType& slot)
    {
        if constexpr (Traits::emptyValueIsZero)
            zeroBytes(slot);
        else
            Traits::template constructEmptyValue<Traits>(slot);
    }

    void assertFirstAliveIndexIsValid() const
    {
#if ASSERT_ENABLED
        ASSERT(m_table);
        if (!m_table->liveCount) {
            ASSERT(m_table->firstAliveIndex == m_table->entriesLength);
            return;
        }
        ASSERT(m_table->firstAliveIndex < m_table->entriesLength);
        ASSERT(!isDeletedEntry(entriesForTable(m_table)[m_table->firstAliveIndex]));
#endif
    }

    // Moves firstAliveIndex past entries deleted since it was last updated.
    NEVER_INLINE void advanceFirstAliveIndex()
    {
        ASSERT(m_table);
        if (!m_table->liveCount) {
            m_table->firstAliveIndex = m_table->entriesLength;
            return;
        }
        const ValueType* entries = entriesForTable(m_table);
        uint32_t index = m_table->firstAliveIndex;
        while (index < m_table->entriesLength && isDeletedEntry(entries[index]))
            ++index;
        ASSERT(index < m_table->entriesLength);
        m_table->firstAliveIndex = index;
    }

    template<typename Translator, typename T>
    uint32_t lookupIndex(const T& key) const
    {
        const TableHeader* table = m_table;
        if (!table)
            return noEntry;
        uint32_t bucketCount = table->bucketCount;
        const uint32_t* buckets = bucketsForTable(table);
        const ValueType* entries = entriesForTable(table, bucketCount);
        uint32_t mask = bucketCount - 1;
        uint32_t probeCount = 0;
        uint32_t i = Translator::hash(key) & mask;
        while (true) {
            uint32_t index = buckets[i];
            if (index == emptyBucket)
                return noEntry;
            if (!isDeletedEntry(entries[index]) && Translator::equal(Extractor::extract(entries[index]), key))
                return index;
            ++probeCount;
            i = (i + probeCount) & mask;
        }
    }

    struct AddProbeResult {
        uint32_t existingIndex;
        uint32_t insertSlot;
    };

    // Returns the index of a live entry equal to key, or else the bucket to insert into: the
    // first bucket on the probe path that is empty or points at a deleted entry.
    template<typename Translator, typename T>
    static AddProbeResult probeForAdd(const ValueType* entries, const uint32_t* buckets, uint32_t bucketCount, const T& key, uint32_t hash)
    {
        uint32_t mask = bucketCount - 1;
        uint32_t probeCount = 0;
        uint32_t i = hash & mask;
        uint32_t insertSlot = emptyBucket;
        while (true) {
            uint32_t index = buckets[i];
            if (index == emptyBucket) {
                if (insertSlot == emptyBucket)
                    insertSlot = i;
                return { noEntry, insertSlot };
            }
            if (isDeletedEntry(entries[index])) {
                if (insertSlot == emptyBucket)
                    insertSlot = i;
            } else if (Translator::equal(Extractor::extract(entries[index]), key))
                return { index, emptyBucket };
            ++probeCount;
            i = (i + probeCount) & mask;
        }
    }

    // Assumes no key equals the one being inserted and no deleted slots appear
    // in the probe path — valid immediately after allocateTable() or rehash().
    static void insertIntoFreshBuckets(uint32_t* buckets, uint32_t bucketCount, const ValueType& entry, uint32_t entryIndex)
    {
        buckets[probeForEmpty(buckets, bucketCount, HashFunctions::hash(Extractor::extract(entry)))] = entryIndex;
    }

    static uint32_t probeForEmpty(const uint32_t* buckets, uint32_t bucketCount, uint32_t hash)
    {
        uint32_t mask = bucketCount - 1;
        uint32_t probeCount = 0;
        uint32_t i = hash & mask;
        while (buckets[i] != emptyBucket) {
            ++probeCount;
            i = (i + probeCount) & mask;
        }
        return i;
    }

    // Constructs a new entry at the end of the entries array and points insertSlot at it.
    // Header fields are read before constructEntry() runs and written after, since a store to
    // a uint32_t-sized entry could otherwise force them to be reloaded.
    AddResult appendEntry(uint32_t insertSlot, NOESCAPE const auto& constructEntry)
    {
        TableHeader* table = m_table;
        uint32_t bucketCount = table->bucketCount;
        uint32_t newIndex = table->entriesLength;
        uint32_t liveCount = table->liveCount;
        ASSERT(newIndex < entriesCapacityFromBucketCount(bucketCount));
        ASSERT(insertSlot < bucketCount);
        // When the table has no live entries, firstAliveIndex == entriesLength == newIndex
        // already, so appending keeps the invariant without touching it.
        ASSERT(liveCount || table->firstAliveIndex == newIndex);
        ValueType* entries = entriesForTable(table, bucketCount);
        constructEntry(entries[newIndex]);
        bucketsForTable(table)[insertSlot] = newIndex;
        table->entriesLength = newIndex + 1;
        table->liveCount = liveCount + 1;
        return { iterator(this, entries, newIndex), true };
    }

    template<typename K>
    AddResult internalAdd(K&& key, NOESCAPE const auto& valueFunctor)
    {
        if (!m_table) [[unlikely]]
            m_table = allocateTable(initialBucketCount);

        TableHeader* table = m_table;
        uint32_t bucketCount = table->bucketCount;
        uint32_t entriesLength = table->entriesLength;
        uint32_t liveCount = table->liveCount;
        uint32_t* buckets = bucketsForTable(table);
        ValueType* entries = entriesForTable(table, bucketCount);
        uint32_t hash = HashFunctions::hash(key);
        auto [existingIndex, insertSlot] = probeForAdd<HashFunctions>(entries, buckets, bucketCount, key, hash);
        if (existingIndex != noEntry)
            return { iterator(this, entries, existingIndex), false };

        if (entriesLength == entriesCapacityFromBucketCount(bucketCount)) [[unlikely]]
            return addAfterRehash(hash, valueFunctor);

        ASSERT(liveCount || table->firstAliveIndex == entriesLength);
        new (NotNull, std::addressof(entries[entriesLength])) ValueType(valueFunctor());
        buckets[insertSlot] = entriesLength;
        table->entriesLength = entriesLength + 1;
        table->liveCount = liveCount + 1;
        return { iterator(this, entries, entriesLength), true };
    }

    NEVER_INLINE AddResult addAfterRehash(uint32_t hash, NOESCAPE const auto& valueFunctor)
    {
        // The functor may copy from an entry of this table (e.g. map.set(newKey, it->value)),
        // so materialize the new entry before rehashForAdd() moves the old entries and frees
        // their storage.
        ValueType newEntry(valueFunctor());
        rehashForAdd();
        return appendEntry(probeForEmpty(bucketsForTable(m_table), m_table->bucketCount, hash), [&](ValueType& slot) ALWAYS_INLINE_LAMBDA {
            new (NotNull, std::addressof(slot)) ValueType(WTF::move(newEntry));
        });
    }

    template<typename HashTranslator, typename K>
    NEVER_INLINE AddResult translatorAddAfterRehash(uint32_t hash, K&& key, NOESCAPE const auto& valueFunctor)
    {
        // The key or the functor may refer to an entry of this table, so build the new
        // entry before rehashForAdd() moves the old entries and frees their storage.
        union TemporaryEntry {
            TemporaryEntry() { }
            ~TemporaryEntry() { }
            ValueType value;
        } newEntry;
        constructEmptyEntry(newEntry.value);
        HashTranslator::translate(newEntry.value, std::forward<K>(key), valueFunctor);
        rehashForAdd();
        auto result = appendEntry(probeForEmpty(bucketsForTable(m_table), m_table->bucketCount, hash), [&](ValueType& slot) ALWAYS_INLINE_LAMBDA {
            new (NotNull, std::addressof(slot)) ValueType(WTF::move(newEntry.value));
        });
        std::destroy_at(std::addressof(newEntry.value));
        return result;
    }

    void removeEntryAtIndex(uint32_t index)
    {
        ASSERT(m_table);
        TableHeader* table = m_table;
        uint32_t entriesLength = table->entriesLength;
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(index < entriesLength);
        ValueType* entries = entriesForTable(table);
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!isDeletedEntry(entries[index]));

        uint32_t liveCount = table->liveCount - 1;
        bool wasFirstAlive = index == table->firstAliveIndex;

        // The bucket slot keeps pointing at this entry; probes skip it via
        // isDeletedEntry, so no second probe is needed here.
        hashTraitsDeleteBucket<Traits>(entries[index]);

        table->liveCount = liveCount;
        if (!liveCount || wasFirstAlive)
            advanceFirstAliveIndex();

        shrinkIfNeeded();
    }

    NEVER_INLINE void rehashForAdd()
    {
        // Entries array is full. Grow if mostly live, otherwise compact in place.
        uint32_t bucketCount = m_table->bucketCount;
        if (m_table->liveCount >= entriesCapacityFromBucketCount(bucketCount) * 3 / 4) {
            RELEASE_ASSERT(bucketCount < maxBucketCount);
            rehash(bucketCount << 1);
        } else
            compactInPlace();
    }

    // The check stays inline since every removal runs it; the rehash it rarely triggers does not.
    void shrinkIfNeeded()
    {
        uint32_t bucketCount = m_table->bucketCount;
        if (bucketCount <= initialBucketCount)
            return;
        if (m_table->liveCount >= m_table->entriesLength / 4) [[likely]]
            return;
        rehash(std::max<uint32_t>(bucketCount >> 1, initialBucketCount));
    }

    NEVER_INLINE void compactInPlace()
    {
        TableHeader* table = m_table;
        uint32_t bucketCount = table->bucketCount;
        uint32_t* buckets = bucketsForTable(table);
        ValueType* entries = entriesForTable(table, bucketCount);
        uint32_t entriesLength = table->entriesLength;
        uint32_t writeIndex = 0;
        for (uint32_t readIndex = table->firstAliveIndex; readIndex < entriesLength; ++readIndex) {
            if (isDeletedEntry(entries[readIndex]))
                continue;
            if (readIndex != writeIndex) {
                new (NotNull, std::addressof(entries[writeIndex])) ValueType(WTF::move(entries[readIndex]));
                std::destroy_at(std::addressof(entries[readIndex]));
            }
            ++writeIndex;
        }
        table->entriesLength = writeIndex;
        table->liveCount = writeIndex;
        table->firstAliveIndex = 0;

        clearBuckets(buckets, bucketCount);
        for (uint32_t i = 0; i < writeIndex; ++i)
            insertIntoFreshBuckets(buckets, bucketCount, entries[i], i);
    }

    NEVER_INLINE void rehash(uint32_t newBucketCount)
    {
        TableHeader* newTable = allocateTable(newBucketCount);
        TableHeader* oldTable = std::exchange(m_table, newTable);
        ValueType* oldEntries = entriesForTable(oldTable);
        uint32_t oldEntriesLength = oldTable->entriesLength;
        uint32_t* newBuckets = bucketsForTable(newTable);
        ValueType* newEntries = entriesForTable(newTable, newBucketCount);

        uint32_t newLength = 0;
        for (uint32_t i = oldTable->firstAliveIndex; i < oldEntriesLength; ++i) {
            if (isDeletedEntry(oldEntries[i]))
                continue;
            new (NotNull, std::addressof(newEntries[newLength])) ValueType(WTF::move(oldEntries[i]));
            std::destroy_at(std::addressof(oldEntries[i]));
            insertIntoFreshBuckets(newBuckets, newBucketCount, newEntries[newLength], newLength);
            ++newLength;
        }
        // Entries are packed at [0, entriesLength), so firstAliveIndex stays 0.
        newTable->entriesLength = newLength;
        newTable->liveCount = newLength;
        ASSERT(!newTable->firstAliveIndex);

        Malloc::free(oldTable);
    }

    TableHeader* m_table { nullptr };
};

template<typename TableType, typename ValueType>
class WTF_VIEW_TYPE OrderedHashTableIterator {
public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = ValueType;
    using difference_type = ptrdiff_t;
    using pointer = ValueType*;
    using reference = ValueType&;

    OrderedHashTableIterator() = default;

    ValueType* get() const
    {
        ASSERT(m_table);
        ASSERT(m_entries == m_table->entries());
        ASSERT_WITH_SECURITY_IMPLICATION(m_index < m_table->entriesLength());
        return &m_entries[m_index];
    }

    ValueType& operator*() const { return *get(); }
    ValueType* operator->() const { return get(); }

    OrderedHashTableIterator& operator++()
    {
        ASSERT(m_table);
        ASSERT(m_index < m_table->entriesLength());
        ++m_index;
        skipDeleted();
        return *this;
    }

    OrderedHashTableIterator operator++(int)
    {
        auto result = *this;
        ++*this;
        return result;
    }

    OrderedHashTableIterator& operator--()
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        --m_index;
        ASSERT(m_entries == m_table->entries());
        while (m_index > 0 && m_table->isDeletedEntry(m_entries[m_index]))
            --m_index;
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!m_table->isDeletedEntry(m_entries[m_index]));
        return *this;
    }

    OrderedHashTableIterator operator--(int)
    {
        auto result = *this;
        --*this;
        return result;
    }

    friend bool operator==(const OrderedHashTableIterator& a, const OrderedHashTableIterator& b)
    {
        return a.m_table == b.m_table && a.m_index == b.m_index;
    }

private:
    friend TableType;
    template<typename, typename> friend class OrderedHashTableConstIterator;
    // Give OrderedHashMap/OrderedHashSet access to m_index for remove(iterator)
    template<typename, typename, typename, typename, typename, typename, typename> friend class OrderedHashTable;

    // The table only creates iterators at entriesLength or at a live entry, so there is
    // nothing to skip here.
    OrderedHashTableIterator(TableType* table, ValueType* entries, uint32_t index)
        : m_table(table)
        , m_entries(entries)
        , m_index(index)
    {
        ASSERT(m_entries == m_table->entries());
        ASSERT(m_index == m_table->entriesLength() || (m_index < m_table->entriesLength() && !m_table->isDeletedEntry(m_entries[m_index])));
    }

    void skipDeleted()
    {
        ASSERT(m_entries == m_table->entries());
        while (m_index < m_table->entriesLength() && m_table->isDeletedEntry(m_entries[m_index]))
            ++m_index;
    }

    TableType* m_table { nullptr };
    // Cached so that stepping does not recompute the entries address, which depends on the
    // bucket count. Adding to or removing from the table may rehash and invalidate it.
    ValueType* m_entries { nullptr };
    uint32_t m_index { 0 };
};

template<typename TableType, typename ValueType>
class WTF_VIEW_TYPE OrderedHashTableConstIterator {
public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = ValueType;
    using difference_type = ptrdiff_t;
    using pointer = const ValueType*;
    using reference = const ValueType&;

    OrderedHashTableConstIterator() = default;

    OrderedHashTableConstIterator(const OrderedHashTableIterator<std::remove_const_t<TableType>, ValueType>& other)
        : m_table(other.m_table)
        , m_entries(other.m_entries)
        , m_index(other.m_index)
    {
    }

    const ValueType* get() const
    {
        ASSERT(m_table);
        ASSERT(m_entries == m_table->entries());
        ASSERT_WITH_SECURITY_IMPLICATION(m_index < m_table->entriesLength());
        return &m_entries[m_index];
    }

    const ValueType& operator*() const { return *get(); }
    const ValueType* operator->() const { return get(); }

    OrderedHashTableConstIterator& operator++()
    {
        ASSERT(m_table);
        ASSERT(m_index < m_table->entriesLength());
        ++m_index;
        skipDeleted();
        return *this;
    }

    OrderedHashTableConstIterator operator++(int)
    {
        auto result = *this;
        ++*this;
        return result;
    }

    OrderedHashTableConstIterator& operator--()
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        --m_index;
        ASSERT(m_entries == m_table->entries());
        while (m_index > 0 && m_table->isDeletedEntry(m_entries[m_index]))
            --m_index;
        RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!m_table->isDeletedEntry(m_entries[m_index]));
        return *this;
    }

    OrderedHashTableConstIterator operator--(int)
    {
        auto result = *this;
        --*this;
        return result;
    }

    friend bool operator==(const OrderedHashTableConstIterator& a, const OrderedHashTableConstIterator& b)
    {
        return a.m_table == b.m_table && a.m_index == b.m_index;
    }

private:
    friend TableType;
    template<typename, typename, typename, typename, typename, typename, typename> friend class OrderedHashTable;

    // The table only creates iterators at entriesLength or at a live entry, so there is
    // nothing to skip here.
    OrderedHashTableConstIterator(const TableType* table, const ValueType* entries, uint32_t index)
        : m_table(table)
        , m_entries(entries)
        , m_index(index)
    {
        ASSERT(m_entries == m_table->entries());
        ASSERT(m_index == m_table->entriesLength() || (m_index < m_table->entriesLength() && !m_table->isDeletedEntry(m_entries[m_index])));
    }

    void skipDeleted()
    {
        ASSERT(m_entries == m_table->entries());
        while (m_index < m_table->entriesLength() && m_table->isDeletedEntry(m_entries[m_index]))
            ++m_index;
    }

    const TableType* m_table { nullptr };
    // Cached so that stepping does not recompute the entries address, which depends on the
    // bucket count. Adding to or removing from the table may rehash and invalidate it.
    const ValueType* m_entries { nullptr };
    uint32_t m_index { 0 };
};

template<typename TableType, typename ValueType>
class WTF_VIEW_TYPE OrderedHashTableReverseIterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = ValueType;
    using difference_type = ptrdiff_t;
    using pointer = ValueType*;
    using reference = ValueType&;

    OrderedHashTableReverseIterator() = default;

    ValueType* get() const
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index <= m_table->entriesLength());
        return &m_table->entries()[m_index - 1];
    }

    ValueType& operator*() const { return *get(); }
    ValueType* operator->() const { return get(); }

    OrderedHashTableReverseIterator& operator++()
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        --m_index;
        skipDeleted();
        return *this;
    }

    OrderedHashTableReverseIterator operator++(int)
    {
        auto result = *this;
        ++*this;
        return result;
    }

    friend bool operator==(const OrderedHashTableReverseIterator& a, const OrderedHashTableReverseIterator& b)
    {
        return a.m_table == b.m_table && a.m_index == b.m_index;
    }

private:
    friend TableType;
    template<typename, typename> friend class OrderedHashTableConstReverseIterator;

    OrderedHashTableReverseIterator(TableType* table, uint32_t index)
        : m_table(table)
        , m_index(index)
    {
        skipDeleted();
    }

    void skipDeleted()
    {
        while (m_index > 0 && m_table->isDeletedEntry(m_table->entries()[m_index - 1]))
            --m_index;
    }

    TableType* m_table { nullptr };
    uint32_t m_index { 0 };
};

template<typename TableType, typename ValueType>
class WTF_VIEW_TYPE OrderedHashTableConstReverseIterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = ValueType;
    using difference_type = ptrdiff_t;
    using pointer = const ValueType*;
    using reference = const ValueType&;

    OrderedHashTableConstReverseIterator() = default;

    OrderedHashTableConstReverseIterator(const OrderedHashTableReverseIterator<std::remove_const_t<TableType>, ValueType>& other)
        : m_table(other.m_table)
        , m_index(other.m_index)
    {
    }

    const ValueType* get() const
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index <= m_table->entriesLength());
        return &m_table->entries()[m_index - 1];
    }

    const ValueType& operator*() const { return *get(); }
    const ValueType* operator->() const { return get(); }

    OrderedHashTableConstReverseIterator& operator++()
    {
        ASSERT(m_table);
        ASSERT_WITH_SECURITY_IMPLICATION(m_index > 0);
        --m_index;
        skipDeleted();
        return *this;
    }

    OrderedHashTableConstReverseIterator operator++(int)
    {
        auto result = *this;
        ++*this;
        return result;
    }

    friend bool operator==(const OrderedHashTableConstReverseIterator& a, const OrderedHashTableConstReverseIterator& b)
    {
        return a.m_table == b.m_table && a.m_index == b.m_index;
    }

private:
    friend TableType;

    OrderedHashTableConstReverseIterator(const TableType* table, uint32_t index)
        : m_table(table)
        , m_index(index)
    {
        skipDeleted();
    }

    void skipDeleted()
    {
        while (m_index > 0 && m_table->isDeletedEntry(m_table->entries()[m_index - 1]))
            --m_index;
    }

    const TableType* m_table { nullptr };
    uint32_t m_index { 0 };
};

} // namespace WTF

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
