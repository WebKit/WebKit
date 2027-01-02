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

#include "Helpers/Test.h"
#include <WebCore/Cookie.h>
#include <wtf/HashSet.h>

namespace TestWebKitAPI {

TEST(Cookie, HashWithNullStrings)
{
    WebCore::Cookie cookie;
    cookie.secure = true;
    ASSERT_TRUE(cookie.name.isNull());
    ASSERT_TRUE(cookie.domain.isNull());
    ASSERT_TRUE(cookie.path.isNull());
    ASSERT_FALSE(cookie.isNull());

    // Must not crash on null strings.
    auto hash = cookie.hash();

    WebCore::Cookie copy = cookie;
    EXPECT_TRUE(cookie == copy);
    EXPECT_EQ(hash, copy.hash());
}

TEST(Cookie, HashOfNullAndEmptyStringsAgrees)
{
    WebCore::Cookie nullFields;
    nullFields.secure = true;

    WebCore::Cookie emptyFields;
    emptyFields.name = emptyString();
    emptyFields.domain = emptyString();
    emptyFields.path = emptyString();
    emptyFields.secure = true;

    // Cookie::operator== follows String equality, which distinguishes null from empty. The hash
    // does not, which is fine because unequal cookies are allowed to share a hash.
    EXPECT_FALSE(nullFields == emptyFields);
    EXPECT_EQ(nullFields.hash(), emptyFields.hash());
}

TEST(Cookie, HashDiffersForDifferentKeys)
{
    WebCore::Cookie a;
    a.name = "a"_s;
    a.domain = "example.com"_s;
    a.path = "/"_s;

    WebCore::Cookie b = a;
    b.name = "b"_s;
    EXPECT_NE(a.hash(), b.hash());

    WebCore::Cookie secure = a;
    secure.secure = true;
    EXPECT_NE(a.hash(), secure.hash());
}

TEST(Cookie, HashSetWithNullStrings)
{
    HashSet<WebCore::Cookie> cookies;

    WebCore::Cookie nameless;
    nameless.domain = "example.com"_s;
    nameless.path = "/"_s;
    nameless.value = "value"_s;
    EXPECT_TRUE(cookies.add(nameless).isNewEntry);
    EXPECT_FALSE(cookies.add(nameless).isNewEntry);

    WebCore::Cookie nullDomain;
    nullDomain.name = "name"_s;
    EXPECT_TRUE(cookies.add(nullDomain).isNewEntry);

    EXPECT_EQ(cookies.size(), 2u);
    EXPECT_TRUE(cookies.contains(nameless));
    EXPECT_TRUE(cookies.contains(nullDomain));
}

} // namespace TestWebKitAPI
