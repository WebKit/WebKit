/*
 * Copyright (C) 2019 Sony Interactive Entertainment Inc.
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

#include "Helpers/Test.h"
#include <array>
#include <wtf/CrossThreadCopier.h>
#include <wtf/ListHashSet.h>
#include <wtf/MediaTime.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Threading.h>
#include <wtf/URL.h>
#include <wtf/URLHash.h>
#include <wtf/Variant.h>
#include <wtf/WallTime.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

struct TypeNeedingCrossThreadCopy {
    TypeNeedingCrossThreadCopy isolatedCopy() const { return { }; }
};

template<typename T> concept CanCallCrossThreadCopy = requires(T&& value) { crossThreadCopy(std::forward<T>(value)); };

TEST(WTF_CrossThreadCopier, OnlyTypesThatNeedCopyingAreAccepted)
{
    static_assert(CanCallCrossThreadCopy<TypeNeedingCrossThreadCopy>);
    static_assert(CanCallCrossThreadCopy<Vector<TypeNeedingCrossThreadCopy>>);
    static_assert(!CanCallCrossThreadCopy<String>);
    static_assert(!CanCallCrossThreadCopy<const String&>);
    static_assert(!CanCallCrossThreadCopy<Vector<String>>);
    static_assert(!CanCallCrossThreadCopy<int>);
    static_assert(CanCallCrossThreadCopy<StringImpl*>);

    static_assert(std::is_same_v<decltype(crossThreadCopyIfNeeded(String { })), String>);
    static_assert(std::is_same_v<decltype(crossThreadCopyIfNeeded(TypeNeedingCrossThreadCopy { })), TypeNeedingCrossThreadCopy>);
}

TEST(WTF_CrossThreadCopier, CopyCString)
{
    // CString's buffer is thread-safe ref-counted, so it is shared rather than copied.
    UTF8CString original { u8"1234"_span };
    auto copy = crossThreadCopyIfNeeded(original);
    EXPECT_EQ(original.data(), copy.data());
    EXPECT_EQ(original, copy);

    auto moved = crossThreadCopyIfNeeded(WTF::move(copy));
    EXPECT_EQ(original.data(), moved.data());

    Vector<ASCIICString> vector { ASCIICString { "a"_s }, ASCIICString { "b"_s } };
    auto vectorCopy = crossThreadCopyIfNeeded(vector);
    ASSERT_EQ(vectorCopy.size(), 2u);
    EXPECT_EQ(vector[0].data(), vectorCopy[0].data());
    EXPECT_EQ(vector[1].data(), vectorCopy[1].data());
    static_assert(!CrossThreadCopier<UTF8CString>::IsNeeded);
}

TEST(WTF_CrossThreadCopier, CopyLVString)
{
    // Strings are shared across threads rather than copied.
    String original { "1234"_s };
    auto copy = crossThreadCopyIfNeeded(original);
    EXPECT_EQ(original.impl(), copy.impl());
    EXPECT_EQ(original.impl()->refCount(), 2u);
    static_assert(!CrossThreadCopier<String>::IsNeeded);
}

TEST(WTF_CrossThreadCopier, MoveRVString)
{
    String original { "1234"_s };
    auto copy = crossThreadCopyIfNeeded(WTF::move(original));
    EXPECT_TRUE(copy.impl()->hasOneRef());
    EXPECT_NULL(original.impl());
}

TEST(WTF_CrossThreadCopier, CopyRVStringHavingTwoRef)
{
    String original { "1234"_s };
    String original2 { original };
    auto copy = crossThreadCopyIfNeeded(WTF::move(original));
    EXPECT_NULL(original.impl());
    EXPECT_EQ(copy.impl(), original2.impl());
    EXPECT_EQ(copy.impl()->refCount(), 2u);
}

TEST(WTF_CrossThreadCopier, CopyAtomString)
{
    // AtomStrings are shared across threads as is too.
    AtomString original { "1234"_s };
    auto copy = crossThreadCopyIfNeeded(original);
    static_assert(std::is_same_v<decltype(copy), AtomString>);
    EXPECT_EQ(original.impl(), copy.impl());
    static_assert(!CrossThreadCopier<AtomString>::IsNeeded);
}

TEST(WTF_CrossThreadCopier, CopyLVOptionalString)
{
    std::optional<String> original { "1234"_s };
    auto copy = crossThreadCopyIfNeeded(original);
    EXPECT_EQ(original->impl(), copy->impl());
    EXPECT_EQ(original->impl()->refCount(), 2u);
}

TEST(WTF_CrossThreadCopier, MoveRVOptionalString)
{
    std::optional<String> original { "1234"_s };
    auto copy = crossThreadCopyIfNeeded(WTF::move(original));
    EXPECT_TRUE(copy->impl()->hasOneRef());
    EXPECT_NULL(original->impl());
}

TEST(WTF_CrossThreadCopier, CopyRVOptionalStringHavingTwoRef)
{
    String string { "1234"_s };
    std::optional<String> original { string };
    auto copy = crossThreadCopyIfNeeded(original);
    EXPECT_EQ(original->impl(), copy->impl());
    EXPECT_EQ(original->impl()->refCount(), 3u);
}

TEST(WTF_CrossThreadCopier, Pair)
{
    std::pair pair1 { "foo"_str, "bar"_str };
    auto* firstStringImpl = pair1.first.impl();
    auto* secondStringImpl = pair1.second.impl();
    auto copy = crossThreadCopyIfNeeded(pair1);
    EXPECT_EQ(copy, pair1);
    EXPECT_EQ(copy.first.impl(), firstStringImpl);
    EXPECT_EQ(copy.second.impl(), secondStringImpl);

    std::pair pair2 { "foo"_str, "bar"_str };
    firstStringImpl = pair2.first.impl();
    secondStringImpl = pair2.second.impl();
    copy = crossThreadCopyIfNeeded(WTF::move(pair2));
    EXPECT_EQ(copy, pair1);
    EXPECT_EQ(copy.first.impl(), firstStringImpl);
    EXPECT_EQ(copy.second.impl(), secondStringImpl);
    EXPECT_TRUE(pair2.first.isNull());
    EXPECT_TRUE(pair2.second.isNull());
}

TEST(WTF_CrossThreadCopier, KeyValuePair)
{
    static_assert(!CrossThreadCopier<KeyValuePair<String, String>>::IsNeeded);
    static_assert(!CrossThreadCopier<Vector<KeyValuePair<String, URL>>>::IsNeeded);

    KeyValuePair<String, String> pair { "foo"_str, "bar"_str };
    auto* keyImpl = pair.key.impl();
    auto* valueImpl = pair.value.impl();
    auto copy = crossThreadCopyIfNeeded(pair);
    EXPECT_EQ(copy.key.impl(), keyImpl);
    EXPECT_EQ(copy.value.impl(), valueImpl);

    auto moved = crossThreadCopyIfNeeded(WTF::move(pair));
    EXPECT_EQ(moved.key.impl(), keyImpl);
    EXPECT_EQ(moved.value.impl(), valueImpl);
    EXPECT_TRUE(pair.key.isNull());
    EXPECT_TRUE(pair.value.isNull());
}

TEST(WTF_CrossThreadCopier, Variant)
{
    Variant<String, URL> variant;
    variant = "foo"_str;
    auto* impl = std::get<String>(variant).impl();
    auto copy = crossThreadCopyIfNeeded(variant);
    ASSERT_EQ(copy, variant);
    EXPECT_EQ(std::get<String>(copy).impl(), impl);

    variant = URL { "bar"_s };
    impl = std::get<URL>(variant).string();
    copy = crossThreadCopyIfNeeded(variant);
    ASSERT_EQ(copy, variant);
    EXPECT_EQ(std::get<URL>(copy).string(), impl);

    variant = "foo"_str;
    impl = std::get<String>(variant).impl();
    copy = crossThreadCopyIfNeeded(WTF::move(variant));
    ASSERT_EQ(std::get<String>(copy), "foo"_str);
    EXPECT_EQ(std::get<String>(copy).impl(), impl);

    variant = URL { "bar"_s };
    impl = std::get<URL>(variant).string();
    copy = crossThreadCopyIfNeeded(WTF::move(variant));
    ASSERT_EQ(std::get<URL>(copy), URL { "bar"_s });
    EXPECT_EQ(std::get<URL>(copy).string(), impl);
}

TEST(WTF_CrossThreadCopier, HashMap)
{
    HashMap<UTF8CString, StringImpl*> impls;

    HashMap<String, String> map;
    map.add("foo"_str, "fooValue"_str);
    map.add("bar"_str, "barValue"_str);
    for (auto& [key, value] : map) {
        impls.add(makeUTF8CString(key), key.impl());
        impls.add(makeUTF8CString(value), value.impl());
    }

    auto copy = crossThreadCopyIfNeeded(map);
    EXPECT_EQ(copy, map);
    for (auto& [key, value] : copy) {
        EXPECT_EQ(key.impl(), impls.get(makeUTF8CString(key)));
        EXPECT_EQ(value.impl(), impls.get(makeUTF8CString(value)));
    }

    auto copy2 = crossThreadCopyIfNeeded(WTF::move(map));
    EXPECT_EQ(copy2, copy);
    EXPECT_TRUE(map.isEmpty());
    for (auto& [key, value] : copy2) {
        EXPECT_EQ(key.impl(), impls.get(makeUTF8CString(key)));
        EXPECT_EQ(value.impl(), impls.get(makeUTF8CString(value)));
    }
}

TEST(WTF_CrossThreadCopier, HashSet)
{
    HashMap<UTF8CString, StringImpl*> impls;

    HashSet<String> set;
    set.add("foo"_str);
    set.add("bar"_str);
    for (auto& item : set)
        impls.add(makeUTF8CString(item), item.impl());

    auto copy = crossThreadCopyIfNeeded(set);
    EXPECT_EQ(copy, set);
    for (auto& item : copy)
        EXPECT_EQ(item.impl(), impls.get(makeUTF8CString(item)));

    auto copy2 = crossThreadCopyIfNeeded(WTF::move(set));
    EXPECT_EQ(copy2, copy);
    EXPECT_TRUE(set.isEmpty());
    for (auto& item : copy2)
        EXPECT_EQ(item.impl(), impls.get(makeUTF8CString(item)));
}

TEST(WTF_CrossThreadCopier, ListHashSet)
{
    HashMap<UTF8CString, StringImpl*> impls;
    Vector<String> expected { "foo"_str, "bar"_str, "baz"_str };

    static_assert(!CrossThreadCopier<ListHashSet<String>>::IsNeeded);
    ListHashSet<String> set;
    set.add("foo"_str);
    set.add("bar"_str);
    set.add("baz"_str);
    for (auto& item : set)
        impls.add(makeUTF8CString(item), item.impl());

    auto copy = crossThreadCopyIfNeeded(set);
    EXPECT_EQ(copyToVector(copy), expected);
    for (auto& item : copy)
        EXPECT_EQ(item.impl(), impls.get(makeUTF8CString(item)));

    auto copy2 = crossThreadCopyIfNeeded(WTF::move(set));
    EXPECT_EQ(copyToVector(copy2), expected);
    EXPECT_TRUE(set.isEmpty());
    for (auto& item : copy2)
        EXPECT_EQ(item.impl(), impls.get(makeUTF8CString(item)));

    static_assert(!CrossThreadCopier<ListHashSet<URL>>::IsNeeded);
    HashMap<UTF8CString, StringImpl*> urlImpls;
    Vector<URL> expectedURLs { URL { "https://example.com/foo"_s }, URL { "https://example.com/bar"_s }, URL { "https://example.com/baz"_s } };

    ListHashSet<URL> urlSet;
    urlSet.add(URL { "https://example.com/foo"_s });
    urlSet.add(URL { "https://example.com/bar"_s });
    urlSet.add(URL { "https://example.com/baz"_s });
    for (auto& item : urlSet)
        urlImpls.add(makeUTF8CString(item.string()), item.string());

    auto urlCopy = crossThreadCopyIfNeeded(urlSet);
    EXPECT_EQ(copyToVector(urlCopy), expectedURLs);
    for (auto& item : urlCopy)
        EXPECT_EQ(item.string(), urlImpls.get(makeUTF8CString(item.string())));

    auto urlCopy2 = crossThreadCopyIfNeeded(WTF::move(urlSet));
    EXPECT_EQ(copyToVector(urlCopy2), expectedURLs);
    EXPECT_TRUE(urlSet.isEmpty());
    for (auto& item : urlCopy2)
        EXPECT_EQ(item.string(), urlImpls.get(makeUTF8CString(item.string())));

    static_assert(!CrossThreadCopier<ListHashSet<int>>::IsNeeded);
    ListHashSet<int> intSet { 3, 1, 2 };
    Vector<int> expectedInts { 3, 1, 2 };
    auto intCopy = crossThreadCopyIfNeeded(intSet);
    EXPECT_EQ(copyToVector(intCopy), expectedInts);
    auto intCopy2 = crossThreadCopyIfNeeded(WTF::move(intSet));
    EXPECT_EQ(copyToVector(intCopy2), expectedInts);
    EXPECT_TRUE(intSet.isEmpty());
}

TEST(WTF_CrossThreadCopier, Optional)
{
    std::optional<String> optional;
    optional = "foo"_str;
    auto* impl = optional->impl();

    auto copy = crossThreadCopyIfNeeded(optional);
    EXPECT_EQ(copy, optional);
    EXPECT_EQ(copy->impl(), impl);

    auto copy2 = crossThreadCopyIfNeeded(WTF::move(optional));
    EXPECT_EQ(copy2, copy);
    EXPECT_EQ(copy2->impl(), impl);
}

TEST(WTF_CrossThreadCopier, StringsSharedWithAnotherThread)
{
    // The receiving thread gets the same StringImpls, and can drop the last references to them.
    auto makeTestString = [](unsigned i) {
        return makeString("StringsSharedWithAnotherThread"_s, i);
    };
    String string = makeTestString(1);
    AtomString atom { makeTestString(2) };
    Vector<String> vector { makeTestString(3), makeTestString(4) };
    std::array<StringImpl*, 4> sentImpls { string.impl(), atom.impl(), vector[0].impl(), vector[1].impl() };
    std::array<StringImpl*, 4> receivedImpls { };

    Thread::create("StringsSharedWithAnotherThread"_s, [&receivedImpls, string = crossThreadCopyIfNeeded(WTF::move(string)), atom = crossThreadCopyIfNeeded(WTF::move(atom)), vector = crossThreadCopyIfNeeded(WTF::move(vector))] mutable {
        receivedImpls = { string.impl(), atom.impl(), vector[0].impl(), vector[1].impl() };
        string = String();
        atom = nullAtom();
        vector.clear();
    })->waitForCompletion();

    EXPECT_EQ(receivedImpls, sentImpls);
    // The atom was destroyed on the other thread, which removed it from the atom string table.
    EXPECT_FALSE(AtomStringImpl::lookUp(makeTestString(2).impl()));
}

TEST(WTF_CrossThreadCopier, TimeValues)
{
    static_assert(!CrossThreadCopier<Seconds>::IsNeeded);
    static_assert(!CrossThreadCopier<WallTime>::IsNeeded);
    static_assert(!CrossThreadCopier<MonotonicTime>::IsNeeded);
    static_assert(!CrossThreadCopier<MediaTime>::IsNeeded);
    static_assert(!CrossThreadCopier<Vector<std::optional<WallTime>>>::IsNeeded);

    EXPECT_EQ(crossThreadCopyIfNeeded(2_s), 2_s);
    auto wallTime = WallTime::fromRawSeconds(10);
    EXPECT_EQ(crossThreadCopyIfNeeded(wallTime), wallTime);
    MediaTime mediaTime { 3, 4 };
    EXPECT_EQ(crossThreadCopyIfNeeded(mediaTime), mediaTime);
}

} // namespace TestWebKitAPI
