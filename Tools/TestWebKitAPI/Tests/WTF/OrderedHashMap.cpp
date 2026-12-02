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

#include "config.h"
#include <wtf/OrderedHashMap.h>

#include "Helpers/Test.h"
#include "MoveOnly.h"
#include "RefLogger.h"
#include <ranges>
#include <string>
#include <wtf/JSONValues.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringHash.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

TEST(WTF_OrderedHashMap, EmptyMap)
{
    OrderedHashMap<int, int> map;
    EXPECT_TRUE(map.isEmpty());
    EXPECT_EQ(0u, map.size());
    EXPECT_TRUE(map.begin() == map.end());
}

TEST(WTF_OrderedHashMap, BasicAddAndFind)
{
    OrderedHashMap<int, int> map;
    auto result = map.add(1, 100);
    EXPECT_TRUE(result.isNewEntry);
    EXPECT_EQ(1, result.iterator->key);
    EXPECT_EQ(100, result.iterator->value);
    EXPECT_EQ(1u, map.size());

    auto result2 = map.add(1, 200);
    EXPECT_FALSE(result2.isNewEntry);
    EXPECT_EQ(100, result2.iterator->value); // Original value preserved
    EXPECT_EQ(1u, map.size());
}

TEST(WTF_OrderedHashMap, Set)
{
    OrderedHashMap<int, int> map;
    map.set(1, 100);
    EXPECT_EQ(100, map.get(1));

    map.set(1, 200);
    EXPECT_EQ(200, map.get(1)); // Value updated
    EXPECT_EQ(1u, map.size()); // Size unchanged
}

TEST(WTF_OrderedHashMap, Ensure)
{
    OrderedHashMap<int, int> map;
    auto result1 = map.ensure(1, [] {
        return 100;
    });
    EXPECT_TRUE(result1.isNewEntry);
    EXPECT_EQ(100, result1.iterator->value);

    auto result2 = map.ensure(1, [] {
        return 200;
    });
    EXPECT_FALSE(result2.isNewEntry);
    EXPECT_EQ(100, result2.iterator->value); // Functor not called
}

TEST(WTF_OrderedHashMap, Contains)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);

    EXPECT_TRUE(map.contains(1));
    EXPECT_TRUE(map.contains(2));
    EXPECT_FALSE(map.contains(3));
}

TEST(WTF_OrderedHashMap, Get)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    EXPECT_EQ(100, map.get(1));
    EXPECT_EQ(0, map.get(999)); // Default for missing key
}

TEST(WTF_OrderedHashMap, GetOptional)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    auto result = map.getOptional(1);
    EXPECT_TRUE(result.has_value());
    EXPECT_EQ(100, *result);

    auto missing = map.getOptional(999);
    EXPECT_FALSE(missing.has_value());
}

TEST(WTF_OrderedHashMap, InsertionOrderPreserved)
{
    OrderedHashMap<int, int> map;
    map.add(3, 300);
    map.add(1, 100);
    map.add(4, 400);
    map.add(1, 999); // Duplicate, should not change order
    map.add(5, 500);
    map.add(2, 200);

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(5u, keys.size());
    EXPECT_EQ(3, keys[0]);
    EXPECT_EQ(1, keys[1]);
    EXPECT_EQ(4, keys[2]);
    EXPECT_EQ(5, keys[3]);
    EXPECT_EQ(2, keys[4]);
}

TEST(WTF_OrderedHashMap, InsertionOrderPreservedAfterDeletion)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);
    map.add(3, 300);
    map.add(4, 400);
    map.add(5, 500);

    map.remove(3);

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(4u, keys.size());
    EXPECT_EQ(1, keys[0]);
    EXPECT_EQ(2, keys[1]);
    EXPECT_EQ(4, keys[2]);
    EXPECT_EQ(5, keys[3]);
}

TEST(WTF_OrderedHashMap, SetDoesNotChangeOrder)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);
    map.add(3, 300);

    map.set(2, 999);

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ(1, keys[0]);
    EXPECT_EQ(2, keys[1]); // Same position
    EXPECT_EQ(3, keys[2]);
    EXPECT_EQ(999, map.get(2)); // Value updated
}

TEST(WTF_OrderedHashMap, RemoveByKey)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);

    EXPECT_TRUE(map.remove(1));
    EXPECT_FALSE(map.contains(1));
    EXPECT_EQ(1u, map.size());
    EXPECT_FALSE(map.remove(999)); // Non-existent key
}

TEST(WTF_OrderedHashMap, RemoveByIterator)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);

    auto it = map.find(1);
    EXPECT_TRUE(map.remove(it));
    EXPECT_FALSE(map.contains(1));
    EXPECT_EQ(1u, map.size());
}

TEST(WTF_OrderedHashMap, Take)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);

    auto value = map.take(1);
    EXPECT_EQ(100, value);
    EXPECT_FALSE(map.contains(1));
    EXPECT_EQ(1u, map.size());

    auto missing = map.take(999);
    EXPECT_EQ(0, missing); // Default for missing
}

TEST(WTF_OrderedHashMap, TakeOptional)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);

    auto result = map.takeOptional(1);
    EXPECT_TRUE(result.has_value());
    EXPECT_EQ(100, *result);
    EXPECT_FALSE(map.contains(1));

    auto missing = map.takeOptional(999);
    EXPECT_FALSE(missing.has_value());
}

TEST(WTF_OrderedHashMap, TakeFirst)
{
    OrderedHashMap<int, int> map;
    map.add(3, 300);
    map.add(1, 100);
    map.add(2, 200);

    auto value = map.takeFirst();
    EXPECT_EQ(300, value); // First in insertion order
    EXPECT_EQ(2u, map.size());
}

TEST(WTF_OrderedHashMap, Clear)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);
    map.clear();

    EXPECT_TRUE(map.isEmpty());
    EXPECT_EQ(0u, map.size());
    EXPECT_TRUE(map.begin() == map.end());
}

TEST(WTF_OrderedHashMap, Swap)
{
    OrderedHashMap<int, int> map1;
    map1.add(1, 100);
    map1.add(2, 200);

    OrderedHashMap<int, int> map2;
    map2.add(3, 300);

    map1.swap(map2);

    EXPECT_EQ(1u, map1.size());
    EXPECT_TRUE(map1.contains(3));
    EXPECT_EQ(2u, map2.size());
    EXPECT_TRUE(map2.contains(1));
    EXPECT_TRUE(map2.contains(2));
}

TEST(WTF_OrderedHashMap, CopyConstruction)
{
    OrderedHashMap<int, int> map1;
    map1.add(1, 100);
    map1.add(2, 200);
    map1.add(3, 300);

    OrderedHashMap<int, int> map2(map1);

    EXPECT_EQ(3u, map2.size());

    // Check insertion order is preserved in copy
    Vector<int> keys;
    for (auto& pair : map2)
        keys.append(pair.key);

    EXPECT_EQ(1, keys[0]);
    EXPECT_EQ(2, keys[1]);
    EXPECT_EQ(3, keys[2]);
}

TEST(WTF_OrderedHashMap, MoveConstruction)
{
    OrderedHashMap<int, int> map1;
    map1.add(1, 100);
    map1.add(2, 200);

    OrderedHashMap<int, int> map2(WTF::move(map1));

    EXPECT_EQ(2u, map2.size());
    EXPECT_TRUE(map2.contains(1));
    EXPECT_TRUE(map2.contains(2));
    EXPECT_TRUE(map1.isEmpty());
}

TEST(WTF_OrderedHashMap, CopyAssignment)
{
    OrderedHashMap<int, int> map1;
    map1.add(1, 100);
    map1.add(2, 200);

    OrderedHashMap<int, int> map2;
    map2.add(9, 900);
    map2 = map1;

    EXPECT_EQ(2u, map2.size());
    EXPECT_TRUE(map2.contains(1));
    EXPECT_TRUE(map2.contains(2));
    EXPECT_FALSE(map2.contains(9));
}

TEST(WTF_OrderedHashMap, MoveAssignment)
{
    OrderedHashMap<int, int> map1;
    map1.add(1, 100);

    OrderedHashMap<int, int> map2;
    map2.add(9, 900);
    map2 = WTF::move(map1);

    EXPECT_EQ(1u, map2.size());
    EXPECT_TRUE(map2.contains(1));
    EXPECT_TRUE(map1.isEmpty());
}

TEST(WTF_OrderedHashMap, KeysIteration)
{
    OrderedHashMap<int, int> map;
    map.add(3, 300);
    map.add(1, 100);
    map.add(2, 200);

    Vector<int> keys;
    for (auto& key : map.keys())
        keys.append(key);

    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ(3, keys[0]);
    EXPECT_EQ(1, keys[1]);
    EXPECT_EQ(2, keys[2]);
}

TEST(WTF_OrderedHashMap, ValuesIteration)
{
    OrderedHashMap<int, int> map;
    map.add(3, 300);
    map.add(1, 100);
    map.add(2, 200);

    Vector<int> values;
    for (auto& value : map.values())
        values.append(value);

    EXPECT_EQ(3u, values.size());
    EXPECT_EQ(300, values[0]);
    EXPECT_EQ(100, values[1]);
    EXPECT_EQ(200, values[2]);
}

TEST(WTF_OrderedHashMap, RehashPreservesOrder)
{
    OrderedHashMap<int, int> map;
    // Insert enough entries to trigger rehashing
    Vector<int> expectedOrder;
    for (int i = 0; i < 100; ++i) {
        map.add(i, i * 10);
        expectedOrder.append(i);
    }

    Vector<int> actualOrder;
    for (auto& pair : map)
        actualOrder.append(pair.key);

    EXPECT_EQ(expectedOrder, actualOrder);
}

TEST(WTF_OrderedHashMap, DeleteAndReinsert)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);
    map.add(3, 300);

    map.remove(2);
    map.add(2, 250); // Re-add goes at end

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ(1, keys[0]);
    EXPECT_EQ(3, keys[1]);
    EXPECT_EQ(2, keys[2]); // Re-inserted at end
    EXPECT_EQ(250, map.get(2));
}

TEST(WTF_OrderedHashMap, ManyDeletesAndInserts)
{
    OrderedHashMap<int, int> map;
    for (int i = 0; i < 50; ++i)
        map.add(i, i);

    // Delete even numbers
    for (int i = 0; i < 50; i += 2)
        map.remove(i);

    EXPECT_EQ(25u, map.size());

    // Check remaining are in order
    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    for (int i = 0; i < 25; ++i)
        EXPECT_EQ(i * 2 + 1, keys[i]);
}

TEST(WTF_OrderedHashMap, StringKeys)
{
    OrderedHashMap<String, int> map;
    map.add("banana"_s, 2);
    map.add("apple"_s, 1);
    map.add("cherry"_s, 3);

    Vector<String> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ("banana"_s, keys[0]);
    EXPECT_EQ("apple"_s, keys[1]);
    EXPECT_EQ("cherry"_s, keys[2]);
}

TEST(WTF_OrderedHashMap, InitializerList)
{
    OrderedHashMap<int, int> map {
        { 3, 300 },
        { 1, 100 },
        { 2, 200 }
    };

    EXPECT_EQ(3u, map.size());

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    EXPECT_EQ(3, keys[0]);
    EXPECT_EQ(1, keys[1]);
    EXPECT_EQ(2, keys[2]);
}

TEST(WTF_OrderedHashMap, ReserveCapacity)
{
    OrderedHashMap<int, int> map;
    map.reserveInitialCapacity(100);

    for (int i = 0; i < 100; ++i)
        map.add(i, i);

    EXPECT_EQ(100u, map.size());

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);

    for (int i = 0; i < 100; ++i)
        EXPECT_EQ(i, keys[i]);
}

TEST(WTF_OrderedHashMap, ConstIteration)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);

    const auto& constMap = map;
    Vector<int> keys;
    for (auto& pair : constMap)
        keys.append(pair.key);

    EXPECT_EQ(2u, keys.size());
    EXPECT_EQ(1, keys[0]);
    EXPECT_EQ(2, keys[1]);
}

TEST(WTF_OrderedHashMap, FindReturnsCorrectIterator)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);
    map.add(2, 200);
    map.add(3, 300);

    auto it = map.find(2);
    EXPECT_TRUE(it != map.end());
    EXPECT_EQ(2, it->key);
    EXPECT_EQ(200, it->value);

    auto missing = map.find(999);
    EXPECT_TRUE(missing == map.end());
}

TEST(WTF_OrderedHashMap, IteratorComparison)
{
    OrderedHashMap<int, int> map;
    map.add(1, 100);

    EXPECT_TRUE(map.begin() != map.end());
    EXPECT_FALSE(map.begin() == map.end());

    OrderedHashMap<int, int>::const_iterator constBegin = map.begin();
    EXPECT_TRUE(constBegin == map.begin());
    EXPECT_TRUE(constBegin != map.end());
}

TEST(WTF_OrderedHashMap, CompactInPlacePreservesOrderAndCapacity)
{
    // Fills the initial entries array (capacity=6, bucketCount=8), deletes most,
    // then adds to trigger rehashForAdd on a table that cannot shrink below
    // initialBucketCount — forcing the compactInPlace branch.
    OrderedHashMap<int, int> map;
    for (int i = 0; i < 6; ++i)
        map.add(i, i * 10);
    unsigned initialCapacity = map.capacity();

    map.remove(1);
    map.remove(2);
    map.remove(3);
    map.remove(4);
    EXPECT_EQ(2u, map.size());
    EXPECT_EQ(initialCapacity, map.capacity());

    map.add(100, 1000);
    EXPECT_EQ(3u, map.size());
    EXPECT_EQ(initialCapacity, map.capacity()); // Reused the same allocation.

    Vector<int> keys;
    Vector<int> values;
    for (auto& pair : map) {
        keys.append(pair.key);
        values.append(pair.value);
    }
    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ(0, keys[0]);
    EXPECT_EQ(5, keys[1]);
    EXPECT_EQ(100, keys[2]);
    EXPECT_EQ(0, values[0]);
    EXPECT_EQ(50, values[1]);
    EXPECT_EQ(1000, values[2]);

    EXPECT_EQ(0, map.get(0));
    EXPECT_EQ(50, map.get(5));
    EXPECT_EQ(1000, map.get(100));
    EXPECT_FALSE(map.contains(1));
    EXPECT_FALSE(map.contains(4));
}

TEST(WTF_OrderedHashMap, CompactInPlaceOnLargerTable)
{
    OrderedHashMap<int, int> map;
    map.reserveInitialCapacity(12);
    unsigned reservedCapacity = map.capacity();
    EXPECT_GE(reservedCapacity, 12u);

    for (int i = 0; i < 12; ++i)
        map.add(i, i * 10);
    EXPECT_EQ(12u, map.size());
    EXPECT_EQ(reservedCapacity, map.capacity());

    // Keep liveCount at 3 so add hits compactInPlace (not shrink, not grow).
    for (int i = 0; i < 9; ++i)
        map.remove(i);
    EXPECT_EQ(3u, map.size());
    EXPECT_EQ(reservedCapacity, map.capacity());

    map.add(100, 1000);
    EXPECT_EQ(4u, map.size());
    EXPECT_EQ(reservedCapacity, map.capacity());

    Vector<int> keys;
    for (auto& pair : map)
        keys.append(pair.key);
    EXPECT_EQ(4u, keys.size());
    EXPECT_EQ(9, keys[0]);
    EXPECT_EQ(10, keys[1]);
    EXPECT_EQ(11, keys[2]);
    EXPECT_EQ(100, keys[3]);

    EXPECT_EQ(90, map.get(9));
    EXPECT_EQ(100, map.get(10));
    EXPECT_EQ(110, map.get(11));
    EXPECT_EQ(1000, map.get(100));
}

TEST(WTF_OrderedHashMap, CompactInPlaceWithStringValues)
{
    // Non-trivial value type exercises move/destroy paths inside compactInPlace.
    OrderedHashMap<int, String> map;
    for (int i = 0; i < 6; ++i)
        map.add(i, makeString("v"_s, i));
    unsigned initialCapacity = map.capacity();

    map.remove(1);
    map.remove(2);
    map.remove(3);
    map.remove(4);

    map.add(100, "new"_s);
    EXPECT_EQ(initialCapacity, map.capacity());
    EXPECT_EQ(3u, map.size());

    Vector<int> keys;
    Vector<String> values;
    for (auto& pair : map) {
        keys.append(pair.key);
        values.append(pair.value);
    }
    EXPECT_EQ(3u, keys.size());
    EXPECT_EQ(0, keys[0]);
    EXPECT_EQ(5, keys[1]);
    EXPECT_EQ(100, keys[2]);
    EXPECT_EQ("v0"_s, values[0]);
    EXPECT_EQ("v5"_s, values[1]);
    EXPECT_EQ("new"_s, values[2]);

    EXPECT_EQ("v0"_s, map.get(0));
    EXPECT_EQ("v5"_s, map.get(5));
    EXPECT_EQ("new"_s, map.get(100));
}

TEST(WTF_OrderedHashMap, RemoveIfAcrossShrinkThreshold)
{
    // Fill past initialBucketCount so shrinkIfNeeded() can actually rehash, then
    // removeIf enough entries to cross the 1/4 shrink threshold. Prior to the fix
    // that deferred shrink, this would rehash mid-iteration and skip entries.
    OrderedHashMap<int, int> map;
    for (int i = 0; i < 64; ++i)
        map.add(i, i * 10);
    EXPECT_EQ(64u, map.size());

    bool changed = map.removeIf([](auto& entry) {
        return entry.key >= 8;
    });
    EXPECT_TRUE(changed);
    EXPECT_EQ(8u, map.size());

    Vector<int> keys;
    Vector<int> values;
    for (auto& entry : map) {
        keys.append(entry.key);
        values.append(entry.value);
    }
    EXPECT_EQ(8u, keys.size());
    for (unsigned i = 0; i < keys.size(); ++i) {
        EXPECT_EQ(static_cast<int>(i), keys[i]);
        EXPECT_EQ(static_cast<int>(i) * 10, values[i]);
    }

    for (int i = 0; i < 8; ++i) {
        EXPECT_TRUE(map.contains(i));
        EXPECT_EQ(i * 10, map.get(i));
    }
    for (int i = 8; i < 64; ++i)
        EXPECT_FALSE(map.contains(i));
}

TEST(WTF_OrderedHashMap, MoveOnlyValue)
{
    OrderedHashMap<int, MoveOnly> map;
    auto addResult = map.add(1, MoveOnly(100));
    EXPECT_TRUE(addResult.isNewEntry);
    EXPECT_EQ(100u, addResult.iterator->value.value());

    map.set(2, MoveOnly(200));
    map.add(3, MoveOnly(300));
    EXPECT_EQ(3u, map.size());
    EXPECT_EQ(100u, map.find(1)->value.value());
    EXPECT_EQ(200u, map.find(2)->value.value());
    EXPECT_EQ(300u, map.find(3)->value.value());

    auto ensured = map.ensure(4, [] { return MoveOnly(400); });
    EXPECT_TRUE(ensured.isNewEntry);
    EXPECT_EQ(400u, ensured.iterator->value.value());

    auto taken = map.take(2);
    EXPECT_EQ(200u, taken.value());
    EXPECT_EQ(3u, map.size());
    EXPECT_FALSE(map.contains(2));

    // Insertion order should still be 1, 3, 4 after removing 2.
    Vector<int> keysInOrder;
    for (auto& entry : map)
        keysInOrder.append(entry.key);
    EXPECT_EQ(3u, keysInOrder.size());
    EXPECT_EQ(1, keysInOrder[0]);
    EXPECT_EQ(3, keysInOrder[1]);
    EXPECT_EQ(4, keysInOrder[2]);
}

TEST(WTF_OrderedHashMap, MoveOnlyValueRehash)
{
    // Force enough additions to trigger rehash with move-only values, exercising
    // the move construction in the rehash path.
    OrderedHashMap<int, MoveOnly> map;
    for (unsigned i = 0; i < 64; ++i)
        map.add(i, MoveOnly(i * 7));
    EXPECT_EQ(64u, map.size());
    for (unsigned i = 0; i < 64; ++i)
        EXPECT_EQ(i * 7, map.find(i)->value.value());
}

TEST(WTF_OrderedHashMap, HashTranslatorFindContainsGet)
{
    OrderedHashMap<String, unsigned> map;
    map.add("alpha"_s, 1u);
    map.add("beta"_s, 2u);
    map.add("gamma"_s, 3u);

    auto it = map.find<StringViewHashTranslator>(StringView { "beta"_s });
    EXPECT_TRUE(it != map.end());
    EXPECT_EQ(2u, it->value);

    EXPECT_TRUE(map.contains<StringViewHashTranslator>(StringView { "alpha"_s }));
    EXPECT_TRUE(map.contains<StringViewHashTranslator>(StringView { "gamma"_s }));
    EXPECT_FALSE(map.contains<StringViewHashTranslator>(StringView { "delta"_s }));

    EXPECT_EQ(1u, map.get<StringViewHashTranslator>(StringView { "alpha"_s }));
    EXPECT_EQ(3u, map.get<StringViewHashTranslator>(StringView { "gamma"_s }));
    EXPECT_EQ(0u, map.get<StringViewHashTranslator>(StringView { "missing"_s }));
}

namespace {

// Mirrors TrackedValue in OrderedHashSet.cpp — a value type whose operator=
// requires the LHS to be in a constructed state (one of the known sentinels).
// Used as the key in a map-shaped OrderedHashTable to exercise the same
// translator-on-raw-storage path for KeyValuePair entries.
class TrackedKey {
public:
    enum State : uint32_t { Garbage = 0xDEADBEEF, Empty = 0xE11E, Deleted = 0xDEAD, Live = 0xA11E };

    static int liveCount;

    TrackedKey() : m_state(Empty), m_value(0) { }
    explicit TrackedKey(int v) : m_state(Live), m_value(v) { ++liveCount; }
    TrackedKey(const TrackedKey& other) : m_state(other.m_state), m_value(other.m_value)
    {
        if (m_state == Live)
            ++liveCount;
    }
    TrackedKey(TrackedKey&& other) noexcept : m_state(other.m_state), m_value(other.m_value)
    {
        if (m_state == Live)
            ++liveCount;
    }
    TrackedKey(WTF::HashTableDeletedValueType) : m_state(Deleted), m_value(0) { }

    ~TrackedKey()
    {
        if (m_state == Live)
            --liveCount;
        m_state = Garbage;
    }

    TrackedKey& operator=(const TrackedKey& other)
    {
        EXPECT_TRUE(m_state == Empty || m_state == Live || m_state == Deleted);
        if (m_state == Live)
            --liveCount;
        m_state = other.m_state;
        m_value = other.m_value;
        if (m_state == Live)
            ++liveCount;
        return *this;
    }

    bool isHashTableDeletedValue() const { return m_state == Deleted; }
    bool operator==(const TrackedKey& other) const { return m_state == other.m_state && m_value == other.m_value; }

    int value() const { return m_value; }

private:
    uint32_t m_state;
    int m_value;
};

int TrackedKey::liveCount = 0;

struct TrackedKeyHash {
    static unsigned hash(const TrackedKey& k) { return IntHash<int>::hash(k.value()); }
    static bool equal(const TrackedKey& a, const TrackedKey& b) { return a == b; }
};

struct TrackedKeyTraits : WTF::SimpleClassHashTraits<TrackedKey> {
    static constexpr bool emptyValueIsZero = false;
};

using TrackedKVP = KeyValuePair<TrackedKey, int>;

// KeyValuePairHashTraits already computes emptyValueIsZero = KeyTraits::emptyValueIsZero &&
// ValueTraits::emptyValueIsZero, which is false for TrackedKey, so constructEmptyValue runs.
using TrackedKVPTraits = WTF::KeyValuePairHashTraits<TrackedKeyTraits, HashTraits<int>>;

struct TrackedKVPTranslator {
    static unsigned hash(int v) { return IntHash<int>::hash(v); }
    static bool equal(const TrackedKey& a, int b) { return a.value() == b; }
    static void translate(TrackedKVP& location, int v, NOESCAPE const auto&)
    {
        // Standard WTF translator convention: assign. Both key and value
        // assignments require the LHS to be a constructed KeyValuePair.
        location.key = TrackedKey(v);
        location.value = v * 10;
    }
};

using TrackedOrderedHashTable = WTF::OrderedHashTable<TrackedKey, TrackedKVP, WTF::KeyValuePairKeyExtractor<TrackedKVP>, TrackedKeyHash, TrackedKVPTraits, TrackedKeyTraits, WTF::HashTableMalloc>;

}

TEST(WTF_OrderedHashMap, HashTranslatorAddConstructsEmptyBeforeAssign)
{
    // Map-side equivalent of the OrderedHashSet test. Without the pre-translate
    // constructEmptyValue, `location.key = ...` would assign into raw malloc
    // storage and TrackedKey::operator= would EXPECT-fail because m_state would
    // be random bits rather than one of the known sentinels.
    TrackedKey::liveCount = 0;
    auto noFunctor = []() ALWAYS_INLINE_LAMBDA -> TrackedKVP { return { }; };
    {
        TrackedOrderedHashTable table;
        for (int i = 0; i < 32; ++i) {
            auto r = table.add<TrackedKVPTranslator>(i, noFunctor);
            EXPECT_TRUE(r.isNewEntry);
        }
        EXPECT_EQ(32u, table.size());

        // Remove half, then re-add via the translator so the path also runs
        // after internal compact/rehash activity.
        for (int i = 0; i < 32; i += 2)
            table.remove(TrackedKey(i));
        EXPECT_EQ(16u, table.size());
        for (int i = 0; i < 32; i += 2) {
            auto r = table.add<TrackedKVPTranslator>(i, noFunctor);
            EXPECT_TRUE(r.isNewEntry);
        }
        EXPECT_EQ(32u, table.size());

        // Verify values survived correctly.
        int seen = 0;
        for (auto it = table.begin(); it != table.end(); ++it) {
            EXPECT_EQ(it->key.value() * 10, it->value);
            ++seen;
        }
        EXPECT_EQ(32, seen);
    }
    EXPECT_EQ(0, TrackedKey::liveCount);
}

TEST(WTF_OrderedHashMap, EqualIgnoringOrder)
{
    // OrderedHashMap intentionally does not define operator==, so that the
    // order-sensitive vs order-insensitive choice is explicit at the call
    // site. equalIgnoringOrder compares contents, matching HashMap::operator==
    // semantics.
    OrderedHashMap<String, unsigned> a;
    a.add("alpha"_s, 1);
    a.add("beta"_s, 2);
    a.add("gamma"_s, 3);

    OrderedHashMap<String, unsigned> b;
    b.add("gamma"_s, 3);
    b.add("alpha"_s, 1);
    b.add("beta"_s, 2);

    EXPECT_TRUE(equalIgnoringOrder(a, b));
    EXPECT_TRUE(equalIgnoringOrder(b, a));

    // Sanity: the two really are in different iteration order.
    auto itA = a.begin();
    auto itB = b.begin();
    EXPECT_NE(itA->key, itB->key);
}

TEST(WTF_OrderedHashMap, EqualIgnoringOrderDifferentSize)
{
    OrderedHashMap<String, unsigned> a;
    a.add("alpha"_s, 1);
    a.add("beta"_s, 2);

    OrderedHashMap<String, unsigned> b;
    b.add("alpha"_s, 1);

    EXPECT_FALSE(equalIgnoringOrder(a, b));
    EXPECT_FALSE(equalIgnoringOrder(b, a));
}

TEST(WTF_OrderedHashMap, EqualIgnoringOrderDifferentValues)
{
    OrderedHashMap<String, unsigned> a;
    a.add("alpha"_s, 1);
    a.add("beta"_s, 2);

    OrderedHashMap<String, unsigned> b;
    b.add("alpha"_s, 1);
    b.add("beta"_s, 99);

    EXPECT_FALSE(equalIgnoringOrder(a, b));
    EXPECT_FALSE(equalIgnoringOrder(b, a));
}

TEST(WTF_OrderedHashMap, EqualIgnoringOrderEmpty)
{
    OrderedHashMap<String, unsigned> a;
    OrderedHashMap<String, unsigned> b;
    EXPECT_TRUE(equalIgnoringOrder(a, b));

    a.add("key"_s, 0);
    EXPECT_FALSE(equalIgnoringOrder(a, b));
}

static_assert(std::ranges::bidirectional_range<OrderedHashMap<int, int>>);
static_assert(std::ranges::bidirectional_range<const OrderedHashMap<int, int>>);
static_assert(std::ranges::bidirectional_range<decltype(std::declval<OrderedHashMap<int, int>&>().keys())>);
static_assert(std::ranges::bidirectional_range<decltype(std::declval<const OrderedHashMap<int, int>&>().keys())>);
static_assert(std::ranges::bidirectional_range<decltype(std::declval<OrderedHashMap<int, int>&>().values())>);
static_assert(std::ranges::bidirectional_range<decltype(std::declval<const OrderedHashMap<int, int>&>().values())>);
static_assert(std::bidirectional_iterator<OrderedHashMap<int, int>::reverse_iterator>);
static_assert(std::bidirectional_iterator<OrderedHashMap<int, int>::const_reverse_iterator>);
static_assert(std::ranges::bidirectional_range<JSON::Object>);
static_assert(std::ranges::bidirectional_range<decltype(std::declval<const JSON::Object&>().keys())>);

static_assert(!std::is_convertible_v<OrderedHashMap<int, int>::AddResult, bool>);
static_assert(std::is_constructible_v<bool, OrderedHashMap<int, int>::AddResult>);

TEST(WTF_OrderedHashMap, AddResultOperatorBool)
{
    OrderedHashMap<int, int> map;

    if (auto result = map.add(1, 100))
        EXPECT_EQ(100, result.iterator->value);
    else
        FAIL();

    if (map.add(1, 200))
        FAIL();
    EXPECT_EQ(100, map.get(1));

    EXPECT_TRUE(map.set(2, 200));
    EXPECT_FALSE(map.set(2, 201));
    EXPECT_EQ(201, map.get(2));

    EXPECT_TRUE(map.ensure(3, [] {
        return 300;
    }));
    EXPECT_FALSE(map.ensure(3, [] {
        return 301;
    }));
    EXPECT_EQ(300, map.get(3));
}

TEST(WTF_OrderedHashMap, IteratorPostfixIncrementAndDecrement)
{
    OrderedHashMap<int, int> map;
    for (int i = 1; i <= 5; ++i)
        map.add(i, i * 100);
    map.remove(1);
    map.remove(3);

    auto it = map.begin();
    EXPECT_EQ(2, it->key);
    auto previous = it++;
    EXPECT_EQ(2, previous->key);
    EXPECT_EQ(4, it->key);

    it = map.end();
    --it;
    EXPECT_EQ(5, it->key);
    previous = it--;
    EXPECT_EQ(5, previous->key);
    EXPECT_EQ(4, it->key);
    --it;
    EXPECT_EQ(2, it->key);
    EXPECT_TRUE(it == map.begin());

    const auto& constMap = map;
    auto constIt = constMap.end();
    --constIt;
    EXPECT_EQ(500, constIt->value);
    auto constPrevious = constIt--;
    EXPECT_EQ(500, constPrevious->value);
    EXPECT_EQ(400, constIt->value);
    constIt++;
    EXPECT_TRUE(constIt == constPrevious);

    auto keyIt = map.keys().end();
    --keyIt;
    EXPECT_EQ(5, *keyIt);
    EXPECT_EQ(5, *keyIt--);
    EXPECT_EQ(4, *keyIt);
    EXPECT_EQ(4, *keyIt++);
    EXPECT_EQ(5, *keyIt);

    auto constKeyIt = constMap.keys().end();
    --constKeyIt;
    EXPECT_EQ(5, *constKeyIt);
    EXPECT_EQ(5, *constKeyIt--);
    EXPECT_EQ(4, *constKeyIt);

    auto valueIt = map.values().end();
    --valueIt;
    EXPECT_EQ(500, *valueIt);
    EXPECT_EQ(500, *valueIt--);
    EXPECT_EQ(400, *valueIt);
    *valueIt = 401;
    EXPECT_EQ(401, map.get(4));
    EXPECT_EQ(401, *valueIt++);
    EXPECT_EQ(500, *valueIt);

    auto constValueIt = constMap.values().end();
    --constValueIt;
    EXPECT_EQ(500, *constValueIt);
    EXPECT_EQ(500, *constValueIt--);
    EXPECT_EQ(401, *constValueIt);
}

TEST(WTF_OrderedHashMap, ReverseIteration)
{
    OrderedHashMap<int, int> map;
    EXPECT_TRUE(map.rbegin() == map.rend());

    for (int i = 1; i <= 5; ++i)
        map.add(i, i * 100);
    // Removing the first entry makes begin() skip a deleted slot, which is where reverse iteration must stop.
    map.remove(1);
    map.remove(3);

    Vector<int> keys;
    for (auto it = map.rbegin(); it != map.rend(); ++it)
        keys.append(it->key);
    EXPECT_EQ(Vector<int>({ 5, 4, 2 }), keys);

    for (auto it = map.rbegin(); it != map.rend(); ++it)
        it->value += 1;
    EXPECT_EQ(501, map.get(5));
    EXPECT_EQ(401, map.get(4));
    EXPECT_EQ(201, map.get(2));

    const auto& constMap = map;
    Vector<int> values;
    for (auto it = constMap.rbegin(); it != constMap.rend(); ++it)
        values.append(it->value);
    EXPECT_EQ(Vector<int>({ 501, 401, 201 }), values);

    keys.clear();
    for (auto& entry : map | std::views::reverse)
        keys.append(entry.key);
    EXPECT_EQ(Vector<int>({ 5, 4, 2 }), keys);

    keys.clear();
    auto keysRange = constMap.keys();
    for (int key : keysRange | std::views::reverse)
        keys.append(key);
    EXPECT_EQ(Vector<int>({ 5, 4, 2 }), keys);
}

TEST(WTF_OrderedHashMap, FirstAndLast)
{
    OrderedHashMap<int, int> map;
    map.add(3, 300);
    map.add(1, 100);
    map.add(2, 200);

    EXPECT_EQ(3, map.first().key);
    EXPECT_EQ(300, map.first().value);
    EXPECT_EQ(2, map.last().key);
    EXPECT_EQ(200, map.last().value);

    map.first().value = 301;
    map.last().value = 201;
    EXPECT_EQ(301, map.get(3));
    EXPECT_EQ(201, map.get(2));

    const auto& constMap = map;
    EXPECT_EQ(3, constMap.first().key);
    EXPECT_EQ(2, constMap.last().key);

    map.remove(3);
    map.remove(2);
    EXPECT_EQ(1, map.first().key);
    EXPECT_EQ(1, map.last().key);
}

TEST(WTF_OrderedHashMap, TakeLast)
{
    OrderedHashMap<int, String> map;
    map.add(3, "three"_s);
    map.add(1, "one"_s);
    map.add(2, "two"_s);

    EXPECT_EQ("two"_s, map.takeLast());
    EXPECT_EQ(2u, map.size());
    EXPECT_EQ(1, map.last().key);

    EXPECT_EQ("one"_s, map.takeLast());
    EXPECT_EQ("three"_s, map.takeLast());
    EXPECT_TRUE(map.isEmpty());

    EXPECT_TRUE(map.takeLast().isNull());
    EXPECT_TRUE(map.takeFirst().isNull());
}

TEST(WTF_OrderedHashMap, KeysAndValuesIteratorCrossConstnessComparison)
{
    OrderedHashMap<int, int> map {
        { 1, 100 },
        { 2, 200 }
    };
    const auto& constMap = map;

    auto keys = map.keys();
    auto constKeys = constMap.keys();
    EXPECT_TRUE(keys.begin() == constKeys.begin());
    EXPECT_TRUE(constKeys.begin() == keys.begin());
    EXPECT_TRUE(keys.end() == constKeys.end());
    EXPECT_TRUE(keys.begin() != constKeys.end());
    EXPECT_TRUE(constKeys.end() != keys.begin());

    auto values = map.values();
    auto constValues = constMap.values();
    EXPECT_TRUE(values.begin() == constValues.begin());
    EXPECT_TRUE(constValues.begin() == values.begin());
    EXPECT_TRUE(values.end() == constValues.end());
    EXPECT_TRUE(values.begin() != constValues.end());
    EXPECT_TRUE(constValues.end() != values.begin());
}

TEST(WTF_OrderedHashMap, OperatorEqual)
{
    OrderedHashMap<int, String> a;
    OrderedHashMap<int, String> b;
    EXPECT_TRUE(a == b);

    a.add(1, "one"_s);
    a.add(2, "two"_s);
    EXPECT_FALSE(a == b);

    b.add(1, "one"_s);
    b.add(2, "two"_s);
    EXPECT_TRUE(a == b);
    EXPECT_TRUE(b == a);

    // Same entries in a different order are not equal, but are equal ignoring order.
    OrderedHashMap<int, String> reversed;
    reversed.add(2, "two"_s);
    reversed.add(1, "one"_s);
    EXPECT_FALSE(a == reversed);
    EXPECT_TRUE(a != reversed);
    EXPECT_TRUE(equalIgnoringOrder(a, reversed));

    OrderedHashMap<int, String> differentValue;
    differentValue.add(1, "one"_s);
    differentValue.add(2, "deux"_s);
    EXPECT_FALSE(a == differentValue);

    // Deleted slots do not affect equality.
    OrderedHashMap<int, String> withHoles;
    withHoles.add(0, "zero"_s);
    withHoles.add(1, "one"_s);
    withHoles.add(3, "three"_s);
    withHoles.add(2, "two"_s);
    withHoles.remove(0);
    withHoles.remove(3);
    EXPECT_TRUE(a == withHoles);
}

TEST(WTF_OrderedHashMap, RefPtrKey_LookupUsingRawPointer)
{
    DerivedRefLogger a("a");
    DerivedRefLogger b("b");

    OrderedHashMap<RefPtr<RefLogger>, int> map;
    map.add(RefPtr<RefLogger> { &a }, 1);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());

    RefLogger* rawA = &a;
    const RefLogger* constRawA = &a;

    EXPECT_TRUE(map.find(rawA) != map.end());
    EXPECT_EQ(1, map.find(rawA)->value);
    EXPECT_TRUE(std::as_const(map).find(constRawA) != std::as_const(map).end());
    EXPECT_TRUE(map.find(&b) == map.end());
    EXPECT_TRUE(map.contains(rawA));
    EXPECT_TRUE(map.contains(constRawA));
    EXPECT_FALSE(map.contains(&b));
    EXPECT_EQ(1, map.get(rawA));
    EXPECT_EQ(0, map.get(&b));
    EXPECT_EQ(1, map.inlineGet(rawA));
    EXPECT_EQ(std::optional<int> { 1 }, map.getOptional(rawA));
    EXPECT_EQ(std::nullopt, map.getOptional(&b));
    EXPECT_FALSE(map.remove(&b));
    EXPECT_EQ(0, map.take(&b));
    EXPECT_EQ(std::nullopt, map.takeOptional(&b));
    EXPECT_STREQ("", takeLogStr().c_str());

    EXPECT_EQ(1, map.take(rawA));
    EXPECT_TRUE(map.isEmpty());
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());

    map.add(RefPtr<RefLogger> { &a }, 2);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());
    EXPECT_EQ(std::optional<int> { 2 }, map.takeOptional(rawA));
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());

    map.add(RefPtr<RefLogger> { &a }, 3);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());
    EXPECT_TRUE(map.remove(rawA));
    EXPECT_TRUE(map.isEmpty());
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());
}

TEST(WTF_OrderedHashMap, RefPtrKey_LookupUsingReference)
{
    DerivedRefLogger a("a");
    DerivedRefLogger b("b");

    OrderedHashMap<RefPtr<RefLogger>, int> map;
    map.add(RefPtr<RefLogger> { &a }, 1);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());

    const RefLogger& constA = a;

    EXPECT_TRUE(map.find(a) != map.end());
    EXPECT_TRUE(std::as_const(map).find(constA) != std::as_const(map).end());
    EXPECT_TRUE(map.find(b) == map.end());
    EXPECT_TRUE(map.contains(a));
    EXPECT_TRUE(map.contains(constA));
    EXPECT_FALSE(map.contains(b));
    EXPECT_EQ(1, map.get(a));
    EXPECT_EQ(0, map.get(b));
    EXPECT_EQ(1, map.inlineGet(a));
    EXPECT_EQ(std::optional<int> { 1 }, map.getOptional(a));
    EXPECT_EQ(std::nullopt, map.getOptional(b));
    EXPECT_FALSE(map.remove(b));
    EXPECT_EQ(0, map.take(b));
    EXPECT_EQ(std::nullopt, map.takeOptional(b));
    EXPECT_STREQ("", takeLogStr().c_str());

    EXPECT_EQ(1, map.take(a));
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());

    map.add(RefPtr<RefLogger> { &a }, 2);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());
    EXPECT_EQ(std::optional<int> { 2 }, map.takeOptional(a));
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());

    map.add(RefPtr<RefLogger> { &a }, 3);
    EXPECT_STREQ("ref(a) ", takeLogStr().c_str());
    EXPECT_TRUE(map.remove(a));
    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());
}

TEST(WTF_OrderedHashMap, RefKey_LookupUsingRawPointerAndReference)
{
    RefLogger a("a");
    RefLogger b("b");

    {
        OrderedHashMap<Ref<RefLogger>, int> map;
        Ref<RefLogger> ref(a);
        map.add(WTF::move(ref), 1);
        EXPECT_STREQ("ref(a) ", takeLogStr().c_str());

        EXPECT_TRUE(map.find(a) != map.end());
        EXPECT_TRUE(map.find(&a) != map.end());
        EXPECT_TRUE(map.find(b) == map.end());
        EXPECT_TRUE(map.contains(a));
        EXPECT_TRUE(map.contains(&a));
        EXPECT_FALSE(map.contains(b));
        EXPECT_EQ(1, map.get(a));
        EXPECT_EQ(1, map.get(&a));
        EXPECT_EQ(0, map.get(b));
        EXPECT_EQ(std::optional<int> { 1 }, map.getOptional(a));
        EXPECT_EQ(std::nullopt, map.getOptional(&b));
        EXPECT_STREQ("", takeLogStr().c_str());

        EXPECT_EQ(1, map.take(a));
        EXPECT_TRUE(map.isEmpty());
        EXPECT_STREQ("deref(a) ", takeLogStr().c_str());

        map.add(Ref { a }, 2);
        EXPECT_STREQ("ref(a) ", takeLogStr().c_str());
    }

    EXPECT_STREQ("deref(a) ", takeLogStr().c_str());
}

} // namespace TestWebKitAPI
