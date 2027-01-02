/*
 * Copyright (C) 2011-2022 Apple Inc. All rights reserved.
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

#include "Helpers/Counters.h"
#include "MoveOnly.h"
#include <ranges>
#include <string>
#include <wtf/CrossThreadCopier.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/ListHashSet.h>
#include <wtf/Variant.h>
#include <wtf/Vector.h>
#include <wtf/text/StringHash.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

TEST(WTF_Vector, Basic)
{
    Vector<int> intVector;
    EXPECT_TRUE(intVector.isEmpty());
    EXPECT_EQ(nullptr, intVector.span().data());
    EXPECT_EQ(0U, intVector.size());
    EXPECT_EQ(0U, intVector.capacity());

    auto intSpan = intVector.span();
    EXPECT_EQ(nullptr, intSpan.data());
    EXPECT_EQ(0U, intSpan.size());
    EXPECT_EQ(0U, intSpan.size_bytes());
}

TEST(WTF_Vector, ZeroSize)
{
    Vector<int> intVector(0);
    EXPECT_TRUE(intVector.isEmpty());
    EXPECT_EQ(nullptr, intVector.span().data());
    EXPECT_EQ(0U, intVector.size());
    EXPECT_EQ(0U, intVector.capacity());

    auto intSpan = intVector.span();
    EXPECT_EQ(nullptr, intSpan.data());
    EXPECT_EQ(0U, intSpan.size());
    EXPECT_EQ(0U, intSpan.size_bytes());

    intVector.append(0);
    intVector.removeLast();
    EXPECT_TRUE(intVector.isEmpty());
    EXPECT_NE(nullptr, intVector.span().data());
    EXPECT_EQ(0U, intVector.size());
    EXPECT_NE(0U, intVector.capacity());

    auto intSpanExpanded = intVector.span();
    EXPECT_NE(nullptr, intSpanExpanded.data());
    EXPECT_EQ(0U, intSpanExpanded.size());
    EXPECT_EQ(0U, intSpanExpanded.size_bytes());
}

TEST(WTF_Vector, Iterator)
{
    Vector<int> intVector;
    intVector.append(10);
    intVector.append(11);
    intVector.append(12);
    intVector.append(13);

    Vector<int>::iterator it = intVector.begin();
    Vector<int>::iterator end = intVector.end();
    EXPECT_TRUE(end != it);

    EXPECT_EQ(10, *it);
    ++it;
    EXPECT_EQ(11, *it);
    ++it;
    EXPECT_EQ(12, *it);
    ++it;
    EXPECT_EQ(13, *it);
    ++it;

    EXPECT_TRUE(end == it);
}

TEST(WTF_Vector, OverloadedOperatorAmpersand)
{
    struct Test {
    private:
        Test* operator&() = delete;
    };

    Vector<Test> vector;
    vector.append(Test());
}

TEST(WTF_Vector, AppendLast)
{
    Vector<unsigned> vector;
    vector.append(0);

    // FIXME: This test needs to be run with GuardMalloc to show the bug.
    for (size_t i = 0; i < 100; ++i)
        vector.append(const_cast<const unsigned&>(vector.last()));
}

TEST(WTF_Vector, InitializerList)
{
    Vector<int> vector = { 1, 2, 3, 4 };
    EXPECT_EQ(4U, vector.size());

    EXPECT_EQ(1, vector[0]);
    EXPECT_EQ(2, vector[1]);
    EXPECT_EQ(3, vector[2]);
    EXPECT_EQ(4, vector[3]);
}

TEST(WTF_Vector, ReserveCapacityTag)
{
    Vector<int> vector(ReserveCapacityTag { }, 10);
    EXPECT_TRUE(vector.isEmpty());
    EXPECT_EQ(0U, vector.size());
    EXPECT_GE(vector.capacity(), 10U);

    auto capacity = vector.capacity();
    auto* buffer = vector.span().data();
    EXPECT_NE(nullptr, buffer);
    for (int i = 0; i < 10; ++i)
        vector.append(i);

    EXPECT_EQ(10U, vector.size());
    EXPECT_EQ(capacity, vector.capacity());
    EXPECT_EQ(buffer, vector.span().data());
    for (int i = 0; i < 10; ++i)
        EXPECT_EQ(i, vector[i]);
}

TEST(WTF_Vector, ReserveCapacityTagZero)
{
    Vector<int> vector(ReserveCapacityTag { }, 0);
    EXPECT_TRUE(vector.isEmpty());
    EXPECT_EQ(0U, vector.capacity());
    EXPECT_EQ(nullptr, vector.span().data());
}

TEST(WTF_Vector, ReserveCapacityTagInline)
{
    Vector<int, 8> smallVector(ReserveCapacityTag { }, 4);
    EXPECT_TRUE(smallVector.isEmpty());
    EXPECT_EQ(8U, smallVector.capacity());

    Vector<int, 8> largeVector(ReserveCapacityTag { }, 20);
    EXPECT_TRUE(largeVector.isEmpty());
    EXPECT_GE(largeVector.capacity(), 20U);

    auto* buffer = largeVector.span().data();
    for (int i = 0; i < 20; ++i)
        largeVector.append(i);
    EXPECT_EQ(buffer, largeVector.span().data());
}

TEST(WTF_Vector, ReserveCapacityTagDoesNotConstructElements)
{
    ConstructorDestructorCounter::TestingScope scope;
    {
        Vector<ConstructorDestructorCounter> vector(ReserveCapacityTag { }, 5);
        EXPECT_TRUE(vector.isEmpty());
        EXPECT_GE(vector.capacity(), 5U);
    }
    EXPECT_EQ(0U, ConstructorDestructorCounter::constructionCount);
    EXPECT_EQ(0U, ConstructorDestructorCounter::destructionCount);
}

TEST(WTF_Vector, ConstructWithFrom)
{
    auto vector = Vector<int>::from(1, 2, 3, 4, 5);
    EXPECT_EQ(5U, vector.size());
    EXPECT_EQ(5U, vector.capacity());

    EXPECT_EQ(1, vector[0]);
    EXPECT_EQ(2, vector[1]);
    EXPECT_EQ(3, vector[2]);
    EXPECT_EQ(4, vector[3]);
    EXPECT_EQ(5, vector[4]);
}

TEST(WTF_Vector, ConstructWithFromString)
{
    String s1 = "s1"_s;
    String s2 = "s2"_s;
    String s3 = s1;
    auto vector = Vector<String>::from(s1, s2, WTF::move(s3));
    EXPECT_EQ(3U, vector.size());
    EXPECT_EQ(3U, vector.capacity());

    EXPECT_TRUE(s1 == vector[0]);
    EXPECT_TRUE(s2 == vector[1]);
    EXPECT_TRUE(s1 == vector[2]);
    SUPPRESS_USE_AFTER_MOVE EXPECT_TRUE(s3.isNull());
}

TEST(WTF_Vector, IsolatedCopy)
{
    String s1 = "s1"_s;
    String s2 = "s2"_s;

    auto vector1 = Vector<String>::from(WTF::move(s1), s2);
    EXPECT_EQ(2U, vector1.size());
    EXPECT_EQ(2U, vector1.capacity());

    auto* data1 = vector1[0].impl();
    auto* data2 = vector1[1].impl();

    auto vector2 = crossThreadCopyIfNeeded(vector1);

    EXPECT_TRUE("s1"_s == vector2[0]);
    EXPECT_TRUE("s2"_s == vector2[1]);

    // Strings are shared across threads rather than copied.
    EXPECT_TRUE(data1 == vector2[0].impl());
    EXPECT_TRUE(data2 == vector2[1].impl());

    auto vector3 = crossThreadCopyIfNeeded(WTF::move(vector1));
    SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, vector1.size());

    EXPECT_TRUE("s1"_s == vector3[0]);
    EXPECT_TRUE("s2"_s == vector3[1]);

    EXPECT_TRUE(data1 == vector3[0].impl());
    EXPECT_TRUE(data2 == vector3[1].impl());
}

TEST(WTF_Vector, ConstructWithFromMoveOnly)
{
    auto vector1 = Vector<MoveOnly>::from(MoveOnly(1));
    auto vector3 = Vector<MoveOnly>::from(MoveOnly(1), MoveOnly(2), MoveOnly(3));

    EXPECT_EQ(1U, vector1.size());
    EXPECT_EQ(1U, vector1.capacity());

    EXPECT_EQ(3U, vector3.size());
    EXPECT_EQ(3U, vector3.capacity());

    EXPECT_EQ(1U, vector1[0].value());
    EXPECT_EQ(1U, vector3[0].value());
    EXPECT_EQ(2U, vector3[1].value());
    EXPECT_EQ(3U, vector3[2].value());
}

TEST(WTF_Vector, InitializeFromOtherInitialCapacity)
{
    Vector<int> vector = { 1, 3, 2, 4, 5 };
    Vector<int> vectorCopy(vector);
    EXPECT_EQ(5U, vector.size());
    EXPECT_EQ(5U, vectorCopy.size());
    EXPECT_EQ(5U, vectorCopy.capacity());
}

TEST(WTF_Vector, InitializeFromOtherInlineInitialCapacity)
{
    Vector<int, 3> vector = { 1, 3, 2, 4 };
    Vector<int, 5> vectorCopy(vector);
    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());
    EXPECT_EQ(5U, vectorCopy.capacity());

    EXPECT_EQ(1, vectorCopy[0]);
    EXPECT_EQ(3, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(4, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, InitializeFromOtherInlineBigToSmallInitialCapacity)
{
    Vector<int, 5> vector = { 1, 3, 2, 4 };
    Vector<int, 3> vectorCopy(vector);
    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(5U, vector.capacity());
    EXPECT_EQ(4U, vectorCopy.size());
    EXPECT_EQ(4U, vectorCopy.capacity());

    EXPECT_EQ(1, vectorCopy[0]);
    EXPECT_EQ(3, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(4, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, CopyFromOtherInitialCapacity)
{
    Vector<int, 3> vector = { 1, 3, 2, 4 };
    Vector<int, 5> vectorCopy { 0 };
    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(1U, vectorCopy.size());

    vectorCopy = vector;

    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());
    EXPECT_EQ(5U, vectorCopy.capacity());

    EXPECT_EQ(1, vectorCopy[0]);
    EXPECT_EQ(3, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(4, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, InitializeFromOtherOverflowBehavior)
{
    Vector<int, 7, WTF::CrashOnOverflow> vector = { 4, 3, 2, 1 };
    Vector<int, 7, UnsafeVectorOverflow> vectorCopy(vector);
    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());

    EXPECT_EQ(4, vectorCopy[0]);
    EXPECT_EQ(3, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(1, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, CopyFromOtherOverflowBehavior)
{
    Vector<int, 7, WTF::CrashOnOverflow> vector = { 4, 3, 2, 1 };
    Vector<int, 7, UnsafeVectorOverflow> vectorCopy = { 0, 0, 0 };

    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(3U, vectorCopy.size());

    vectorCopy = vector;

    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());

    EXPECT_EQ(4, vectorCopy[0]);
    EXPECT_EQ(3, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(1, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, InitializeFromOtherMinCapacity)
{
    Vector<int, 7, WTF::CrashOnOverflow, 1> vector = { 3, 4, 2, 1 };
    Vector<int, 7, WTF::CrashOnOverflow, 50> vectorCopy(vector);
    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());

    EXPECT_EQ(3, vectorCopy[0]);
    EXPECT_EQ(4, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(1, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, CopyFromOtherMinCapacity)
{
    Vector<int, 7, WTF::CrashOnOverflow, 1> vector = { 3, 4, 2, 1 };
    Vector<int, 7, WTF::CrashOnOverflow, 50> vectorCopy;

    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(0U, vectorCopy.size());

    vectorCopy = vector;

    EXPECT_EQ(4U, vector.size());
    EXPECT_EQ(4U, vectorCopy.size());

    EXPECT_EQ(3, vectorCopy[0]);
    EXPECT_EQ(4, vectorCopy[1]);
    EXPECT_EQ(2, vectorCopy[2]);
    EXPECT_EQ(1, vectorCopy[3]);

    EXPECT_TRUE(vector == vectorCopy);
    EXPECT_FALSE(vector != vectorCopy);
}

TEST(WTF_Vector, ConstructorOtherRawPointerTypeAndLength)
{
    const char16_t uchars[] = { 'b', 'a', 'r' };
    Vector<Latin1Character> vector(std::span(uchars, static_cast<size_t>(3)));
    EXPECT_EQ(vector.size(), 3U);
    EXPECT_EQ(vector[0], 'b');
    EXPECT_EQ(vector[1], 'a');
    EXPECT_EQ(vector[2], 'r');
}

TEST(WTF_Vector, ConstructorTakingLengthAndFunctor)
{
    Vector<size_t> vector(5, [](size_t i) { return i; });
    EXPECT_EQ(vector.size(), 5U);
    EXPECT_EQ(vector[0], 0U);
    EXPECT_EQ(vector[1], 1U);
    EXPECT_EQ(vector[2], 2U);
    EXPECT_EQ(vector[3], 3U);
    EXPECT_EQ(vector[4], 4U);
}

TEST(WTF_Vector, AppendList)
{
    Vector<size_t> vector({ 1, 2, 3 });
    EXPECT_EQ(vector.size(), 3U);
    EXPECT_EQ(vector[0], 1U);
    EXPECT_EQ(vector[1], 2U);
    EXPECT_EQ(vector[2], 3U);
    vector.appendList({ 4, 5, 6 });
    EXPECT_EQ(vector.size(), 6U);
    EXPECT_EQ(vector[0], 1U);
    EXPECT_EQ(vector[1], 2U);
    EXPECT_EQ(vector[2], 3U);
    EXPECT_EQ(vector[3], 4U);
    EXPECT_EQ(vector[4], 5U);
    EXPECT_EQ(vector[5], 6U);
}

TEST(WTF_Vector, AppendDefaultConstructedTemporaryMovesFromIt)
{
    Vector<CopyMoveCounter> vector;
    CopyMoveCounter::TestingScope scope;
    vector.append(CopyMoveCounter { });
    EXPECT_EQ(1U, vector.size());
    EXPECT_EQ(1U, CopyMoveCounter::constructionCount);
    EXPECT_EQ(0U, CopyMoveCounter::copyCount);
    EXPECT_EQ(1U, CopyMoveCounter::moveCount);
}

TEST(WTF_Vector, ConstructAndAppendConstructsInPlace)
{
    for (bool reserveCapacity : { false, true }) {
        Vector<CopyMoveCounter> vector;
        if (reserveCapacity)
            vector.reserveInitialCapacity(1);
        CopyMoveCounter::TestingScope scope;
        vector.constructAndAppend();
        EXPECT_EQ(1U, vector.size());
        EXPECT_EQ(1U, CopyMoveCounter::constructionCount);
        EXPECT_EQ(0U, CopyMoveCounter::copyCount);
        EXPECT_EQ(0U, CopyMoveCounter::moveCount);
    }
}

TEST(WTF_Vector, AppendEmptyBracesAppendsOneValueInitializedElement)
{
    Vector<int> ints { 1 };
    ints.append({ });
    EXPECT_EQ(2U, ints.size());
    EXPECT_EQ(0, ints[1]);

    Vector<Vector<int>> vectors;
    vectors.append({ });
    EXPECT_EQ(1U, vectors.size());
    EXPECT_TRUE(vectors[0].isEmpty());

    Vector<CopyMoveCounter> counters;
    CopyMoveCounter::TestingScope scope;
    counters.append({ });
    EXPECT_EQ(1U, counters.size());
    EXPECT_EQ(1U, CopyMoveCounter::constructionCount);
    EXPECT_EQ(1U, CopyMoveCounter::moveCount);
}

TEST(WTF_Vector, ConstructAndAppendVariantAlternativeInPlace)
{
    using CounterVariant = Variant<int, CopyMoveCounter>;
    for (bool reserveCapacity : { false, true }) {
        Vector<CounterVariant> vector;
        if (reserveCapacity)
            vector.reserveInitialCapacity(2);
        CopyMoveCounter::TestingScope scope;
        vector.constructAndAppend(WTF::InPlaceType<CopyMoveCounter>);
        vector.append(WTF::InPlaceType<CopyMoveCounter>);
        EXPECT_EQ(2U, vector.size());
        EXPECT_TRUE(std::holds_alternative<CopyMoveCounter>(vector[0]));
        EXPECT_TRUE(std::holds_alternative<CopyMoveCounter>(vector[1]));
        EXPECT_EQ(2U, CopyMoveCounter::constructionCount);
        EXPECT_EQ(0U, CopyMoveCounter::copyCount);
        EXPECT_EQ(0U, CopyMoveCounter::moveCount);
    }

    // Without an in-place type, the first alternative is constructed.
    Vector<CounterVariant> vector;
    vector.constructAndAppend();
    EXPECT_TRUE(std::holds_alternative<int>(vector[0]));
}

TEST(WTF_Vector, AppendContainerWithMapping)
{
    Vector<size_t> vector({ 1, 2, 3 });
    ListHashSet<std::pair<size_t, size_t>> set;
    set.add({ 2, 2 });
    set.add({ 2, 3 });
    set.add({ 1, 5 });
    vector.appendContainerWithMapping(set, [](auto& pair) {
        return pair.first + pair.second;
    });
    EXPECT_EQ(vector.size(), 6U);
    EXPECT_EQ(vector[0], 1U);
    EXPECT_EQ(vector[1], 2U);
    EXPECT_EQ(vector[2], 3U);
    EXPECT_EQ(vector[3], 4U);
    EXPECT_EQ(vector[4], 5U);
    EXPECT_EQ(vector[5], 6U);
}

TEST(WTF_Vector, Reverse)
{
    Vector<int> intVector;
    intVector.append(10);
    intVector.append(11);
    intVector.append(12);
    intVector.append(13);
    intVector.reverse();

    EXPECT_EQ(13, intVector[0]);
    EXPECT_EQ(12, intVector[1]);
    EXPECT_EQ(11, intVector[2]);
    EXPECT_EQ(10, intVector[3]);

    intVector.append(9);
    intVector.reverse();

    EXPECT_EQ(9, intVector[0]);
    EXPECT_EQ(10, intVector[1]);
    EXPECT_EQ(11, intVector[2]);
    EXPECT_EQ(12, intVector[3]);
    EXPECT_EQ(13, intVector[4]);
}

TEST(WTF_Vector, MoveTo)
{
    Vector<int> intVector { 10, 11, 12, 13, 14 };

    // Move an earlier element to a later index: only the range in between shifts.
    intVector.moveTo(1, 3);
    EXPECT_EQ(10, intVector[0]);
    EXPECT_EQ(12, intVector[1]);
    EXPECT_EQ(13, intVector[2]);
    EXPECT_EQ(11, intVector[3]);
    EXPECT_EQ(14, intVector[4]);

    // Move a later element back to an earlier index.
    intVector.moveTo(3, 0);
    EXPECT_EQ(11, intVector[0]);
    EXPECT_EQ(10, intVector[1]);
    EXPECT_EQ(12, intVector[2]);
    EXPECT_EQ(13, intVector[3]);
    EXPECT_EQ(14, intVector[4]);

    // Moving to the same index is a no-op.
    intVector.moveTo(2, 2);
    EXPECT_EQ(11, intVector[0]);
    EXPECT_EQ(10, intVector[1]);
    EXPECT_EQ(12, intVector[2]);
    EXPECT_EQ(13, intVector[3]);
    EXPECT_EQ(14, intVector[4]);

    // Move first to last and last to first.
    intVector.moveTo(0, 4);
    EXPECT_EQ(10, intVector[0]);
    EXPECT_EQ(12, intVector[1]);
    EXPECT_EQ(13, intVector[2]);
    EXPECT_EQ(14, intVector[3]);
    EXPECT_EQ(11, intVector[4]);

    intVector.moveTo(4, 0);
    EXPECT_EQ(11, intVector[0]);
    EXPECT_EQ(10, intVector[1]);
    EXPECT_EQ(12, intVector[2]);
    EXPECT_EQ(13, intVector[3]);
    EXPECT_EQ(14, intVector[4]);
}

TEST(WTF_Vector, MoveToAdjacent)
{
    Vector<int> intVector { 1, 2, 3 };

    intVector.moveTo(0, 1);
    EXPECT_EQ(2, intVector[0]);
    EXPECT_EQ(1, intVector[1]);
    EXPECT_EQ(3, intVector[2]);

    intVector.moveTo(2, 1);
    EXPECT_EQ(2, intVector[0]);
    EXPECT_EQ(3, intVector[1]);
    EXPECT_EQ(1, intVector[2]);
}

TEST(WTF_Vector, MoveToSamePosition)
{
    Vector<int> intVector { 10, 11, 12 };

    intVector.moveTo(0, 0);
    intVector.moveTo(1, 1);
    intVector.moveTo(2, 2);
    EXPECT_EQ(3U, intVector.size());
    EXPECT_EQ(10, intVector[0]);
    EXPECT_EQ(11, intVector[1]);
    EXPECT_EQ(12, intVector[2]);

    // A single-element vector: the only valid move is a no-op.
    Vector<int> single { 42 };
    single.moveTo(0, 0);
    EXPECT_EQ(1U, single.size());
    EXPECT_EQ(42, single[0]);
}

TEST(WTF_Vector, MoveToInlineCapacity)
{
    Vector<int, 8> intVector { 10, 11, 12, 13, 14 };

    intVector.moveTo(1, 3);
    EXPECT_EQ(10, intVector[0]);
    EXPECT_EQ(12, intVector[1]);
    EXPECT_EQ(13, intVector[2]);
    EXPECT_EQ(11, intVector[3]);
    EXPECT_EQ(14, intVector[4]);

    intVector.moveTo(3, 0);
    EXPECT_EQ(11, intVector[0]);
    EXPECT_EQ(10, intVector[1]);
    EXPECT_EQ(12, intVector[2]);
    EXPECT_EQ(13, intVector[3]);
    EXPECT_EQ(14, intVector[4]);

    intVector.moveTo(2, 2);
    EXPECT_EQ(12, intVector[2]);
}

TEST(WTF_Vector, MoveToMoveOnly)
{
    Vector<MoveOnly> vector;
    for (unsigned i = 0; i < 5; ++i)
        vector.append(MoveOnly(i));

    // Move an earlier element to a later index.
    vector.moveTo(1, 3);
    EXPECT_EQ(0U, vector[0].value());
    EXPECT_EQ(2U, vector[1].value());
    EXPECT_EQ(3U, vector[2].value());
    EXPECT_EQ(1U, vector[3].value());
    EXPECT_EQ(4U, vector[4].value());

    // Move a later element back to an earlier index.
    vector.moveTo(3, 0);
    EXPECT_EQ(1U, vector[0].value());
    EXPECT_EQ(0U, vector[1].value());
    EXPECT_EQ(2U, vector[2].value());
    EXPECT_EQ(3U, vector[3].value());
    EXPECT_EQ(4U, vector[4].value());

    // Same-position move leaves a move-only element untouched.
    vector.moveTo(2, 2);
    EXPECT_EQ(2U, vector[2].value());

    // First to last and last to first.
    vector.moveTo(0, 4);
    EXPECT_EQ(0U, vector[0].value());
    EXPECT_EQ(2U, vector[1].value());
    EXPECT_EQ(3U, vector[2].value());
    EXPECT_EQ(4U, vector[3].value());
    EXPECT_EQ(1U, vector[4].value());

    vector.moveTo(4, 0);
    EXPECT_EQ(1U, vector[0].value());
    EXPECT_EQ(0U, vector[1].value());
    EXPECT_EQ(2U, vector[2].value());
    EXPECT_EQ(3U, vector[3].value());
    EXPECT_EQ(4U, vector[4].value());
}

TEST(WTF_Vector, ReverseIterator)
{
    Vector<int> intVector;
    intVector.append(10);
    intVector.append(11);
    intVector.append(12);
    intVector.append(13);

    Vector<int>::reverse_iterator it = intVector.rbegin();
    Vector<int>::reverse_iterator end = intVector.rend();
    EXPECT_TRUE(end != it);

    EXPECT_EQ(13, *it);
    ++it;
    EXPECT_EQ(12, *it);
    ++it;
    EXPECT_EQ(11, *it);
    ++it;
    EXPECT_EQ(10, *it);
    ++it;

    EXPECT_TRUE(end == it);
}

TEST(WTF_Vector, MoveOnly_UncheckedAppend)
{
    Vector<MoveOnly> vector(ReserveCapacityTag { }, 100);
    for (size_t i = 0; i < 100; ++i) {
        MoveOnly moveOnly(i);
        vector.append(WTF::move(moveOnly));
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, moveOnly.value());
    }

    for (size_t i = 0; i < 100; ++i)
        EXPECT_EQ(i, vector[i].value());
}

TEST(WTF_Vector, AppendIfNotContainsMoveOnly)
{
    Vector<MoveOnly> vector;

    MoveOnly one(1);
    EXPECT_TRUE(vector.appendIfNotContains(WTF::move(one)));
    SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, one.value());

    // A value that is already in the vector is not moved from.
    MoveOnly duplicate(1);
    EXPECT_FALSE(vector.appendIfNotContains(WTF::move(duplicate)));
    SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(1U, duplicate.value());

    EXPECT_TRUE(vector.appendIfNotContains(MoveOnly(2)));
    EXPECT_FALSE(vector.appendIfNotContains(MoveOnly(2)));

    ASSERT_EQ(2U, vector.size());
    EXPECT_EQ(1U, vector[0].value());
    EXPECT_EQ(2U, vector[1].value());
}

TEST(WTF_Vector, AppendIfNotContainsRefPtr)
{
    Vector<RefPtr<StringImpl>> vector;

    // An rvalue is moved in, without taking another ref.
    RefPtr<StringImpl> a = StringImpl::create("a"_span8);
    StringImpl* aImpl = a.get();
    EXPECT_TRUE(vector.appendIfNotContains(WTF::move(a)));
    SUPPRESS_USE_AFTER_MOVE EXPECT_FALSE(a);
    EXPECT_EQ(aImpl, vector[0].get());
    EXPECT_TRUE(vector[0]->hasOneRef());

    // Strings compare by content, so an equal string is not appended or moved from.
    RefPtr<StringImpl> otherA = StringImpl::create("a"_span8);
    EXPECT_FALSE(vector.appendIfNotContains(WTF::move(otherA)));
    SUPPRESS_USE_AFTER_MOVE EXPECT_TRUE(otherA);
    EXPECT_TRUE(otherA->hasOneRef());

    // An lvalue is copied.
    RefPtr<StringImpl> b = StringImpl::create("b"_span8);
    EXPECT_TRUE(vector.appendIfNotContains(b));
    EXPECT_EQ(b.get(), vector[1].get());
    EXPECT_FALSE(b->hasOneRef());

    const RefPtr<StringImpl> c = StringImpl::create("c"_span8);
    EXPECT_TRUE(vector.appendIfNotContains(c));
    EXPECT_EQ(c.get(), vector[2].get());
    EXPECT_FALSE(vector.appendIfNotContains(c));

    EXPECT_EQ(3U, vector.size());
}

TEST(WTF_Vector, MoveOnly_Append)
{
    Vector<MoveOnly> vector;

    for (size_t i = 0; i < 100; ++i) {
        MoveOnly moveOnly(i);
        vector.append(WTF::move(moveOnly));
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, moveOnly.value());
    }

    for (size_t i = 0; i < 100; ++i)
        EXPECT_EQ(i, vector[i].value());

    for (size_t i = 0; i < 16; ++i) {
        Vector<MoveOnly> vector;

        vector.append(i);

        for (size_t j = 0; j < i; ++j)
            vector.append(j);
        vector.append(WTF::move(vector[0]));

        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, vector[0].value());

        for (size_t j = 0; j < i; ++j)
            EXPECT_EQ(j, vector[j + 1].value());
        EXPECT_EQ(i, vector.last().value());
    }
}

TEST(WTF_Vector, MoveOnly_Insert)
{
    Vector<MoveOnly> vector;

    for (size_t i = 0; i < 100; ++i) {
        MoveOnly moveOnly(i);
        vector.insert(0, WTF::move(moveOnly));
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, moveOnly.value());
    }

    EXPECT_EQ(vector.size(), 100U);
    for (size_t i = 0; i < 100; ++i)
        EXPECT_EQ(99 - i, vector[i].value());

    for (size_t i = 0; i < 200; i += 2) {
        MoveOnly moveOnly(1000 + i);
        vector.insert(i, WTF::move(moveOnly));
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, moveOnly.value());
    }

    EXPECT_EQ(200U, vector.size());
    for (size_t i = 0; i < 200; ++i) {
        if (i % 2)
            EXPECT_EQ(99 - i / 2, vector[i].value());
        else
            EXPECT_EQ(1000 + i, vector[i].value());
    }
}

TEST(WTF_Vector, MoveOnly_TakeLast)
{
    Vector<MoveOnly> vector;

    for (size_t i = 0; i < 100; ++i) {
        MoveOnly moveOnly(i);
        vector.append(WTF::move(moveOnly));
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(0U, moveOnly.value());
    }

    EXPECT_EQ(100U, vector.size());
    for (size_t i = 0; i < 100; ++i)
        EXPECT_EQ(99 - i, vector.takeLast().value());

    EXPECT_EQ(0U, vector.size());
}

TEST(WTF_Vector, VectorOfVectorsOfVectorsInlineCapacitySwap)
{
    Vector<Vector<Vector<int, 1>, 1>, 1> a;
    Vector<Vector<Vector<int, 1>, 1>, 1> b;
    Vector<Vector<Vector<int, 1>, 1>, 1> c;

    EXPECT_EQ(0U, a.size());
    EXPECT_EQ(0U, b.size());
    EXPECT_EQ(0U, c.size());

    Vector<int, 1> x;
    x.append(42);

    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);

    Vector<Vector<int, 1>, 1> y;
    y.append(x);

    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(42, y[0][0]);

    a.append(y);

    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(42, y[0][0]);
    EXPECT_EQ(1U, a.size());
    EXPECT_EQ(1U, a[0].size());
    EXPECT_EQ(1U, a[0][0].size());
    EXPECT_EQ(42, a[0][0][0]);

    a.swap(b);

    EXPECT_EQ(0U, a.size());
    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(42, y[0][0]);
    EXPECT_EQ(1U, b.size());
    EXPECT_EQ(1U, b[0].size());
    EXPECT_EQ(1U, b[0][0].size());
    EXPECT_EQ(42, b[0][0][0]);

    b.swap(c);

    EXPECT_EQ(0U, a.size());
    EXPECT_EQ(0U, b.size());
    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(42, y[0][0]);
    EXPECT_EQ(1U, c.size());
    EXPECT_EQ(1U, c[0].size());
    EXPECT_EQ(1U, c[0][0].size());
    EXPECT_EQ(42, c[0][0][0]);

    y[0][0] = 24;

    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(24, y[0][0]);

    a.append(y);

    EXPECT_EQ(1U, x.size());
    EXPECT_EQ(42, x[0]);
    EXPECT_EQ(1U, y.size());
    EXPECT_EQ(1U, y[0].size());
    EXPECT_EQ(24, y[0][0]);
    EXPECT_EQ(1U, a.size());
    EXPECT_EQ(1U, a[0].size());
    EXPECT_EQ(1U, a[0][0].size());
    EXPECT_EQ(24, a[0][0][0]);
    EXPECT_EQ(1U, c.size());
    EXPECT_EQ(1U, c[0].size());
    EXPECT_EQ(1U, c[0][0].size());
    EXPECT_EQ(42, c[0][0][0]);
    EXPECT_EQ(0U, b.size());
}

TEST(WTF_Vector, RemoveFirst)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeFirst(1));
    EXPECT_FALSE(v.removeFirst(-1));
    EXPECT_TRUE(v.isEmpty());

    v.fill(2, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_FALSE(v.removeFirst(1));
    EXPECT_EQ(10U, v.size());
    v.clear();

    v.fill(1, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_TRUE(v.removeFirst(1));
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 1, 1, 1, 1, 1, 1}));
    EXPECT_EQ(9U, v.size());
    EXPECT_FALSE(v.removeFirst(2));
    EXPECT_EQ(9U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 1, 1, 1, 1, 1, 1}));

    unsigned removed = 0;
    while (v.removeFirst(1))
        ++removed;
    EXPECT_EQ(9U, removed);
    EXPECT_TRUE(v.isEmpty());

    v.resize(1);
    EXPECT_EQ(1U, v.size());
    EXPECT_TRUE(v.removeFirst(1));
    EXPECT_EQ(0U, v.size());
    EXPECT_TRUE(v.isEmpty());
}

TEST(WTF_Vector, RemoveLast)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeLast(1));
    EXPECT_FALSE(v.removeLast(-1));
    EXPECT_TRUE(v.isEmpty());

    v.fill(2, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_FALSE(v.removeLast(1));
    EXPECT_EQ(10U, v.size());
    v.clear();

    v.fill(1, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_TRUE(v.removeLast(1));
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 1, 1, 1, 1, 1, 1}));
    EXPECT_EQ(9U, v.size());
    EXPECT_FALSE(v.removeLast(2));
    EXPECT_EQ(9U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 1, 1, 1, 1, 1, 1}));

    unsigned removed = 0;
    while (v.removeLast(1))
        ++removed;
    EXPECT_EQ(9U, removed);
    EXPECT_TRUE(v.isEmpty());

    v.resize(1);
    EXPECT_EQ(1U, v.size());
    EXPECT_TRUE(v.removeLast(1));
    EXPECT_EQ(0U, v.size());
    EXPECT_TRUE(v.isEmpty());
}

TEST(WTF_Vector, RemoveAll)
{
    // Using a memcpy-able type.
    static_assert(VectorTraits<int>::canMoveWithMemcpy, "Should use a memcpy-able type");
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeAll(1));
    EXPECT_FALSE(v.removeAll(-1));
    EXPECT_TRUE(v.isEmpty());

    v.fill(1, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_EQ(10U, v.removeAll(1));
    EXPECT_TRUE(v.isEmpty());

    v.fill(2, 10);
    EXPECT_EQ(10U, v.size());
    EXPECT_EQ(0U, v.removeAll(1));
    EXPECT_EQ(10U, v.size());

    v = {1, 2, 1, 2, 1, 2, 2, 1, 1, 1};
    EXPECT_EQ(10U, v.size());
    EXPECT_EQ(6U, v.removeAll(1));
    EXPECT_EQ(4U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 2, 2, 2}));
    EXPECT_TRUE(v.find(1) == notFound);
    EXPECT_EQ(4U, v.removeAll(2));
    EXPECT_TRUE(v.isEmpty());

    v = {3, 1, 2, 1, 2, 1, 2, 2, 1, 1, 1, 3};
    EXPECT_EQ(12U, v.size());
    EXPECT_EQ(6U, v.removeAll(1));
    EXPECT_EQ(6U, v.size());
    EXPECT_TRUE(v.find(1) == notFound);
    EXPECT_TRUE(v == Vector<int>({3, 2, 2, 2, 2, 3}));

    EXPECT_EQ(4U, v.removeAll(2));
    EXPECT_EQ(2U, v.size());
    EXPECT_TRUE(v.find(2) == notFound);
    EXPECT_TRUE(v == Vector<int>({3, 3}));

    EXPECT_EQ(2U, v.removeAll(3));
    EXPECT_TRUE(v.isEmpty());

    v = {1, 1, 1, 3, 2, 4, 2, 2, 2, 4, 4, 3};
    EXPECT_EQ(12U, v.size());
    EXPECT_EQ(3U, v.removeAll(1));
    EXPECT_EQ(9U, v.size());
    EXPECT_TRUE(v.find(1) == notFound);
    EXPECT_TRUE(v == Vector<int>({3, 2, 4, 2, 2, 2, 4, 4, 3}));

    // Using a non memcpy-able type.
    static_assert(!VectorTraits<ASCIICString>::canMoveWithMemcpy, "Should use a non memcpy-able type");
    Vector<ASCIICString> vExpected;
    Vector<ASCIICString> v2;
    EXPECT_TRUE(v2.isEmpty());
    EXPECT_FALSE(v2.removeAll("1"_s));
    EXPECT_TRUE(v2.isEmpty());

    v2.fill("1"_s, 10);
    EXPECT_EQ(10U, v2.size());
    EXPECT_EQ(10U, v2.removeAll("1"_s));
    EXPECT_TRUE(v2.isEmpty());

    v2.fill("2"_s, 10);
    EXPECT_EQ(10U, v2.size());
    EXPECT_EQ(0U, v2.removeAll("1"_s));
    EXPECT_EQ(10U, v2.size());

    v2 = { "1"_s, "2"_s, "1"_s, "2"_s, "1"_s, "2"_s, "2"_s, "1"_s, "1"_s, "1"_s };
    EXPECT_EQ(10U, v2.size());
    EXPECT_EQ(6U, v2.removeAll("1"_s));
    EXPECT_EQ(4U, v2.size());
    EXPECT_TRUE(v2.find("1"_s) == notFound);
    EXPECT_EQ(4U, v2.removeAll("2"_s));
    EXPECT_TRUE(v2.isEmpty());

    v2 = { "3"_s, "1"_s, "2"_s, "1"_s, "2"_s, "1"_s, "2"_s, "2"_s, "1"_s, "1"_s, "1"_s, "3"_s };
    EXPECT_EQ(12U, v2.size());
    EXPECT_EQ(6U, v2.removeAll("1"_s));
    EXPECT_EQ(6U, v2.size());
    EXPECT_TRUE(v2.find("1"_s) == notFound);
    vExpected = { "3"_s, "2"_s, "2"_s, "2"_s, "2"_s, "3"_s };
    EXPECT_TRUE(v2 == vExpected);

    EXPECT_EQ(4U, v2.removeAll("2"_s));
    EXPECT_EQ(2U, v2.size());
    EXPECT_TRUE(v2.find("2"_s) == notFound);
    vExpected = { "3"_s, "3"_s };
    EXPECT_TRUE(v2 == vExpected);

    EXPECT_EQ(2U, v2.removeAll("3"_s));
    EXPECT_TRUE(v2.isEmpty());

    v2 = { "1"_s, "1"_s, "1"_s, "3"_s, "2"_s, "4"_s, "2"_s, "2"_s, "2"_s, "4"_s, "4"_s, "3"_s };
    EXPECT_EQ(12U, v2.size());
    EXPECT_EQ(3U, v2.removeAll("1"_s));
    EXPECT_EQ(9U, v2.size());
    EXPECT_TRUE(v2.find("1"_s) == notFound);
    vExpected = { "3"_s, "2"_s, "4"_s, "2"_s, "2"_s, "2"_s, "4"_s, "4"_s, "3"_s };
    EXPECT_TRUE(v2 == vExpected);
}

TEST(WTF_Vector, ClearContainsAndFind)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    v.clear();
    EXPECT_TRUE(v.isEmpty());

    v = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    EXPECT_EQ(10U, v.size());
    EXPECT_FALSE(v.contains(1));
    EXPECT_EQ(notFound, v.find(1));
    v.clear();
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.contains(1));
    EXPECT_EQ(notFound, v.find(1));

    v = { 3, 1, 2, 1, 1, 4, 2, 2, 1, 1, 3, 5 };
    EXPECT_EQ(12U, v.size());
    EXPECT_TRUE(v.contains(3));
    EXPECT_TRUE(v.contains(4));
    EXPECT_TRUE(v.contains(5));
    EXPECT_FALSE(v.contains(6));
    EXPECT_EQ(0U, v.find(3));
    EXPECT_EQ(5U, v.find(4));
    EXPECT_EQ(11U, v.find(5));
    EXPECT_EQ(notFound, v.find(6));
    EXPECT_TRUE(v == Vector<int>({ 3, 1, 2, 1, 1, 4, 2, 2, 1, 1, 3, 5 }));
    v.clear();
    EXPECT_EQ(0U, v.size());
    EXPECT_FALSE(v.contains(3));
    EXPECT_FALSE(v.contains(4));
    EXPECT_FALSE(v.contains(5));
    EXPECT_FALSE(v.contains(6));
    EXPECT_EQ(notFound, v.find(3));
    EXPECT_EQ(notFound, v.find(4));
    EXPECT_EQ(notFound, v.find(5));
    EXPECT_EQ(notFound, v.find(6));
    EXPECT_TRUE(v == Vector<int>({ }));
}

TEST(WTF_Vector, FindIf)
{
    Vector<int> v;
    EXPECT_TRUE(v.findIf([](int) { return false; }) == notFound);
    EXPECT_TRUE(v.findIf([](int) { return true; }) == notFound);

    v = {3, 1, 2, 1, 2, 1, 2, 2, 1, 1, 1, 3};
    EXPECT_TRUE(v.findIf([](int value) { return value > 3; }) == notFound);
    EXPECT_TRUE(v.findIf([](int) { return false; }) == notFound);
    EXPECT_EQ(0U, v.findIf([](int) { return true; }));
    EXPECT_EQ(0U, v.findIf([](int value) { return value <= 3; }));
    EXPECT_EQ(1U, v.findIf([](int value) { return value < 3; }));
    EXPECT_EQ(2U, v.findIf([](int value) { return value == 2; }));
}

TEST(WTF_Vector, RemoveFirstMatching)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeFirstMatching([] (int value) { return value > 0; }));
    EXPECT_FALSE(v.removeFirstMatching([] (int) { return true; }));
    EXPECT_FALSE(v.removeFirstMatching([] (int) { return false; }));

    v = {3, 1, 2, 1, 2, 1, 2, 2, 1, 1, 1, 3};
    EXPECT_EQ(12U, v.size());
    EXPECT_FALSE(v.removeFirstMatching([] (int) { return false; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_FALSE(v.removeFirstMatching([] (int value) { return value < 0; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_TRUE(v.removeFirstMatching([] (int value) { return value < 3; }));
    EXPECT_EQ(11U, v.size());
    EXPECT_TRUE(v == Vector<int>({3, 2, 1, 2, 1, 2, 2, 1, 1, 1, 3}));
    EXPECT_TRUE(v.removeFirstMatching([] (int value) { return value > 2; }));
    EXPECT_EQ(10U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 1, 2, 1, 2, 2, 1, 1, 1, 3}));
    EXPECT_TRUE(v.removeFirstMatching([] (int value) { return value > 2; }));
    EXPECT_EQ(9U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 1, 2, 1, 2, 2, 1, 1, 1}));
    EXPECT_TRUE(v.removeFirstMatching([] (int value) { return value == 1; }, 1));
    EXPECT_EQ(8U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 2, 1, 2, 2, 1, 1, 1}));
    EXPECT_TRUE(v.removeFirstMatching([] (int value) { return value == 1; }, 3));
    EXPECT_EQ(7U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 2, 1, 2, 2, 1, 1}));
    EXPECT_FALSE(v.removeFirstMatching([] (int value) { return value == 1; }, 7));
    EXPECT_EQ(7U, v.size());
    EXPECT_FALSE(v.removeFirstMatching([] (int value) { return value == 1; }, 10));
    EXPECT_EQ(7U, v.size());
}

TEST(WTF_Vector, RemoveLastMatching)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeLastMatching([] (int value) { return value > 0; }));
    EXPECT_FALSE(v.removeLastMatching([] (int) { return true; }));
    EXPECT_FALSE(v.removeLastMatching([] (int) { return false; }));

    v = {3, 1, 1, 1, 2, 2, 1, 2, 1, 2, 1, 3};
    EXPECT_EQ(12U, v.size());
    EXPECT_FALSE(v.removeLastMatching([] (int) { return false; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_FALSE(v.removeLastMatching([] (int value) { return value < 0; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_TRUE(v.removeLastMatching([] (int value) { return value < 3; }));
    EXPECT_EQ(11U, v.size());
    EXPECT_TRUE(v == Vector<int>({3, 1, 1, 1, 2, 2, 1, 2, 1, 2, 3}));
    EXPECT_TRUE(v.removeLastMatching([] (int value) { return value > 2; }));
    EXPECT_EQ(10U, v.size());
    EXPECT_TRUE(v == Vector<int>({3, 1, 1, 1, 2, 2, 1, 2, 1, 2}));
    EXPECT_TRUE(v.removeLastMatching([] (int value) { return value > 2; }, 10));
    EXPECT_EQ(9U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 2, 2, 1, 2, 1, 2}));
    EXPECT_TRUE(v.removeLastMatching([] (int value) { return value == 1; }, 7));
    EXPECT_EQ(8U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 1, 1, 2, 2, 1, 2, 2}));
    EXPECT_TRUE(v.removeLastMatching([] (int value) { return value == 1; }, 4));
    EXPECT_EQ(7U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 1, 2, 2, 1, 2, 2}));
    EXPECT_FALSE(v.removeLastMatching([] (int value) { return value == 2; }, 1));
    EXPECT_EQ(7U, v.size());
}

TEST(WTF_Vector, RemoveAllMatching)
{
    Vector<int> v;
    EXPECT_TRUE(v.isEmpty());
    EXPECT_FALSE(v.removeAllMatching([] (int value) { return value > 0; }));
    EXPECT_FALSE(v.removeAllMatching([] (int) { return true; }));
    EXPECT_FALSE(v.removeAllMatching([] (int) { return false; }));

    v = {3, 1, 2, 1, 2, 1, 2, 2, 1, 1, 1, 3};
    EXPECT_EQ(12U, v.size());
    EXPECT_EQ(0U, v.removeAllMatching([] (int) { return false; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_EQ(0U, v.removeAllMatching([] (int value) { return value < 0; }));
    EXPECT_EQ(12U, v.size());
    EXPECT_EQ(12U, v.removeAllMatching([] (int value) { return value > 0; }));
    EXPECT_TRUE(v.isEmpty());

    v = {3, 1, 2, 1, 2, 1, 3, 2, 2, 1, 1, 1, 3};
    EXPECT_EQ(13U, v.size());
    EXPECT_EQ(3U, v.removeAllMatching([] (int value) { return value > 2; }));
    EXPECT_EQ(10U, v.size());
    EXPECT_TRUE(v == Vector<int>({1, 2, 1, 2, 1, 2, 2, 1, 1, 1}));
    EXPECT_EQ(6U, v.removeAllMatching([] (int value) { return value != 2; }));
    EXPECT_EQ(4U, v.size());
    EXPECT_TRUE(v == Vector<int>({2, 2, 2, 2}));
    EXPECT_EQ(4U, v.removeAllMatching([] (int value) { return value == 2; }));
    EXPECT_TRUE(v.isEmpty());

    v = {3, 1, 2, 1, 2, 1, 3, 2, 2, 1, 1, 1, 3};
    EXPECT_EQ(13U, v.size());
    EXPECT_EQ(0U, v.removeAllMatching([] (int value) { return value > 0; }, 13));
    EXPECT_EQ(13U, v.size());
    EXPECT_EQ(0U, v.removeAllMatching([] (int value) { return value > 0; }, 20));
    EXPECT_EQ(13U, v.size());
    EXPECT_EQ(5U, v.removeAllMatching([] (int value) { return value > 1; }, 3));
    EXPECT_EQ(8U, v.size());
    EXPECT_TRUE(v == Vector<int>({3, 1, 2, 1, 1, 1, 1, 1}));
    EXPECT_EQ(8U, v.removeAllMatching([] (int value) { return value > 0; }, 0));
    EXPECT_EQ(0U, v.size());
}

static int multiplyByTwo(int value)
{
    return 2 * value;
}

TEST(WTF_Vector, MapStaticFunction)
{
    Vector<int> vector { 2, 3, 4 };

    auto mapped = WTF::map(vector, multiplyByTwo);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(4, mapped[0]);
    EXPECT_EQ(6, mapped[1]);
    EXPECT_EQ(8, mapped[2]);
}

static MoveOnly multiplyByTwoMoveOnly(const MoveOnly& value)
{
    return MoveOnly(2 * value.value());
}

TEST(WTF_Vector, MapStaticFunctionMoveOnly)
{
    Vector<MoveOnly> vector(ReserveCapacityTag { }, 3);
    for (unsigned i = 0; i < 3; ++i)
        vector.append(MoveOnly { i });

    auto mapped = WTF::map(vector, multiplyByTwoMoveOnly);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(0U, mapped[0].value());
    EXPECT_EQ(2U, mapped[1].value());
    EXPECT_EQ(4U, mapped[2].value());
}

TEST(WTF_Vector, MapLambda)
{
    Vector<int> vector { 2, 3, 4 };

    int counter = 0;
    auto mapped = WTF::map(vector, [&] (int item) {
        counter += 2;
        return counter <= item;
    });

    EXPECT_EQ(3U, mapped.size());
    EXPECT_TRUE(mapped[0]);
    EXPECT_FALSE(mapped[1]);
    EXPECT_FALSE(mapped[2]);
}

TEST(WTF_Vector, MapLambdaMove)
{
    Vector<MoveOnly> vector(ReserveCapacityTag { }, 3);
    for (unsigned i = 0; i < 3; ++i)
        vector.append(MoveOnly { i });


    unsigned counter = 0;
    auto mapped = WTF::map(WTF::move(vector), [&] (MoveOnly&& item) {
        item = item.value() + ++counter;
        return WTF::move(item);
    });

    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(1U, mapped[0].value());
    EXPECT_EQ(3U, mapped[1].value());
    EXPECT_EQ(5U, mapped[2].value());
}

TEST(WTF_Vector, MapFromHashMap)
{
    HashMap<String, String> map;
    map.set("k1"_s, "v1"_s);
    map.set("k2"_s, "v2"_s);
    map.set("k3"_s, "v3"_s);

    auto mapped = WTF::map(map, [&] (KeyValuePair<String, String>& pair) -> String {
        return pair.value;
    });
    std::ranges::sort(mapped, WTF::codePointCompareLessThan);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_TRUE(mapped[0] == "v1"_s);
    EXPECT_TRUE(mapped[1] == "v2"_s);
    EXPECT_TRUE(mapped[2] == "v3"_s);

    mapped = WTF::map(map, [&] (const auto& pair) -> String {
        return pair.key;
    });
    std::ranges::sort(mapped, WTF::codePointCompareLessThan);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_TRUE(mapped[0] == "k1"_s);
    EXPECT_TRUE(mapped[1] == "k2"_s);
    EXPECT_TRUE(mapped[2] == "k3"_s);

    mapped = WTF::map(WTF::move(map), [&] (KeyValuePair<String, String>&& pair) -> String {
        return WTF::move(pair.value);
    });
    std::ranges::sort(mapped, WTF::codePointCompareLessThan);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_TRUE(mapped[0] == "v1"_s);
    EXPECT_TRUE(mapped[1] == "v2"_s);
    EXPECT_TRUE(mapped[2] == "v3"_s);

    EXPECT_TRUE(map.contains("k1"_s));
    EXPECT_TRUE(map.contains("k2"_s));
    EXPECT_TRUE(map.contains("k3"_s));

    EXPECT_TRUE(map.get("k1"_s).isNull());
    EXPECT_TRUE(map.get("k2"_s).isNull());
    EXPECT_TRUE(map.get("k3"_s).isNull());

}

TEST(WTF_Vector, MapFromConstSource)
{
    const Vector<int> vector { 1, 2, 3 };
    auto pointers = WTF::map(vector, [](auto& item) {
        return &item;
    });
    static_assert(std::same_as<decltype(pointers), Vector<const int*>>);
    EXPECT_EQ(3U, pointers.size());
    EXPECT_EQ(&vector[0], pointers[0]);
    EXPECT_EQ(&vector[1], pointers[1]);
    EXPECT_EQ(&vector[2], pointers[2]);

    HashMap<int, int> map { { 1, 10 }, { 2, 20 } };
    auto keyPointers = WTF::map(std::as_const(map).keys(), [](auto&& key) {
        return &key;
    });
    static_assert(std::same_as<decltype(keyPointers), Vector<const int*>>);
    EXPECT_EQ(2U, keyPointers.size());

    auto valuePointers = WTF::map(map.values(), [](auto&& value) {
        return &value;
    });
    static_assert(std::same_as<decltype(valuePointers), Vector<int*>>);
    for (auto* value : valuePointers)
        *value += 1;
    EXPECT_EQ(11, map.get(1));
    EXPECT_EQ(21, map.get(2));
}

TEST(WTF_Vector, CompactMapFromConstSource)
{
    const Vector<int> vector { 1, 2, 3, 4 };
    auto evenPointers = WTF::compactMap(vector, [](auto& item) {
        return item % 2 ? std::nullopt : std::optional { &item };
    });
    static_assert(std::same_as<decltype(evenPointers), Vector<const int*>>);
    EXPECT_EQ(2U, evenPointers.size());
    EXPECT_EQ(&vector[1], evenPointers[0]);
    EXPECT_EQ(&vector[3], evenPointers[1]);

    HashMap<int, int> map { { 1, 10 }, { 2, 21 } };
    auto evenValues = WTF::compactMap(std::as_const(map).values(), [](auto& value) {
        return value % 2 ? std::nullopt : std::optional { value };
    });
    EXPECT_EQ(Vector<int>({ 10 }), evenValues);
}

TEST(WTF_Vector, FlatMapFromConstSource)
{
    const Vector<Vector<int>> vector {
        { 1, 2 },
        { 3 },
    };
    auto pointers = WTF::flatMap(vector, [](auto& inner) {
        return WTF::map(inner, [](auto& item) {
            return &item;
        });
    });
    static_assert(std::same_as<decltype(pointers), Vector<const int*>>);
    EXPECT_EQ(3U, pointers.size());
    EXPECT_EQ(&vector[0][0], pointers[0]);
    EXPECT_EQ(&vector[0][1], pointers[1]);
    EXPECT_EQ(&vector[1][0], pointers[2]);

    HashMap<int, Vector<int>> map { { 1, { 1, 2 } } };
    auto flattened = WTF::flatMap(std::as_const(map).values(), [](auto& inner) {
        return inner;
    });
    EXPECT_EQ(Vector<int>({ 1, 2 }), flattened);
}

std::optional<int> evenMultipliedByFive(int input)
{
    if (input % 2)
        return std::nullopt;
    return input * 5;
}

TEST(WTF_Vector, CompactMapStaticFunctionReturnOptional)
{
    Vector<int> vector { 1, 2, 3, 4 };

    static_assert(std::is_same<decltype(WTF::compactMap(vector, evenMultipliedByFive)), typename WTF::Vector<int>>::value,
        "WTF::compactMap returns Vector<Ref<>> when the mapped function returns std::optional<>");
    auto mapped = WTF::compactMap(vector, evenMultipliedByFive);

    EXPECT_EQ(2U, mapped.size());
    EXPECT_EQ(10, mapped[0]);
    EXPECT_EQ(20, mapped[1]);
}

struct RefCountedObject : public RefCounted<RefCountedObject> {
public:
    static Ref<RefCountedObject> create(int value) { return adoptRef(*new RefCountedObject(value)); }

    void ref() const
    {
        RefCounted<RefCountedObject>::ref();
        ++s_totalRefCount;
    }

    int value { 0 };

    static unsigned s_totalRefCount;

private:
    RefCountedObject(int value)
        : value(value)
    { }
};

unsigned RefCountedObject::s_totalRefCount = 0;

RefPtr<RefCountedObject> createRefCountedForOdd(int input)
{
    if (input % 2)
        return RefCountedObject::create(input);
    return nullptr;
}

TEST(WTF_Vector, CompactMapStaticFunctionReturnRefPtr)
{
    Vector<int> vector { 1, 2, 3, 4 };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(vector, createRefCountedForOdd)), typename WTF::Vector<Ref<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<int> when the mapped function returns std::optional<int>");
    auto mapped = WTF::compactMap(vector, createRefCountedForOdd);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(2U, mapped.size());
    EXPECT_EQ(1, mapped[0]->value);
    EXPECT_EQ(3, mapped[1]->value);
}

std::optional<Ref<RefCountedObject>> createRefCountedForEven(int input)
{
    if (input % 2)
        return std::nullopt;
    return RefCountedObject::create(input);
}

TEST(WTF_Vector, CompactMapStaticFunctionReturnOptionalRef)
{
    Vector<int> vector { 1, 2, 3, 4 };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(vector, createRefCountedForEven)), typename WTF::Vector<Ref<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<Ref<>> when the mapped function returns RefPtr<>");
    auto mapped = WTF::compactMap(vector, createRefCountedForEven);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(2U, mapped.size());
    EXPECT_EQ(2, mapped[0]->value);
    EXPECT_EQ(4, mapped[1]->value);
}

std::optional<RefPtr<RefCountedObject>> createRefCountedWhenDivisibleByThree(int input)
{
    if (input % 3)
        return std::nullopt;
    if (input % 2)
        return RefPtr<RefCountedObject>();
    return RefPtr<RefCountedObject>(RefCountedObject::create(input));
}

TEST(WTF_Vector, CompactMapStaticFunctionReturnOptionalRefPtr)
{
    Vector<int> vector { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(vector, createRefCountedWhenDivisibleByThree)), typename WTF::Vector<RefPtr<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<RefPtr<>> when the mapped function returns std::optional<RefPtr<>>");
    auto mapped = WTF::compactMap(vector, createRefCountedWhenDivisibleByThree);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(nullptr, mapped[0]);
    EXPECT_EQ(6, mapped[1]->value);
    EXPECT_EQ(nullptr, mapped[2]);
}

TEST(WTF_Vector, CompactMapLambdaReturnOptional)
{
    Vector<String> vector { "a"_s, "b"_s, "hello"_s, "ciao"_s, "world"_s, "webkit"_s };

    auto function = [](const String& value) -> std::optional<String> {
        if (value.length() < 5)
            return std::nullopt;
        return value.convertToASCIIUppercase();
    };
    static_assert(std::is_same<decltype(WTF::compactMap(vector, function)), typename WTF::Vector<String>>::value,
        "WTF::compactMap returns Vector<String> when the mapped function returns std::optional<String>");
    auto mapped = WTF::compactMap(vector, function);

    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ("HELLO"_s, mapped[0]);
    EXPECT_EQ("WORLD"_s, mapped[1]);
    EXPECT_EQ("WEBKIT"_s, mapped[2]);
}

class CountedObject {
public:
    explicit CountedObject(int value)
        : m_value(value)
    { ++s_count; }

    CountedObject(const CountedObject& other)
        : m_value(other.m_value)
    { ++s_count; }

    CountedObject(CountedObject&& other)
        : m_value(other.m_value)
    { }

    int value() const { return m_value; }

    static unsigned& count() { return s_count; }

private:
    int m_value;

    static unsigned s_count;
};

unsigned CountedObject::s_count = 0;

TEST(WTF_Vector, CompactMapLambdaCopyVectorReturnOptionalCountedObject)
{
    Vector<CountedObject> vector { CountedObject(1), CountedObject(2), CountedObject(3), CountedObject(4) };

    CountedObject::count() = 0;

    auto function = [](const CountedObject& object) -> std::optional<CountedObject> {
        if (object.value() % 2)
            return object;
        return std::nullopt;
    };

    static_assert(std::is_same<decltype(WTF::compactMap(vector, function)), typename WTF::Vector<CountedObject>>::value,
        "WTF::compactMap returns Vector<CountedObject> when the lambda returns std::optional<CountedObject>");
    auto mapped = WTF::compactMap(vector, function);

    EXPECT_EQ(2U, CountedObject::count());

    EXPECT_EQ(2U, mapped.size());
    EXPECT_EQ(1, mapped[0].value());
    EXPECT_EQ(3, mapped[1].value());
}

TEST(WTF_Vector, CompactMapLambdaMoveVectorReturnOptionalCountedObject)
{
    Vector<CountedObject> vector { CountedObject(1), CountedObject(2), CountedObject(3), CountedObject(4) };

    CountedObject::count() = 0;

    auto function = [](CountedObject&& object) -> std::optional<CountedObject> {
        if (object.value() % 2)
            return WTF::move(object);
        return std::nullopt;
    };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(WTF::move(vector), function)), typename WTF::Vector<CountedObject>>::value,
        "WTF::compactMap returns Vector<CountedObject> when the lambda returns std::optional<CountedObject>");
    auto mapped = WTF::compactMap(WTF::move(vector), function);

    EXPECT_EQ(0U, CountedObject::count());

    EXPECT_EQ(2U, mapped.size());
    EXPECT_EQ(1, mapped[0].value());
    EXPECT_EQ(3, mapped[1].value());
}

TEST(WTF_Vector, CompactMapLambdaReturnRefPtr)
{
    Vector<int> vector { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };

    auto function = [](int value) -> RefPtr<RefCountedObject> {
        if (value % 3)
            return nullptr;
        return RefCountedObject::create(value);
    };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(vector, function)), typename WTF::Vector<Ref<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<Ref<RefCountedObject>> when the lambda returns RefPtr<RefCountedObject>");
    auto mapped = WTF::compactMap(vector, function);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(3, mapped[0]->value);
    EXPECT_EQ(6, mapped[1]->value);
    EXPECT_EQ(9, mapped[2]->value);
}

TEST(WTF_Vector, CompactMapLambdaReturnRefPtrFromMovedRef)
{
    Vector<int> vector { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };

    auto countedObjects = WTF::map(vector, [](int value) -> Ref<RefCountedObject> {
        return RefCountedObject::create(value);
    });

    auto function = [](Ref<RefCountedObject>&& object) -> RefPtr<RefCountedObject> {
        if (object->value % 3)
            return nullptr;
        return WTF::move(object);
    };

    RefCountedObject::s_totalRefCount = 0;
    static_assert(std::is_same<decltype(WTF::compactMap(WTF::move(countedObjects), function)), typename WTF::Vector<Ref<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<Ref<RefCountedObject>> when the lambda returns RefPtr<RefCountedObject>");
    auto mapped = WTF::compactMap(WTF::move(countedObjects), function);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(3U, mapped.size());
    EXPECT_EQ(3, mapped[0]->value);
    EXPECT_EQ(6, mapped[1]->value);
    EXPECT_EQ(9, mapped[2]->value);
}

TEST(WTF_Vector, CompactMapLambdaReturnOptionalRefPtr)
{
    Vector<int> vector { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };

    RefCountedObject::s_totalRefCount = 0;

    auto function = [&](int value) -> std::optional<RefPtr<RefCountedObject>> {
        if (!(value % 2))
            return std::nullopt;
        if (!(value % 3))
            return RefPtr<RefCountedObject>();
        return RefPtr<RefCountedObject>(RefCountedObject::create(value));
    };

    static_assert(std::is_same<decltype(WTF::compactMap(vector, function)), typename WTF::Vector<RefPtr<RefCountedObject>>>::value,
        "WTF::compactMap returns Vector<RefPtr<RefCountedObject>> when the lambda returns std::optional<RefPtr<RefCountedObject>>");
    Vector<RefPtr<RefCountedObject>> mapped = WTF::compactMap(vector, function);

    EXPECT_EQ(0U, RefCountedObject::s_totalRefCount);
    EXPECT_EQ(5U, mapped.size());
    EXPECT_EQ(1, mapped[0]->value);
    EXPECT_EQ(nullptr, mapped[1]);
    EXPECT_EQ(5, mapped[2]->value);
    EXPECT_EQ(7, mapped[3]->value);
    EXPECT_EQ(nullptr, mapped[4]);
}

struct CopyCountingObject {
    constexpr CopyCountingObject(int identifier)
        : identifier { identifier }
    {
    }

    CopyCountingObject(const CopyCountingObject& other)
        : identifier { other.identifier }
    {
        ++copyCount;
    }
    CopyCountingObject(CopyCountingObject&& other)
        : identifier { other.identifier }
    {
    }
    CopyCountingObject& operator=(const CopyCountingObject& other)
    {
        identifier = other.identifier;
        ++copyCount;
        return *this;
    }
    CopyCountingObject& operator=(CopyCountingObject&& other)
    {
        identifier = other.identifier;
        return *this;
    }

    int identifier { 0 };
    static int copyCount;
};

constexpr bool operator==(const CopyCountingObject& a, int b) { return a.identifier == b; }
constexpr bool operator==(int a, const CopyCountingObject& b) { return a == b.identifier; }

int CopyCountingObject::copyCount;

TEST(WTF_Vector, MapMinimalCopy)
{
    std::array<CopyCountingObject, 5> array { 1, 2, 3, 4, 5 };
    Vector<CopyCountingObject> vector { 1, 2, 3, 4, 5 };

    CopyCountingObject::copyCount = 0;
    auto allCopiedFromVector = vector.map([](const auto& object) -> CopyCountingObject {
        return object;
    });
    EXPECT_EQ(5U, allCopiedFromVector.size());
    EXPECT_EQ(1, allCopiedFromVector[0]);
    EXPECT_EQ(2, allCopiedFromVector[1]);
    EXPECT_EQ(3, allCopiedFromVector[2]);
    EXPECT_EQ(4, allCopiedFromVector[3]);
    EXPECT_EQ(5, allCopiedFromVector[4]);
    EXPECT_EQ(5, CopyCountingObject::copyCount);

    CopyCountingObject::copyCount = 0;
    auto allCopied = WTF::map(array, [](const auto& object) -> CopyCountingObject {
        return object;
    });
    EXPECT_EQ(5U, allCopied.size());
    EXPECT_EQ(1, allCopied[0]);
    EXPECT_EQ(2, allCopied[1]);
    EXPECT_EQ(3, allCopied[2]);
    EXPECT_EQ(4, allCopied[3]);
    EXPECT_EQ(5, allCopied[4]);
    EXPECT_EQ(5, CopyCountingObject::copyCount);

    CopyCountingObject::copyCount = 0;
    auto allMoved = WTF::map(WTF::move(array), [](CopyCountingObject&& object) -> CopyCountingObject {
        return WTF::move(object);
    });
    EXPECT_EQ(5U, allMoved.size());
    EXPECT_EQ(1, allMoved[0]);
    EXPECT_EQ(2, allMoved[1]);
    EXPECT_EQ(3, allMoved[2]);
    EXPECT_EQ(4, allMoved[3]);
    EXPECT_EQ(5, allMoved[4]);
    EXPECT_EQ(0, CopyCountingObject::copyCount);

    CopyCountingObject::copyCount = 0;
    auto evensCopied = WTF::compactMap(array, [](const auto& object) -> std::optional<CopyCountingObject> {
        if (object.identifier % 2)
            return std::nullopt;
        return object;
    });
    EXPECT_EQ(2U, evensCopied.size());
    EXPECT_EQ(2, evensCopied[0]);
    EXPECT_EQ(4, evensCopied[1]);
    EXPECT_EQ(2, CopyCountingObject::copyCount);

    CopyCountingObject::copyCount = 0;
    auto evensMoved = WTF::compactMap(WTF::move(array), [](auto&& object) -> std::optional<CopyCountingObject> {
        if (object.identifier % 2)
            return std::nullopt;
        return WTF::move(object);
    });
    EXPECT_EQ(2U, evensMoved.size());
    EXPECT_EQ(2, evensMoved[0]);
    EXPECT_EQ(4, evensMoved[1]);
    EXPECT_EQ(0, CopyCountingObject::copyCount);
}

TEST(WTF_Vector, CopyToVector)
{
    HashSet<int> intSet { 1, 2, 3 };

    auto vector = copyToVector(intSet);
    EXPECT_EQ(3U, vector.size());

    std::ranges::sort(vector);
    EXPECT_EQ(1, vector[0]);
    EXPECT_EQ(2, vector[1]);
    EXPECT_EQ(3, vector[2]);
}

TEST(WTF_Vector, CopyToVectorOrderPreserving)
{
    ListHashSet<int> orderedIntSet;
    orderedIntSet.add(1);
    orderedIntSet.add(2);
    orderedIntSet.add(3);

    auto vector = copyToVector(orderedIntSet);
    EXPECT_EQ(3U, vector.size());

    EXPECT_EQ(1, vector[0]);
    EXPECT_EQ(2, vector[1]);
    EXPECT_EQ(3, vector[2]);
}

TEST(WTF_Vector, CopyToVectorOf)
{
    HashSet<int> intSet { 1, 2, 3 };

    Vector<float> vector = copyToVectorOf<float>(intSet);
    EXPECT_EQ(3U, vector.size());

    std::ranges::sort(vector);
    EXPECT_FLOAT_EQ(1, vector[0]);
    EXPECT_FLOAT_EQ(2, vector[1]);
    EXPECT_FLOAT_EQ(3, vector[2]);
}

TEST(WTF_Vector, CopyToVectorSizeRangeIterator)
{
    HashMap<int, float> map {
        { 1, 9 },
        { 2, 8 },
        { 3, 7 }
    };

    auto keysVector = copyToVector(map.keys());
    EXPECT_EQ(3U, keysVector.size());

    std::ranges::sort(keysVector);
    EXPECT_EQ(1, keysVector[0]);
    EXPECT_EQ(2, keysVector[1]);
    EXPECT_EQ(3, keysVector[2]);

    auto valuesVector = copyToVector(map.values());
    EXPECT_EQ(3U, valuesVector.size());

    std::ranges::sort(valuesVector);
    EXPECT_FLOAT_EQ(7, valuesVector[0]);
    EXPECT_FLOAT_EQ(8, valuesVector[1]);
    EXPECT_FLOAT_EQ(9, valuesVector[2]);
}

TEST(WTF_Vector, StringComparison)
{
    Vector<String> a = {{ "a"_s }};
    Vector<String> b = {{ "a"_s }};
    EXPECT_TRUE(a == b);
}

TEST(WTF_Vector, HashKey)
{
    Vector<int> a = { 1 };
    Vector<int> b = { 1, 2 };

    HashSet<Vector<int>> hash;

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(b);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(a);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(b);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));
    EXPECT_TRUE(hash.isEmpty());

    for (int i = 0; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            hash.add({ i, j });
            hash.add({ i, j, i });
        }
    }

    for (int i = 0; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            EXPECT_TRUE(hash.contains({ i, j }));
            EXPECT_TRUE(hash.contains({ i, j, i }));
            EXPECT_FALSE(hash.contains({ 10, j }));
            EXPECT_FALSE(hash.contains({ i, j, 10 }));
        }
    }

    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 10; ++j) {
            hash.remove({ i, j });
            hash.remove({ i, j, i });
        }
    }

    for (int i = 0; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            EXPECT_EQ(hash.contains({ i, j }), i > 4);
            EXPECT_EQ(hash.contains({ i, j, i }), i > 4);
        }
    }

    for (int i = 5; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            hash.remove({ i, j });
            hash.remove({ i, j, i });
        }
    }

    EXPECT_TRUE(hash.isEmpty());
}

TEST(WTF_Vector, HashKeyInlineCapacity)
{
    Vector<int, 1> a = { 1 };
    Vector<int, 1> b = { 1, 2 };

    HashSet<Vector<int, 1>> hash;

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(b);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(a);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(b);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));
    EXPECT_TRUE(hash.isEmpty());
}

TEST(WTF_Vector, HashKeyString)
{
    Vector<String> a = { "a"_s };
    Vector<String> b = { "a"_s, "b"_s };

    HashSet<Vector<String>> hash;

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(a);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    hash.add(b);

    EXPECT_TRUE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(a);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_TRUE(hash.contains(b));

    hash.remove(b);

    EXPECT_FALSE(hash.contains(a));
    EXPECT_FALSE(hash.contains(b));

    for (auto i : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            hash.add({ i, j });
            hash.add({ i, j, i, j });
        }
    }

    for (auto i : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            EXPECT_TRUE(hash.contains({ i, j }));
            EXPECT_TRUE(hash.contains({ i, j, i, j }));
            EXPECT_FALSE(hash.contains({ i, j, i }));
            EXPECT_FALSE(hash.contains({ "x"_s, j }));
            EXPECT_FALSE(hash.contains({ i, j, "x"_s, j }));
        }
    }

    for (auto i : { "d"_s, "e"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            hash.remove({ i, j });
            hash.remove({ i, j, i, j });
        }
    }

    for (auto i : { "d"_s, "e"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            EXPECT_FALSE(hash.contains({ i, j }));
            EXPECT_FALSE(hash.contains({ i, j, i, j }));
        }
    }

    for (auto i : { "a"_s, "b"_s, "c"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            EXPECT_TRUE(hash.contains({ i, j }));
            EXPECT_TRUE(hash.contains({ i, j, i, j }));
        }
    }

    for (auto i : { "a"_s, "b"_s, "c"_s }) {
        for (auto j : { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s }) {
            hash.remove({ i, j });
            hash.remove({ i, j, i, j });
        }
    }

    EXPECT_TRUE(hash.isEmpty());
}

TEST(WTF_Vector, ConstructorFromRawPointerAndSize)
{
    constexpr size_t inputSize = 5;
    std::array<uint8_t, inputSize> input { 1, 2, 3, 4, 5 };

    Vector<uint8_t> vector { input };
    ASSERT_EQ(vector.size(), inputSize);
    EXPECT_EQ(vector[0], 1);
    EXPECT_EQ(vector[1], 2);
    EXPECT_EQ(vector[2], 3);
    EXPECT_EQ(vector[3], 4);
    EXPECT_EQ(vector[4], 5);
}

TEST(WTF_Vector, MapCustomReturnType)
{
    Vector<int> input { 1, 2 };
    Vector<float, 2> output = input.map<Vector<float, 2>>([] (int value) {
        return static_cast<float>(value);
    });

    ASSERT_EQ(output.size(), input.size());
    EXPECT_FLOAT_EQ(output[0], 1.0f);
    EXPECT_FLOAT_EQ(output[1], 2.0f);
}

TEST(WTF_Vector, MapStaticWithInlineCapacity)
{
    Vector<int> input { 1, 2 };
    auto output = Vector<float, 2>::map(input, [](int value) {
        return static_cast<float>(value);
    });

    static_assert(std::is_same_v<decltype(output), Vector<float, 2>>);
    ASSERT_EQ(output.size(), input.size());
    EXPECT_EQ(output.capacity(), 2U);
    EXPECT_FLOAT_EQ(output[0], 1.0f);
    EXPECT_FLOAT_EQ(output[1], 2.0f);
}

TEST(WTF_Vector, MapStaticFromSpan)
{
    std::array<int, 3> input { 1, 2, 3 };
    auto output = Vector<MoveOnly, 4>::map(std::span { input }, [](int value) {
        return MoveOnly(2 * value);
    });

    ASSERT_EQ(output.size(), 3U);
    EXPECT_EQ(output.capacity(), 4U);
    EXPECT_EQ(output[0].value(), 2U);
    EXPECT_EQ(output[1].value(), 4U);
    EXPECT_EQ(output[2].value(), 6U);
}

TEST(WTF_Vector, MoveConstructor)
{
    {
        Vector<String> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        Vector<String> strings2(WTF::move(strings));
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 0U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 10> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 10U);
        Vector<String, 10> strings2(WTF::move(strings));
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 10U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 2> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 5U);
        Vector<String, 2> strings2(WTF::move(strings));
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 2U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }
}

TEST(WTF_Vector, MoveAssignmentOperator)
{
    {
        Vector<String> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 5U);
        Vector<String> strings2;
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 0U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        Vector<String> strings2({ "foo"_str, "bar"_str });
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 0U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 10> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 10U);
        Vector<String, 10> strings2;
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 10U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 10> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 10U);
        Vector<String, 10> strings2({ "foo"_str, "bar"_str });
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 10U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 10U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 2> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 5U);
        Vector<String, 2> strings2;
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 2U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 2> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 5U);
        Vector<String, 2> strings2({ "foo"_str, "bar"_str });
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 2U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 2> strings({ "a"_str, "b"_str, "c"_str, "d"_str, "e"_str });
        EXPECT_EQ(strings.size(), 5U);
        EXPECT_EQ(strings.capacity(), 5U);
        Vector<String, 2> strings2({ "foo"_str, "bar"_str, "baz"_str });
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 2U);
        }
        EXPECT_EQ(strings2.size(), 5U);
        EXPECT_EQ(strings2.capacity(), 5U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        EXPECT_EQ(strings2[2], "c"_s);
        EXPECT_EQ(strings2[3], "d"_s);
        EXPECT_EQ(strings2[4], "e"_s);
        strings2.append("f"_str);
        EXPECT_EQ(strings2.size(), 6U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[5], "f"_s);
    }

    {
        Vector<String, 2> strings({ "a"_str, "b"_str });
        EXPECT_EQ(strings.size(), 2U);
        EXPECT_EQ(strings.capacity(), 2U);
        Vector<String, 2> strings2({ "foo"_str, "bar"_str, "baz"_str });
        strings2 = WTF::move(strings);
        SUPPRESS_USE_AFTER_MOVE {
            EXPECT_EQ(strings.size(), 0U);
            EXPECT_EQ(strings.capacity(), 2U);
        }
        EXPECT_EQ(strings2.size(), 2U);
        EXPECT_EQ(strings2.capacity(), 2U);
        EXPECT_EQ(strings2[0], "a"_s);
        EXPECT_EQ(strings2[1], "b"_s);
        strings2.append("c"_str);
        EXPECT_EQ(strings2.size(), 3U);
        EXPECT_EQ(strings2.capacity(), 16U);
        EXPECT_EQ(strings2[2], "c"_s);
    }
}

static Vector<int> mapVector(Vector<int> vector)
{
    return vector;
}

TEST(WTF_Vector, FlatMapCopy)
{
    Vector<Vector<int>> vector {
        { 1, 2 },
        { 3, 4 },
    };

    static_assert(std::is_same<decltype(WTF::flatMap(vector, mapVector)), typename WTF::Vector<int>>::value,
        "WTF::flatMap returns Vector<int>");
    auto mapped = WTF::flatMap(vector, mapVector);

    EXPECT_EQ(2U, vector.size());
    EXPECT_EQ(2U, vector[0].size());
    EXPECT_EQ(2U, vector[1].size());

    EXPECT_EQ(4U, mapped.size());
    EXPECT_EQ(1, mapped[0]);
    EXPECT_EQ(2, mapped[1]);
    EXPECT_EQ(3, mapped[2]);
    EXPECT_EQ(4, mapped[3]);
}

TEST(WTF_Vector, FlatMapMove)
{
    Vector<Vector<int>> vector {
        { 1, 2 },
        { 3, 4 },
    };

    static_assert(std::is_same<decltype(WTF::flatMap(WTF::move(vector), mapVector)), typename WTF::Vector<int>>::value,
        "WTF::flatMap returns Vector<int>");
    auto mapped = WTF::flatMap(WTF::move(vector), mapVector);

    EXPECT_EQ(2U, vector.size());
    EXPECT_EQ(0U, vector[0].size());
    EXPECT_EQ(0U, vector[1].size());

    EXPECT_EQ(4U, mapped.size());
    EXPECT_EQ(1, mapped[0]);
    EXPECT_EQ(2, mapped[1]);
    EXPECT_EQ(3, mapped[2]);
    EXPECT_EQ(4, mapped[3]);
}

TEST(WTF_Vector, FlatMapEmptyInnerVector)
{
    Vector<Vector<int>> vector {
        { },
        { 1, 2 },
        { },
        { 3, 4 },
        { },
    };

    static_assert(std::is_same<decltype(WTF::flatMap(vector, mapVector)), typename WTF::Vector<int>>::value,
        "WTF::flatMap returns Vector<int>");
    auto mapped = WTF::flatMap(vector, mapVector);

    EXPECT_EQ(4U, mapped.size());
    EXPECT_EQ(1, mapped[0]);
    EXPECT_EQ(2, mapped[1]);
    EXPECT_EQ(3, mapped[2]);
    EXPECT_EQ(4, mapped[3]);
}

struct InnerStruct {
    Vector<int> vector;
};

static Vector<int> mapInnerStruct(InnerStruct innerStruct)
{
    return innerStruct.vector;
}

TEST(WTF_Vector, FlatMapInnerStruct)
{
    Vector<InnerStruct> vector {
        { { 1, 2 } },
        { { 3, 4 } },
    };

    static_assert(std::is_same<decltype(WTF::flatMap(vector, mapInnerStruct)), typename WTF::Vector<int>>::value,
        "WTF::flatMap returns Vector<int>");
    auto mapped = WTF::flatMap(vector, mapInnerStruct);

    EXPECT_EQ(4U, mapped.size());
    EXPECT_EQ(1, mapped[0]);
    EXPECT_EQ(2, mapped[1]);
    EXPECT_EQ(3, mapped[2]);
    EXPECT_EQ(4, mapped[3]);
}

TEST(WTF_Vector, InsertFill)
{
    Vector<unsigned> vector;

    for (size_t i = 0; i < 100; ++i)
        vector.append(i);

    EXPECT_EQ(vector.size(), 100U);

    vector.insertFill(50, 0xffff, 100);
    EXPECT_EQ(vector.size(), 200U);

    for (size_t i = 0; i < 50; ++i)
        EXPECT_EQ(vector[i], i);

    for (size_t i = 0; i < 100; ++i)
        EXPECT_EQ(vector[i + 50], 0xffffU);

    for (size_t i = 0; i < 50; ++i)
        EXPECT_EQ(vector[i + 150], i + 50U);
}

TEST(WTF_Vector, fromRangeConstructorBasicTypes)
{
    auto isPrime = [](int n) {
        if (n <= 1)
            return false;
        if (n == 2)
            return true;
        if (!(n % 2))
            return false;

        for (int i = 3; i <= std::sqrt(n); i += 2) {
            if (!(n % i))
                return false;
        }

        return true;
    };
    Vector<int> wtfVec = std::views::iota(1)
        | std::views::filter(isPrime)
        | std::views::take(5)
        | rangeTo<Vector<int>>();

    EXPECT_EQ(5U, wtfVec.size());
    EXPECT_EQ(2, wtfVec[0]);
    EXPECT_EQ(3, wtfVec[1]);
    EXPECT_EQ(5, wtfVec[2]);
    EXPECT_EQ(7, wtfVec[3]);
    EXPECT_EQ(11, wtfVec[4]);
}

TEST(WTF_Vector, fromRangeConstructorArray)
{
    int arr[] = { 10, 20, 30 };
    Vector<int> wtfVec(fromRange, arr);

    EXPECT_EQ(3U, wtfVec.size());
    EXPECT_EQ(10, wtfVec[0]);
    EXPECT_EQ(20, wtfVec[1]);
    EXPECT_EQ(30, wtfVec[2]);
}

TEST(WTF_Vector, fromRangeConstructorInitializerList)
{
    std::initializer_list<int> initList = { 7, 8, 9 };
    Vector<int> wtfVec(fromRange, initList);

    EXPECT_EQ(3U, wtfVec.size());
    EXPECT_EQ(7, wtfVec[0]);
    EXPECT_EQ(8, wtfVec[1]);
    EXPECT_EQ(9, wtfVec[2]);
}

TEST(WTF_Vector, fromRangeConstructorEmptyRange)
{
    auto emptyRange = std::views::empty<int>;
    Vector<int> wtfVec(fromRange, emptyRange);

    EXPECT_TRUE(wtfVec.isEmpty());
    EXPECT_EQ(0U, wtfVec.size());
}

TEST(WTF_Vector, AppendSizedRange)
{
    Vector<int> wtfVec = { 1, 2 };
    std::array<int, 3> array = { 3, 4, 5 };
    wtfVec.appendRange(array);

    EXPECT_EQ(5U, wtfVec.size());
    EXPECT_EQ(1, wtfVec[0]);
    EXPECT_EQ(2, wtfVec[1]);
    EXPECT_EQ(3, wtfVec[2]);
    EXPECT_EQ(4, wtfVec[3]);
    EXPECT_EQ(5, wtfVec[4]);
}

TEST(WTF_Vector, AppendSizedRangeEmpty)
{
    Vector<int> wtfVec = { 1, 2 };
    wtfVec.appendRange(std::views::empty<int>);

    EXPECT_EQ(2U, wtfVec.size());
    EXPECT_EQ(1, wtfVec[0]);
    EXPECT_EQ(2, wtfVec[1]);
}

TEST(WTF_Vector, AppendSizedRangeMovesFromRvalue)
{
    Vector<String> wtfVec = { "a"_s };
    Vector<String> other = { "b"_s, "c"_s };
    wtfVec.appendRange(WTF::move(other));

    EXPECT_EQ(3U, wtfVec.size());
    EXPECT_EQ("a"_s, wtfVec[0]);
    EXPECT_EQ("b"_s, wtfVec[1]);
    EXPECT_EQ("c"_s, wtfVec[2]);
    SUPPRESS_USE_AFTER_MOVE EXPECT_TRUE(other[0].isNull());
    SUPPRESS_USE_AFTER_MOVE EXPECT_TRUE(other[1].isNull());
}

TEST(WTF_Vector, AppendSizedRangeCopiesFromLvalue)
{
    Vector<String> wtfVec = { "a"_s };
    Vector<String> other = { "b"_s, "c"_s };
    wtfVec.appendRange(other);

    EXPECT_EQ(3U, wtfVec.size());
    EXPECT_EQ("b"_s, other[0]);
    EXPECT_EQ("c"_s, other[1]);
}

TEST(WTF_Vector, fromRangeStrings)
{
    Vector<String> stringVec = { "hello"_s, "world"_s };
    Vector<String> upperStrings = stringVec | std::views::transform([](const String& str) {
        return str.convertToUppercaseWithoutLocale();
    }) | rangeTo<Vector<String>>();

    EXPECT_EQ(2U, stringVec.size());
    EXPECT_EQ("HELLO"_s, upperStrings[0]);
    EXPECT_EQ("WORLD"_s, upperStrings[1]);
}

TEST(WTF_Vector, RangeToBasicUsage)
{
    auto wtfVec = std::views::iota(1, 5) | rangeTo<Vector<int>>();

    EXPECT_EQ(4U, wtfVec.size());
    EXPECT_EQ(1, wtfVec[0]);
    EXPECT_EQ(2, wtfVec[1]);
    EXPECT_EQ(3, wtfVec[2]);
    EXPECT_EQ(4, wtfVec[3]);
}

TEST(WTF_Vector, RangeToChainedOperations)
{
    Vector<int> stdVec { 1, 2, 3, 4, 5 };

    auto result = stdVec
        | std::views::filter([](int x) { return !(x % 2); })
        | std::views::transform([](int x) { return x * 2; })
        | rangeTo<Vector<int>>();

    EXPECT_EQ(2U, result.size());
    EXPECT_EQ(4, result[0]); // 2 * 2
    EXPECT_EQ(8, result[1]); // 4 * 2
}

TEST(WTF_Vector, RangeToMoveOnly)
{
    Vector<MoveOnly> source;
    source.append(5);
    source.append(6);
    source.append(7);

    auto dest = WTF::move(source) | rangeTo<Vector<MoveOnly>>();

    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(5U, dest[0].value());
    EXPECT_EQ(6U, dest[1].value());
    EXPECT_EQ(7U, dest[2].value());
}

TEST(WTF_Vector, FillAliasingGrowth)
{
    // Test that fill() works correctly when val references an element in the
    // vector and the fill triggers reallocation (clear + reserveCapacity).
    Vector<String> v = { "a"_s, "b"_s, "c"_s };
    v.fill(v[1], 10);
    EXPECT_EQ(10U, v.size());
    for (size_t i = 0; i < v.size(); ++i)
        EXPECT_EQ("b"_s, v[i]);
}

TEST(WTF_Vector, FillAliasingShrink)
{
    // Test that fill() works correctly when val references an element that
    // would be destroyed by shrink (index >= newSize).
    Vector<String> v = { "a"_s, "b"_s, "c"_s, "d"_s, "e"_s };
    v.fill(v[4], 3);
    EXPECT_EQ(3U, v.size());
    for (size_t i = 0; i < v.size(); ++i)
        EXPECT_EQ("e"_s, v[i]);
}

TEST(WTF_Vector, FillAliasingNoReallocation)
{
    // Test that fill() works when val aliases an element and newSize fits
    // within existing capacity.
    Vector<String> v;
    v.reserveCapacity(10);
    v.append("a"_s);
    v.append("b"_s);
    v.append("c"_s);
    v.fill(v[2], 5);
    EXPECT_EQ(5U, v.size());
    for (size_t i = 0; i < v.size(); ++i)
        EXPECT_EQ("c"_s, v[i]);
}

TEST(WTF_Vector, FillAliasingSameSize)
{
    Vector<String> v = { "x"_s, "y"_s, "z"_s };
    v.fill(v[0]);
    EXPECT_EQ(3U, v.size());
    for (size_t i = 0; i < v.size(); ++i)
        EXPECT_EQ("x"_s, v[i]);
}

TEST(WTF_Vector, InsertFillAliasingWithReallocation)
{
    // Test that insertFill() works correctly when data references an element
    // in the vector and the insertion triggers reallocation.
    Vector<String> v(ReserveCapacityTag { }, 3);
    v.append("a"_s);
    v.append("b"_s);
    v.append("c"_s);
    EXPECT_EQ(3U, v.capacity());

    // This must trigger reallocation since size + 2 > capacity.
    v.insertFill(1, v[2], 2);
    EXPECT_EQ(5U, v.size());
    EXPECT_EQ("a"_s, v[0]);
    EXPECT_EQ("c"_s, v[1]);
    EXPECT_EQ("c"_s, v[2]);
    EXPECT_EQ("b"_s, v[3]);
    EXPECT_EQ("c"_s, v[4]);
}

TEST(WTF_Vector, InsertFillAliasingElementAfterPosition)
{
    // Test that insertFill() works correctly when data references an element
    // at index >= position. Without the fix, moveOverlapping shifts the
    // element and the reference reads the wrong value.
    Vector<String> v;
    v.reserveCapacity(10);
    v.append("a"_s);
    v.append("b"_s);
    v.append("c"_s);
    v.append("d"_s);

    // Insert 2 copies of v[3]="d" at position 1. moveOverlapping shifts
    // v[1..3] to v[3..5], which overwrites v[3].
    v.insertFill(1, v[3], 2);
    EXPECT_EQ(6U, v.size());
    EXPECT_EQ("a"_s, v[0]);
    EXPECT_EQ("d"_s, v[1]);
    EXPECT_EQ("d"_s, v[2]);
    EXPECT_EQ("b"_s, v[3]);
    EXPECT_EQ("c"_s, v[4]);
    EXPECT_EQ("d"_s, v[5]);
}

TEST(WTF_Vector, InsertFillAliasingElementAtPosition)
{
    // Test that insertFill() works when data references an element in the
    // gap [position, position+dataSize) that gets moved/destructed.
    Vector<String> v;
    v.reserveCapacity(10);
    v.append("a"_s);
    v.append("b"_s);
    v.append("c"_s);

    // Insert 2 copies of v[1]="b" at position 1.
    v.insertFill(1, v[1], 2);
    EXPECT_EQ(5U, v.size());
    EXPECT_EQ("a"_s, v[0]);
    EXPECT_EQ("b"_s, v[1]);
    EXPECT_EQ("b"_s, v[2]);
    EXPECT_EQ("b"_s, v[3]);
    EXPECT_EQ("c"_s, v[4]);
}

TEST(WTF_Vector, InsertFillAliasingElementBeforePosition)
{
    // Elements before position are not shifted, so aliasing should be safe
    // even without the fix. Verify it still works.
    Vector<String> v;
    v.reserveCapacity(10);
    v.append("a"_s);
    v.append("b"_s);
    v.append("c"_s);

    v.insertFill(2, v[0], 2);
    EXPECT_EQ(5U, v.size());
    EXPECT_EQ("a"_s, v[0]);
    EXPECT_EQ("b"_s, v[1]);
    EXPECT_EQ("a"_s, v[2]);
    EXPECT_EQ("a"_s, v[3]);
    EXPECT_EQ("c"_s, v[4]);
}

TEST(WTF_Vector, InsertAliasingElementAfterPosition)
{
    Vector<String> v = { "a"_s, "b"_s, "c"_s };
    v.reserveCapacity(10);
    v.insert(0, v[2]);
    EXPECT_EQ(4U, v.size());
    EXPECT_EQ("c"_s, v[0]);
    EXPECT_EQ("a"_s, v[1]);
    EXPECT_EQ("b"_s, v[2]);
    EXPECT_EQ("c"_s, v[3]);
}

TEST(WTF_Vector, InsertAliasingElementAfterPositionWithReallocation)
{
    Vector<String> v = { "a"_s, "b"_s, "c"_s };
    v.shrinkToFit();
    ASSERT_EQ(v.size(), v.capacity());
    v.insert(0, v.last());
    EXPECT_EQ(4U, v.size());
    EXPECT_EQ("c"_s, v[0]);
    EXPECT_EQ("a"_s, v[1]);
    EXPECT_EQ("b"_s, v[2]);
    EXPECT_EQ("c"_s, v[3]);
}

TEST(WTF_Vector, InsertAliasingElementAtPosition)
{
    Vector<std::string> v = { "a", "b", "c" };
    v.reserveCapacity(10);
    v.insert(1, v[1]);
    EXPECT_EQ(4U, v.size());
    EXPECT_EQ("a", v[0]);
    EXPECT_EQ("b", v[1]);
    EXPECT_EQ("b", v[2]);
    EXPECT_EQ("c", v[3]);
}

TEST(WTF_Vector, InsertAliasingWithReallocation)
{
    Vector<String> v = { "a"_s, "b"_s, "c"_s };
    v.shrinkToFit();
    ASSERT_EQ(v.size(), v.capacity());
    v.insert(1, v.first());
    EXPECT_EQ(4U, v.size());
    EXPECT_EQ("a"_s, v[0]);
    EXPECT_EQ("a"_s, v[1]);
    EXPECT_EQ("b"_s, v[2]);
    EXPECT_EQ("c"_s, v[3]);
}

TEST(WTF_Vector, AppendAndInsertReferenceIntoRefVectorWithReallocation)
{
    Ref object = RefCountedObject::create(42);
    Vector<Ref<RefCountedObject>> v;
    for (unsigned i = 0; i < 20; ++i) {
        if (i % 2)
            v.append(object.get());
        else
            v.insert(0, object.get());
    }
    EXPECT_EQ(20U, v.size());
    for (auto& item : v)
        EXPECT_EQ(object.ptr(), item.ptr());
    EXPECT_EQ(21U, object->refCount());
}

TEST(WTF_Vector, AppendVectorCopyTrivial)
{
    Vector<int> dest = { 1, 2, 3 };
    Vector<int> src = { 4, 5, 6 };
    dest.appendVector(src);
    EXPECT_EQ(6U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
    EXPECT_EQ(4, dest[3]);
    EXPECT_EQ(5, dest[4]);
    EXPECT_EQ(6, dest[5]);
    // Source unchanged.
    EXPECT_EQ(3U, src.size());
    EXPECT_EQ(4, src[0]);
}

TEST(WTF_Vector, AppendVectorCopyEmpty)
{
    Vector<int> dest = { 1, 2 };
    Vector<int> empty;
    dest.appendVector(empty);
    EXPECT_EQ(2U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
}

TEST(WTF_Vector, AppendVectorCopyToEmpty)
{
    Vector<int> dest;
    Vector<int> src = { 1, 2, 3 };
    dest.appendVector(src);
    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
}

TEST(WTF_Vector, AppendVectorMoveTrivial)
{
    Vector<int> dest = { 1, 2, 3 };
    Vector<int> src = { 4, 5, 6 };
    dest.appendVector(WTF::move(src));
    EXPECT_EQ(6U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
    EXPECT_EQ(4, dest[3]);
    EXPECT_EQ(5, dest[4]);
    EXPECT_EQ(6, dest[5]);
}

TEST(WTF_Vector, AppendVectorMoveEmpty)
{
    Vector<int> dest = { 1, 2 };
    Vector<int> empty;
    dest.appendVector(WTF::move(empty));
    EXPECT_EQ(2U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
}

TEST(WTF_Vector, AppendVectorMoveToEmpty)
{
    Vector<int> dest;
    Vector<int> src = { 1, 2, 3 };
    dest.appendVector(WTF::move(src));
    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
}

TEST(WTF_Vector, AppendVectorMoveTriggersExpansion)
{
    Vector<int> dest(ReserveCapacityTag { }, 2);
    dest.append(1);
    dest.append(2);
    EXPECT_EQ(2U, dest.capacity());

    Vector<int> src = { 3, 4, 5 };
    dest.appendVector(WTF::move(src));
    EXPECT_EQ(5U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
    EXPECT_EQ(4, dest[3]);
    EXPECT_EQ(5, dest[4]);
}

TEST(WTF_Vector, AppendVectorMoveMoveOnly)
{
    Vector<MoveOnly> dest;
    dest.append(MoveOnly(1));
    dest.append(MoveOnly(2));

    Vector<MoveOnly> src;
    src.append(MoveOnly(3));
    src.append(MoveOnly(4));
    src.append(MoveOnly(5));

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(5U, dest.size());
    EXPECT_EQ(1U, dest[0].value());
    EXPECT_EQ(2U, dest[1].value());
    EXPECT_EQ(3U, dest[2].value());
    EXPECT_EQ(4U, dest[3].value());
    EXPECT_EQ(5U, dest[4].value());

    // Source elements should be moved-from (zeroed by MoveOnly's move constructor).
    EXPECT_EQ(3U, src.size());
    EXPECT_EQ(0U, src[0].value());
    EXPECT_EQ(0U, src[1].value());
    EXPECT_EQ(0U, src[2].value());
}

TEST(WTF_Vector, AppendVectorMoveMoveOnlyEmpty)
{
    Vector<MoveOnly> dest;
    dest.append(MoveOnly(1));

    Vector<MoveOnly> empty;
    dest.appendVector(WTF::move(empty));

    EXPECT_EQ(1U, dest.size());
    EXPECT_EQ(1U, dest[0].value());
}

TEST(WTF_Vector, AppendVectorMoveMoveOnlyToEmpty)
{
    Vector<MoveOnly> dest;

    Vector<MoveOnly> src;
    src.append(MoveOnly(10));
    src.append(MoveOnly(20));

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(2U, dest.size());
    EXPECT_EQ(10U, dest[0].value());
    EXPECT_EQ(20U, dest[1].value());
}

TEST(WTF_Vector, AppendVectorMoveMoveOnlyTriggersExpansion)
{
    Vector<MoveOnly> dest(ReserveCapacityTag { }, 1);
    dest.append(MoveOnly(1));
    EXPECT_EQ(1U, dest.capacity());

    Vector<MoveOnly> src;
    src.append(MoveOnly(2));
    src.append(MoveOnly(3));

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(1U, dest[0].value());
    EXPECT_EQ(2U, dest[1].value());
    EXPECT_EQ(3U, dest[2].value());
}

TEST(WTF_Vector, AppendVectorMoveInlineCapacity)
{
    Vector<int, 4> dest = { 1, 2 };
    Vector<int, 4> src = { 3, 4 };
    dest.appendVector(WTF::move(src));
    EXPECT_EQ(4U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
    EXPECT_EQ(4, dest[3]);
}

TEST(WTF_Vector, AppendVectorMoveInlineToHeap)
{
    Vector<int, 2> dest = { 1, 2 };
    Vector<int, 2> src = { 3, 4, 5 };
    dest.appendVector(WTF::move(src));
    EXPECT_EQ(5U, dest.size());
    EXPECT_EQ(1, dest[0]);
    EXPECT_EQ(2, dest[1]);
    EXPECT_EQ(3, dest[2]);
    EXPECT_EQ(4, dest[3]);
    EXPECT_EQ(5, dest[4]);
}

TEST(WTF_Vector, AppendVectorMoveLarge)
{
    Vector<int> dest;
    Vector<int> src;
    for (int i = 0; i < 1000; ++i)
        dest.append(i);
    for (int i = 1000; i < 2000; ++i)
        src.append(i);

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(2000U, dest.size());
    for (int i = 0; i < 2000; ++i)
        EXPECT_EQ(i, dest[i]);
}

TEST(WTF_Vector, AppendVectorMoveRefPtr)
{
    // RefPtr has canMoveWithMemcpy=true but is not trivially destructible.
    // appendVector(&&) must use element-by-element move (not memcpy) so that
    // ownership is properly transferred and the source vector's destructor
    // doesn't over-release.
    auto obj1 = RefCountedObject::create(10);
    auto obj2 = RefCountedObject::create(20);
    auto obj3 = RefCountedObject::create(30);

    Vector<RefPtr<RefCountedObject>> dest;
    dest.append(obj1.ptr());

    Vector<RefPtr<RefCountedObject>> src;
    src.append(obj2.ptr());
    src.append(obj3.ptr());

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(10, dest[0]->value);
    EXPECT_EQ(20, dest[1]->value);
    EXPECT_EQ(30, dest[2]->value);

    // Source elements should be null after move.
    EXPECT_EQ(2U, src.size());
    EXPECT_EQ(nullptr, src[0]);
    EXPECT_EQ(nullptr, src[1]);
}

TEST(WTF_Vector, AppendVectorMoveRef)
{
    // Ref also has canMoveWithMemcpy=true but is not trivially destructible.
    Vector<Ref<RefCountedObject>> dest;
    dest.append(RefCountedObject::create(1));
    dest.append(RefCountedObject::create(2));

    Vector<Ref<RefCountedObject>> src;
    src.append(RefCountedObject::create(3));
    src.append(RefCountedObject::create(4));

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(4U, dest.size());
    EXPECT_EQ(1, dest[0]->value);
    EXPECT_EQ(2, dest[1]->value);
    EXPECT_EQ(3, dest[2]->value);
    EXPECT_EQ(4, dest[3]->value);
}

TEST(WTF_Vector, AppendVectorMoveRefPtrTriggersExpansion)
{
    // Same as above but forces capacity expansion during appendVector.
    Vector<RefPtr<RefCountedObject>> dest(ReserveCapacityTag { }, 1);
    dest.append(RefCountedObject::create(1).ptr());
    EXPECT_EQ(1U, dest.capacity());

    Vector<RefPtr<RefCountedObject>> src;
    src.append(RefCountedObject::create(2).ptr());
    src.append(RefCountedObject::create(3).ptr());

    dest.appendVector(WTF::move(src));

    EXPECT_EQ(3U, dest.size());
    EXPECT_EQ(1, dest[0]->value);
    EXPECT_EQ(2, dest[1]->value);
    EXPECT_EQ(3, dest[2]->value);

    EXPECT_EQ(nullptr, src[0]);
    EXPECT_EQ(nullptr, src[1]);
}

} // namespace TestWebKitAPI
