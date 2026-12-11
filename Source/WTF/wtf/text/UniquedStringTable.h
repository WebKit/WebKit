/*
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Patrick Gansterer <paroga@paroga.com>
 * Copyright (C) 2012 Google Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <wtf/CompactPtr.h>
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/Packed.h>
#include <wtf/text/StringHash.h>
#include <wtf/text/StringImpl.h>

namespace WTF {

class AtomStringImpl;

template<typename ImplType>
class UniquedStringTable {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(UniquedStringTable);
    WTF_MAKE_NONCOPYABLE(UniquedStringTable);
public:
    UniquedStringTable() { }

    // If CompactPtr is 32bit, it is more efficient than PackedPtr (6 bytes).
    // We select underlying implementation based on CompactPtr's efficacy.
    using StringEntry = std::conditional_t<CompactPtrTraits<StringImpl>::is32Bit, CompactPtr<StringImpl>, PackedPtr<StringImpl>>;
    using StringTableImpl = HashSet<StringEntry>;

    template<typename T, typename HashTranslator>
    Ref<ImplType> add(const T& value)
    {
        Locker locker { m_lock };
        while (true) {
            auto addResult = m_table.template add<HashTranslator>(value);
            if (addResult.isNewEntry)
                return adoptRef(uncheckedDowncast<ImplType>(*addResult.iterator->get()));
            if (RefPtr entry = tryRefEntry(*addResult.iterator->get())) [[likely]]
                return entry.releaseNonNull();
            evictDyingEntry(addResult.iterator);
        }
    }

    template<typename OnNewEntry>
    Ref<ImplType> addExisting(StringImpl& string, NOESCAPE const OnNewEntry& onNewEntry)
    {
        return addExistingImpl(string, onNewEntry, [&] {
            return Ref { uncheckedDowncast<ImplType>(string) };
        });
    }

    template<typename OnNewEntry>
    Ref<ImplType> addExisting(Ref<StringImpl>&& string, NOESCAPE const OnNewEntry& onNewEntry)
    {
        return addExistingImpl(string.get(), onNewEntry, [&] {
            return uncheckedDowncast<ImplType>(WTF::move(string));
        });
    }

    template<typename T, typename HashTranslator>
    RefPtr<ImplType> lookUp(const T& value)
    {
        Locker locker { m_lock };
        auto iterator = m_table.template find<HashTranslator>(value);
        if (iterator != m_table.end())
            return tryRefEntry(*iterator->get());
        return nullptr;
    }

    RefPtr<ImplType> lookUp(StringImpl& string)
    {
        Locker locker { m_lock };
        auto iterator = m_table.template find<StringLookupHashTranslator>(&string);
        if constexpr (std::is_same_v<ImplType, AtomStringImpl>)
            ASSERT(!string.isAtom() || (iterator != m_table.end() && iterator->get() == &string));
        if (iterator != m_table.end())
            return tryRefEntry(*iterator->get());
        return nullptr;
    }

    void remove(ImplType* string)
    {
        ASSERT(string->hasHash());
        // Match by pointer identity: evictDyingEntry() may have already removed this entry and allowed a new one with the same characters to take its place.
        struct RemovalHashTranslator {
            static unsigned hash(const StringImpl* key) { return key->existingHash(); }
            NODELETE static bool equal(const StringEntry& a, const StringImpl* b) { return a == b; }
        };

        Locker locker { m_lock };
        auto iterator = m_table.template find<RemovalHashTranslator>(string);
        m_table.remove(iterator);
    }

#if ASSERT_ENABLED
    bool contains(StringImpl* string)
    {
        Locker locker { m_lock };
        return m_table.template find<StringLookupHashTranslator>(string) != m_table.end();
    }
#endif

private:
    // Use a translator instead of m_table.find(&string) so transient lookup keys are not encoded into
    // CompactPtr<StringImpl>. Non-compact pointers (e.g. StaticStringImpl) would otherwise permanently
    // consume slots in the bounded OutsizedCompactPtr table.
    struct StringLookupHashTranslator {
        static unsigned hash(const StringImpl* key) { return key->hash(); }
        NODELETE static bool equal(const StringEntry& a, const StringImpl* b) { return WTF::equal(a.get(), b); }
    };

    template<typename OnNewEntry, typename TakeNewEntry>
    Ref<ImplType> addExistingImpl(StringImpl& string, NOESCAPE const OnNewEntry& onNewEntry, NOESCAPE const TakeNewEntry& takeNewEntry)
    {
        Locker locker { m_lock };
        while (true) {
            auto addResult = m_table.add(&string);
            if constexpr (std::is_same_v<ImplType, AtomStringImpl>)
                ASSERT(!string.isAtom() || addResult.iterator->get() == &string);
            if (addResult.isNewEntry) {
                ASSERT(addResult.iterator->get() == &string);
                onNewEntry(string);
                return takeNewEntry();
            }
            if (RefPtr entry = tryRefEntry(*addResult.iterator->get())) [[likely]]
                return entry.releaseNonNull();
            evictDyingEntry(addResult.iterator);
        }
    }

    // Another thread can drop an entry's last reference before taking m_lock in remove().
    static ALWAYS_INLINE RefPtr<ImplType> tryRefEntry(StringImpl& entry)
    {
        if (!entry.tryRef()) [[unlikely]]
            return nullptr;
        return adoptRef(uncheckedDowncast<ImplType>(entry));
    }

    NEVER_INLINE void evictDyingEntry(decltype(StringTableImpl::AddResult::iterator) iterator) WTF_REQUIRES_LOCK(m_lock)
    {
        ASSERT(!iterator->get()->hasAtLeastOneRef());
        m_table.remove(typename StringTableImpl::iterator(iterator));
    }

    Lock m_lock;
    StringTableImpl m_table WTF_GUARDED_BY_LOCK(m_lock);
};

} // namespace WTF
