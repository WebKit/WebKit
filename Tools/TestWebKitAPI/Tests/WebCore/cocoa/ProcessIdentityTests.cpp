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

#if HAVE(TASK_IDENTITY_TOKEN)

#include "Test.h"
#include <WebCore/ProcessIdentity.h>
#include <mach/mach.h>

namespace TestWebKitAPI {
using namespace WebCore;

TEST(ProcessIdentityTest, CurrentProcessIsNotEmpty)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    EXPECT_TRUE(!!identity);
    EXPECT_NE(static_cast<task_id_token_t>(MACH_PORT_NULL), identity.taskIdToken());
}

TEST(ProcessIdentityTest, DefaultConstructedIsEmpty)
{
    ProcessIdentity identity;
    EXPECT_FALSE(!!identity);
    EXPECT_EQ(static_cast<task_id_token_t>(MACH_PORT_NULL), identity.taskIdToken());
}

TEST(ProcessIdentityTest, IdentityEqualsItself)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    EXPECT_TRUE(identity == identity);
    EXPECT_FALSE(identity != identity);
}

TEST(ProcessIdentityTest, CopyEqualsOriginal)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    ProcessIdentity copy = identity;

    EXPECT_TRUE(!!copy);
    EXPECT_TRUE(identity == copy);
    EXPECT_TRUE(copy == identity);
    EXPECT_FALSE(identity != copy);
    EXPECT_EQ(identity.taskIdToken(), copy.taskIdToken());
}

TEST(ProcessIdentityTest, AssignedEqualsOriginal)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    ProcessIdentity assigned;
    EXPECT_TRUE(identity != assigned);

    assigned = identity;
    EXPECT_TRUE(!!assigned);
    EXPECT_TRUE(identity == assigned);
    EXPECT_EQ(identity.taskIdToken(), assigned.taskIdToken());
}

TEST(ProcessIdentityTest, EmptyIdentitiesAreEqualToEachOther)
{
    ProcessIdentity empty;
    ProcessIdentity otherEmpty;
    EXPECT_TRUE(empty == otherEmpty);
    EXPECT_FALSE(empty != otherEmpty);
}

TEST(ProcessIdentityTest, NonEmptyIdentityDoesNotEqualEmptyIdentity)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    ProcessIdentity empty;

    EXPECT_FALSE(identity == empty);
    EXPECT_FALSE(empty == identity);
    EXPECT_TRUE(identity != empty);
    EXPECT_TRUE(empty != identity);
}

TEST(ProcessIdentityTest, DistinctIdentitiesDoNotCompareEqual)
{
    ProcessIdentity identity { ProcessIdentity::CurrentProcess };
    ProcessIdentity otherIdentity { ProcessIdentity::CurrentProcess };

    EXPECT_TRUE(!!identity);
    EXPECT_TRUE(!!otherIdentity);
    ASSERT_NE(identity.taskIdToken(), otherIdentity.taskIdToken());

    EXPECT_FALSE(identity == otherIdentity);
    EXPECT_TRUE(identity != otherIdentity);
}

} // namespace TestWebKitAPI

#endif // HAVE(TASK_IDENTITY_TOKEN)
