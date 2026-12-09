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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <optional>
#include <wtf/HashFunctions.h>
#include <wtf/HashTraits.h>
#include <wtf/IterationStatus.h>
#include <wtf/MathExtras.h>
#include <wtf/Noncopyable.h>
#include <wtf/Vector.h>

namespace WTF {

// A hash map whose entries are grouped into layers, where dropping every entry added since the
// most recent startLayer() costs only as much as the number of those entries. A client that pairs
// startLayer()/dropLastLayer() with descent and ascent of the dominator tree therefore holds
// exactly the entries defined in dominating blocks, so a lookup needs no dominance test.
//
// add() and findOrAdd() never replace a present entry.
// overlay() shadows any existing entry until the current layer is dropped.
template<typename KeyArg, typename MappedArg, typename HashArg = DefaultHash<KeyArg>, typename KeyTraitsArg = HashTraits<KeyArg>, typename MappedTraitsArg = HashTraits<MappedArg>, size_t InlineTableCapacity = 0, size_t InlineEntriesCapacity = 0, size_t InlineLayerCapacity = 16>
class LayeredHashMap {
    WTF_MAKE_NONCOPYABLE(LayeredHashMap);
public:
    using KeyType = KeyArg;
    using MappedType = MappedArg;
    using HashFunctions = HashArg;
    using KeyTraits = KeyTraitsArg;
    using MappedTraits = MappedTraitsArg;

    static constexpr unsigned initialTableSize = KeyTraits::minimumTableSize;
    static constexpr unsigned minLoad = 8;
    static constexpr unsigned minShrinkTableSize = 256;

    LayeredHashMap()
    {
        static_assert(initialTableSize > 0);
        static_assert(hasOneBitSet(initialTableSize), "findTableIndex() masks instead of dividing.");
        m_table.fill(emptyIndex, initialTableSize);
        m_mask = initialTableSize - 1;
    }

    ALWAYS_INLINE void startLayer()
    {
        m_layerStart = m_entries.size();
        m_layerStarts.append(m_layerStart);
    }

    ALWAYS_INLINE void dropLastLayer()
    {
        ASSERT(!m_layerStarts.isEmpty());
        unsigned start = m_layerStarts.takeLast();
        for (unsigned index = m_entries.size(); index-- > start; ) {
            const Entry& entry = m_entries[index];
            ASSERT(m_table[entry.tableIndex] == index);
            m_table[entry.tableIndex] = entry.previous;
            if (entry.previous == emptyIndex)
                --m_keyCount;
        }
        m_entries.shrink(start);
        m_layerStart = m_layerStarts.isEmpty() ? 0 : m_layerStarts.last();
        shrinkIfNeeded();
    }

    // Merge the top layer into its enclosing layer without breaking open-addressing probe chains.
    // Entries already present in the parent layer are combined via mergeValue and dropped; other
    // entries remain in place (compacted in insertion order) as part of the parent layer.
    template<typename MergeFunc>
    ALWAYS_INLINE void mergeLastLayer(NOESCAPE const MergeFunc& mergeValue)
    {
        ASSERT(m_layerStarts.size() >= 2);
        unsigned childStart = m_layerStarts.takeLast();
        unsigned parentStart = m_layerStarts.last();
        m_layerStart = parentStart;
        unsigned end = m_entries.size();
        if (childStart == end)
            return;

        unsigned writeIndex = childStart;
        for (unsigned index = childStart; index < end; ++index) {
            const Entry& entry = m_entries[index];
            ASSERT(m_table[entry.tableIndex] == index);
            if (entry.previous != emptyIndex && entry.previous >= parentStart) {
                mergeValue(m_entries[entry.previous].value, entry.value);
                m_table[entry.tableIndex] = entry.previous;
                continue;
            }
            if (writeIndex != index) {
                m_table[entry.tableIndex] = writeIndex;
                m_entries[writeIndex] = m_entries[index];
            }
            ++writeIndex;
        }
        m_entries.shrink(writeIndex);
    }

    template<typename FilterFunc, typename MergeParentFunc>
    void popLastLayerFiltering(const MappedType& promotedValue, NOESCAPE const FilterFunc& shouldPromote, NOESCAPE const MergeParentFunc& mergeIntoParent)
    {
        ASSERT(m_layerStarts.size() >= 2);
        unsigned childStart = m_layerStarts.takeLast();
        unsigned parentStart = m_layerStarts.last();
        m_layerStart = parentStart;
        unsigned end = m_entries.size();
        if (childStart == end)
            return;

        Vector<std::pair<KeyType, unsigned>, 16> toPromote;
        for (unsigned index = end; index-- > childStart; ) {
            const Entry& entry = m_entries[index];
            ASSERT(m_table[entry.tableIndex] == index);
            m_table[entry.tableIndex] = entry.previous;
            if (entry.previous == emptyIndex)
                --m_keyCount;
            if (!shouldPromote(entry.key, entry.value))
                continue;
            if (entry.previous != emptyIndex && entry.previous >= parentStart)
                mergeIntoParent(m_entries[entry.previous].value, entry.value);
            else
                toPromote.append({ entry.key, entry.hash });
        }
        m_entries.shrink(childStart);
        for (unsigned i = toPromote.size(); i-- > 0; ) {
            auto [key, hash] = toPromote[i];
            unsigned tableIndex = findTableIndex(key, hash);
            unsigned previous = m_table[tableIndex];
            ASSERT(previous == emptyIndex || previous < parentStart);
            m_table[tableIndex] = m_entries.size();
            m_entries.append(Entry { key, hash, tableIndex, previous, promotedValue });
            if (previous == emptyIndex) {
                ++m_keyCount;
                rehashIfNeeded();
            }
        }
        shrinkIfNeeded();
    }

    unsigned layerCount() const { return m_layerStarts.size(); }
    unsigned keyCount() const { return m_keyCount; }
    unsigned tableSize() const { return m_table.size(); }

    void clearEntries()
    {
        if (!m_keyCount && m_entries.isEmpty())
            return;
        m_entries.shrink(0);
        m_keyCount = 0;
        m_layerStart = 0;
        for (unsigned& start : m_layerStarts)
            start = 0;
        resetTableToInitialSize();
        shrinkEntriesBufferIfNeeded();
    }

    void clear()
    {
        if (m_keyCount || m_table.size() > initialTableSize)
            resetTableToInitialSize();
        m_entries.shrink(0);
        m_layerStarts.shrink(0);
        m_layerStart = 0;
        m_keyCount = 0;
        shrinkEntriesBufferIfNeeded();
    }

    ALWAYS_INLINE std::optional<MappedType> find(const KeyType& key) const
    {
        ASSERT(!isEmptyKey(key));
        unsigned index = m_table[findTableIndex(key, HashFunctions::hash(key))];
        if (index == emptyIndex)
            return std::nullopt;
        return m_entries[index].value;
    }

    ALWAYS_INLINE std::optional<MappedType> findInCurrentLayer(const KeyType& key) const
    {
        ASSERT(!m_layerStarts.isEmpty());
        ASSERT(!isEmptyKey(key));
        unsigned index = m_table[findTableIndex(key, HashFunctions::hash(key))];
        if (index == emptyIndex || index < m_layerStart)
            return std::nullopt;
        return m_entries[index].value;
    }

    ALWAYS_INLINE std::optional<MappedType> findInLayer(const KeyType& key, unsigned layerNumber) const
    {
        ASSERT(layerNumber >= 1 && layerNumber <= m_layerStarts.size());
        ASSERT(!isEmptyKey(key));
        unsigned layerStart = m_layerStarts[layerNumber - 1];
        unsigned layerEnd = layerNumber < m_layerStarts.size() ? m_layerStarts[layerNumber] : m_entries.size();
        if (layerStart == layerEnd)
            return std::nullopt;
        unsigned index = m_table[findTableIndex(key, HashFunctions::hash(key))];
        while (index != emptyIndex && index >= layerEnd)
            index = m_entries[index].previous;
        if (index == emptyIndex || index < layerStart)
            return std::nullopt;
        return m_entries[index].value;
    }

    std::optional<MappedType> findOrAdd(const KeyType& key, const MappedType& value)
    {
        ASSERT(!m_layerStarts.isEmpty());
        ASSERT(!isEmptyKey(key));
        unsigned hash = HashFunctions::hash(key);
        unsigned tableIndex = findTableIndex(key, hash);
        unsigned slot = m_table[tableIndex];
        if (slot != emptyIndex)
            return m_entries[slot].value;
        m_table[tableIndex] = m_entries.size();
        m_entries.append(Entry { key, hash, tableIndex, emptyIndex, value });
        ++m_keyCount;
        rehashIfNeeded();
        return std::nullopt;
    }

    bool add(const KeyType& key, const MappedType& value)
    {
        return !findOrAdd(key, value);
    }

    void overlay(const KeyType& key, const MappedType& value)
    {
        ASSERT(!m_layerStarts.isEmpty());
        ASSERT(!isEmptyKey(key));
        unsigned hash = HashFunctions::hash(key);
        unsigned tableIndex = findTableIndex(key, hash);
        unsigned previous = m_table[tableIndex];
        if (previous != emptyIndex && previous >= m_layerStart) {
            m_entries[previous].value = value;
            return;
        }
        m_table[tableIndex] = m_entries.size();
        m_entries.append(Entry { key, hash, tableIndex, previous, value });
        if (previous != emptyIndex)
            return;
        ++m_keyCount;
        rehashIfNeeded();
    }

    template<typename UpdateFunc>
    ALWAYS_INLINE MappedType addOrUpdateInCurrentLayer(const KeyType& key, const MappedType& initialValue, NOESCAPE const UpdateFunc& update)
    {
        ASSERT(!m_layerStarts.isEmpty());
        ASSERT(!isEmptyKey(key));
        unsigned hash = HashFunctions::hash(key);
        unsigned tableIndex = findTableIndex(key, hash);
        unsigned previous = m_table[tableIndex];
        if (previous != emptyIndex && previous >= m_layerStart) {
            MappedType existingValue = m_entries[previous].value;
            update(m_entries[previous].value);
            return existingValue;
        }
        m_table[tableIndex] = m_entries.size();
        m_entries.append(Entry { key, hash, tableIndex, previous, initialValue });
        if (previous == emptyIndex) {
            ++m_keyCount;
            rehashIfNeeded();
        }
        return MappedTraits::emptyValue();
    }

    template<typename Func>
    ALWAYS_INLINE void forEachInCurrentLayer(NOESCAPE const Func& func) const
    {
        ASSERT(!m_layerStarts.isEmpty());
        for (unsigned index = m_layerStart; index < m_entries.size(); ++index) {
            const Entry& entry = m_entries[index];
            if constexpr (std::is_same_v<decltype(func(entry.key, entry.value)), IterationStatus>) {
                if (func(entry.key, entry.value) == IterationStatus::Done)
                    return;
            } else
                func(entry.key, entry.value);
        }
    }

private:
    static constexpr unsigned emptyIndex = UINT_MAX;

    static bool isEmptyKey(const KeyType& key) { return isHashTraitsEmptyValue<KeyTraits>(key); }

    // Each entry's previous is the index of the entry for the same key that it shadows, or
    // emptyIndex when there is none. tableIndex caches its slot in m_table for O(1) unwinding.
    struct Entry {
        KeyType key { KeyTraits::emptyValue() };
        unsigned hash { 0 };
        unsigned tableIndex { 0 };
        unsigned previous { emptyIndex };
        MappedType value { MappedTraits::emptyValue() };
    };

    ALWAYS_INLINE unsigned findTableIndex(const KeyType& key, unsigned hash) const
    {
        unsigned tableIndex = hash & m_mask;
        for (unsigned probeCount = 1;; ++probeCount) {
            unsigned slot = m_table[tableIndex];
            if (slot == emptyIndex)
                return tableIndex;
            const Entry& entry = m_entries[slot];
            if constexpr (std::is_pointer_v<KeyType> || std::is_integral_v<KeyType>) {
                if (HashFunctions::equal(entry.key, key))
                    return tableIndex;
            } else {
                if (entry.hash == hash && HashFunctions::equal(entry.key, key))
                    return tableIndex;
            }
            tableIndex = (tableIndex + probeCount) & m_mask;
        }
    }

    void resetTableToInitialSize()
    {
        if (m_table.size() > initialTableSize) {
            m_table.shrinkCapacity(0);
            m_table.fill(emptyIndex, initialTableSize);
            m_mask = initialTableSize - 1;
        } else
            m_table.fill(emptyIndex);
    }

    void shrinkEntriesBufferIfNeeded()
    {
        constexpr size_t minEntriesCapacity = std::max<size_t>({ InlineEntriesCapacity, static_cast<size_t>(initialTableSize), static_cast<size_t>(minShrinkTableSize) });
        if (m_entries.capacity() > minEntriesCapacity && m_entries.size() * minLoad < m_entries.capacity())
            m_entries.shrinkCapacity(std::max<size_t>(minEntriesCapacity, m_entries.size() * 2));
    }

    ALWAYS_INLINE bool shouldShrink() const
    {
        constexpr unsigned shrinkFloor = std::max<unsigned>(initialTableSize, minShrinkTableSize);
        if (m_table.size() > shrinkFloor && m_keyCount * minLoad < m_table.size())
            return true;
        return m_layerStarts.isEmpty() && m_table.size() > initialTableSize;
    }

    NEVER_INLINE void rehash(unsigned capacity)
    {
        ASSERT(hasOneBitSet(capacity));
        if (capacity < m_table.size())
            m_table.shrinkCapacity(0);
        m_table.fill(emptyIndex, capacity);
        m_mask = capacity - 1;

        // dropLastLayer() can only empty a slot (rather than use a tombstone) if every key that probes
        // past it was added later in the old table, so slots have to be refilled in the order their
        // keys were first added.
        for (unsigned index = 0; index < m_entries.size(); ++index) {
            Entry& entry = m_entries[index];
            unsigned tableIndex = entry.previous == emptyIndex
                ? findTableIndex(entry.key, entry.hash)
                : m_entries[entry.previous].tableIndex;
            entry.tableIndex = tableIndex;
            m_table[tableIndex] = index;
        }
    }

    ALWAYS_INLINE void rehashIfNeeded()
    {
        if (m_keyCount * 2 < m_table.size()) [[likely]]
            return;
        rehash(m_table.size() * 2);
    }

    NEVER_INLINE void shrinkSlow()
    {
        if (!m_keyCount) {
            resetTableToInitialSize();
            shrinkEntriesBufferIfNeeded();
            return;
        }
        unsigned targetCapacity = std::max<unsigned>(initialTableSize, roundUpToPowerOfTwo(m_keyCount * 4 + 1));
        if (targetCapacity < m_table.size())
            rehash(targetCapacity);
        shrinkEntriesBufferIfNeeded();
    }

    ALWAYS_INLINE void shrinkIfNeeded()
    {
        if (!shouldShrink()) [[likely]]
            return;
        shrinkSlow();
    }

    unsigned m_mask { 0 };
    unsigned m_keyCount { 0 };
    unsigned m_layerStart { 0 };
    Vector<unsigned, InlineLayerCapacity> m_layerStarts;
    Vector<unsigned, InlineTableCapacity> m_table;
    Vector<Entry, InlineEntriesCapacity> m_entries;
};

} // namespace WTF

using WTF::LayeredHashMap;
