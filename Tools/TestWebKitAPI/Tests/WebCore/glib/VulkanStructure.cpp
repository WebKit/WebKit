/*
 * Copyright (C) 2026 Igalia S.L.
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

#if USE(VULKAN)
#include "Helpers/Test.h"
#include <WebCore/VulkanStructure.h>

namespace TestWebKitAPI {
using namespace WebCore::Vulkan;

struct First : Structure<VkPhysicalDeviceProperties2, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2> { };
struct Second : Structure<VkPhysicalDeviceIDProperties, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES> { };
struct Third : Structure<VkPhysicalDeviceDrmPropertiesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT> { };
struct Fourth : Structure<VkPhysicalDeviceDriverProperties, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES> { };

static const void* nextOf(const auto& structure)
{
    return structure->pNext;
}

TEST(VulkanStructure, NextBuildsChain)
{
    First first;
    auto second = first.next<Second>();
    auto third = second.next<Third>();
    auto fourth = third.next<Fourth>();

    EXPECT_EQ(first->sType, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    EXPECT_EQ(fourth->sType, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES);
    EXPECT_EQ(nextOf(first), second.ptr());
    EXPECT_EQ(nextOf(second), third.ptr());
    EXPECT_EQ(nextOf(third), fourth.ptr());
    EXPECT_EQ(nextOf(fourth), nullptr);
}

TEST(VulkanStructure, MoveKeepsChain)
{
    First first;
    auto second = first.next<Second>();
    auto third = second.next<Third>();

    // Moving a structure in the middle updates both of its neighbors.
    Second movedSecond(WTF::move(second));
    EXPECT_EQ(nextOf(first), movedSecond.ptr());
    EXPECT_EQ(nextOf(movedSecond), third.ptr());
    EXPECT_EQ(nextOf(second), nullptr);

    // Moving the tail updates the structure before it.
    Third movedThird(WTF::move(third));
    EXPECT_EQ(nextOf(movedSecond), movedThird.ptr());

    // Moving the head keeps pointing to the rest of the chain.
    First movedFirst(WTF::move(first));
    EXPECT_EQ(nextOf(movedFirst), movedSecond.ptr());
    EXPECT_EQ(nextOf(first), nullptr);

    // A further structure appended after moves joins the same chain.
    auto fourth = movedThird.next<Fourth>();
    EXPECT_EQ(nextOf(movedThird), fourth.ptr());
}

TEST(VulkanStructure, DestructionUnlinks)
{
    First first;
    {
        auto second = first.next<Second>();
        EXPECT_EQ(nextOf(first), second.ptr());
    }
    EXPECT_EQ(nextOf(first), nullptr);

    Second second;
    Third third;
    {
        First head;
        head.chain(second);
        second.chain(third);
    }

    // The remaining structures must not refer to the destroyed one.
    Second movedSecond(WTF::move(second));
    EXPECT_EQ(nextOf(movedSecond), third.ptr());
}

TEST(VulkanStructure, DestructionJoinsNeighbors)
{
    First first;
    Third third;
    {
        Second second;
        first.chain(second);
        second.chain(third);
    }
    EXPECT_EQ(nextOf(first), third.ptr());
}

TEST(VulkanStructure, ChainMovesStructureFromOtherChain)
{
    First first;
    First other;
    Second second;
    first.chain(second);
    EXPECT_EQ(nextOf(first), second.ptr());

    // Chaining a structure takes it out of the chain it was in.
    other.chain(second);
    EXPECT_EQ(nextOf(other), second.ptr());
    EXPECT_EQ(nextOf(first), nullptr);
}

TEST(VulkanStructure, ConstStructuresStayChained)
{
    First first;
    const auto second = first.next<Second>();

    First movedFirst(WTF::move(first));
    EXPECT_EQ(nextOf(movedFirst), second.ptr());

    // A const structure gets its "pNext" updated when the structure after it changes.
    Second middle;
    Third last;
    middle.chain(last);
    {
        const Second constMiddle(WTF::move(middle));
        EXPECT_EQ(nextOf(constMiddle), last.ptr());
        {
            Third movedLast(WTF::move(last));
            EXPECT_EQ(nextOf(constMiddle), movedLast.ptr());
        }
        EXPECT_EQ(nextOf(constMiddle), nullptr);
    }
}

} // namespace TestWebKitAPI

#endif // USE(VULKAN)
