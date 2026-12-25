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
#include <WebCore/VulkanUtilities.h>
#include <bit>

namespace TestWebKitAPI {
using namespace WebCore::Vulkan;

class VulkanHandlesTest : public ::testing::Test {
protected:
    void SetUp() override // NOLINT
    {
        initializeIfNeeded();
        m_device = Device::sharedDeviceIfExists();
        if (!m_device)
            GTEST_SKIP() << "No Vulkan device is available";
    }

    const Device* m_device { nullptr };
};

TEST_F(VulkanHandlesTest, ImageWithMemory)
{
    ImageCreateInfo imageInfo(VK_FORMAT_R8G8B8A8_UNORM, { 64, 64 }, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    auto image = Image::create(*m_device, imageInfo);
    ASSERT_TRUE(image) << resultString(image);

    auto requirements = image->memoryRequirements();
    EXPECT_GT(requirements.size, 0u);
    ASSERT_TRUE(requirements.memoryTypeBits);

    MemoryAllocateInfo allocationInfo(requirements.size, static_cast<uint32_t>(std::countr_zero(requirements.memoryTypeBits)));
    auto dedicatedInfo = allocationInfo.next<MemoryDedicatedAllocateInfo>(*image);
    auto memory = DeviceMemory::allocate(*m_device, allocationInfo);
    ASSERT_TRUE(memory) << resultString(memory);
    EXPECT_EQ(image->bindMemory(*memory), VK_SUCCESS);
}

TEST_F(VulkanHandlesTest, SemaphoreMove)
{
    auto semaphore = Semaphore::create(*m_device, { });
    ASSERT_TRUE(semaphore) << resultString(semaphore);
    auto handle = semaphore->ptr();
    EXPECT_TRUE(handle);

    // Moving transfers the ownership, so the handle is destroyed only once.
    Semaphore movedSemaphore(WTF::move(*semaphore));
    EXPECT_EQ(movedSemaphore.ptr(), handle);
    EXPECT_FALSE(*semaphore);

    // Move assignment destroys the replaced handle, and leaves the source empty.
    auto otherSemaphore = Semaphore::create(*m_device, { });
    ASSERT_TRUE(otherSemaphore) << resultString(otherSemaphore);
    auto otherHandle = otherSemaphore->ptr();
    movedSemaphore = WTF::move(*otherSemaphore);
    EXPECT_EQ(movedSemaphore.ptr(), otherHandle);
    EXPECT_FALSE(*otherSemaphore);
}

} // namespace TestWebKitAPI

#endif // USE(VULKAN)
