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
#include <wtf/SignedPtr.h>

#include "RefLogger.h"
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>

namespace TestWebKitAPI {

static constexpr uintptr_t testTag = 0x5167;

using TestSignedPtr = WTF::SignedPtr<RefLogger, testTag>;
using TestSignedPtrTraits = SignedPtrTraits<RefLogger, testTag>;

TEST(WTF_SignedPtr, Basic)
{
    RefLogger a("a");

    TestSignedPtr empty;
    EXPECT_EQ(nullptr, empty.get());
    EXPECT_TRUE(!empty);
    EXPECT_FALSE(static_cast<bool>(empty));

    TestSignedPtr ptr(&a);
    EXPECT_EQ(&a, ptr.get());
    EXPECT_EQ(&a, &*ptr);
    EXPECT_EQ(&a.name, &ptr->name);
    EXPECT_FALSE(!ptr);
    EXPECT_TRUE(static_cast<bool>(ptr));
}

TEST(WTF_SignedPtr, ConstructFromNullRawPointer)
{
    RefLogger* null = nullptr;
    TestSignedPtr ptr(null);
    EXPECT_EQ(nullptr, ptr.get());
    EXPECT_TRUE(!ptr);
}

TEST(WTF_SignedPtr, SetNull)
{
    RefLogger a("a");

    {
        TestSignedPtr ptr(&a);
        ptr.set(nullptr);
        EXPECT_EQ(nullptr, ptr.get());
        EXPECT_TRUE(!ptr);
        EXPECT_FALSE(static_cast<bool>(ptr));
    }

    {
        TestSignedPtr ptr(&a);
        ptr.clear();
        EXPECT_EQ(nullptr, ptr.get());
        EXPECT_TRUE(!ptr);
    }

    {
        TestSignedPtr ptr(&a);
        ptr = nullptr;
        EXPECT_EQ(nullptr, ptr.get());
        EXPECT_TRUE(!ptr);
    }

    {
        TestSignedPtr ptr(&a);
        EXPECT_EQ(&a, ptr.exchange(nullptr));
        EXPECT_EQ(nullptr, ptr.get());
        EXPECT_TRUE(!ptr);
    }
}

TEST(WTF_SignedPtr, Swap)
{
    RefLogger a("a");
    RefLogger b("b");

    TestSignedPtr p1(&a);
    TestSignedPtr p2(&b);
    p1.swap(p2);
    EXPECT_EQ(&b, p1.get());
    EXPECT_EQ(&a, p2.get());

    TestSignedPtr empty;
    p1.swap(empty);
    EXPECT_EQ(nullptr, p1.get());
    EXPECT_EQ(&b, empty.get());
}

TEST(WTF_SignedPtr, Equality)
{
    RefLogger a("a");
    RefLogger b("b");

    EXPECT_TRUE(TestSignedPtr(&a) == TestSignedPtr(&a));
    EXPECT_FALSE(TestSignedPtr(&a) == TestSignedPtr(&b));
    EXPECT_FALSE(TestSignedPtr(&a) == TestSignedPtr());
    EXPECT_TRUE(TestSignedPtr() == TestSignedPtr(nullptr));

    EXPECT_FALSE(TestSignedPtrTraits::isHashTableDeletedValue(TestSignedPtr(&a)));
    EXPECT_FALSE(TestSignedPtrTraits::isHashTableDeletedValue(TestSignedPtr()));
    EXPECT_TRUE(TestSignedPtrTraits::isHashTableDeletedValue(TestSignedPtrTraits::hashTableDeletedValue()));

    {
        Ref<RefLogger, TestSignedPtrTraits> refA1(a);
        Ref<RefLogger, TestSignedPtrTraits> refA2(a);
        Ref<RefLogger, TestSignedPtrTraits> refB(b);
        EXPECT_TRUE(refA1 == refA2);
        EXPECT_FALSE(refA1 == refB);
    }
    EXPECT_STREQ("ref(a) ref(a) ref(b) deref(b) deref(a) deref(a) ", takeLogStr().c_str());
}

TEST(WTF_SignedPtr, RefPtr)
{
    RefLogger a("a");
    RefLogger b("b");

    {
        RefPtr<RefLogger, TestSignedPtrTraits> ptr(&a);
        EXPECT_EQ(&a, ptr.get());
        ptr = nullptr;
        EXPECT_EQ(nullptr, ptr.get());
        EXPECT_FALSE(ptr);
    }
    EXPECT_STREQ("ref(a) deref(a) ", takeLogStr().c_str());

    {
        RefPtr<RefLogger, TestSignedPtrTraits> ptr(&a);
        RefPtr<RefLogger, TestSignedPtrTraits> other = WTF::move(ptr);
        SUPPRESS_USE_AFTER_MOVE EXPECT_EQ(nullptr, ptr.get());
        EXPECT_EQ(&a, other.get());
    }
    EXPECT_STREQ("ref(a) deref(a) ", takeLogStr().c_str());

    {
        RefPtr<RefLogger, TestSignedPtrTraits> ptr(&a);
        log() << "| ";
        ptr = &b;
        EXPECT_EQ(&b, ptr.get());
        log() << "| ";
    }
    EXPECT_STREQ("ref(a) | ref(b) deref(a) | deref(b) ", takeLogStr().c_str());
}

TEST(WTF_SignedPtr, Ref)
{
    RefLogger a("a");

    {
        Ref<RefLogger, TestSignedPtrTraits> ref(a);
        EXPECT_EQ(&a, ref.ptr());
        EXPECT_EQ(&a.name, &ref->name);
    }
    EXPECT_STREQ("ref(a) deref(a) ", takeLogStr().c_str());
}

} // namespace TestWebKitAPI
