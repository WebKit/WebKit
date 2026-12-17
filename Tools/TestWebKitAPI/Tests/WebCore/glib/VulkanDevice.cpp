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
#include <algorithm>
#include <atomic>
#include <wtf/Threading.h>
#include <wtf/Vector.h>

namespace TestWebKitAPI {
using namespace WebCore;
using namespace WebCore::Vulkan;

TEST(VulkanDevice, SharedBetweenThreads)
{
    initializeIfNeeded();
    auto* device = Device::sharedDeviceIfExists();
    if (!device)
        GTEST_SKIP() << "No Vulkan device is available";

    EXPECT_TRUE(device->physicalDevice());

    auto queueFamilies = device->physicalDevice().queueFamilies();
    ASSERT_LT(device->queueFamilyIndex(), queueFamilies.size());
    EXPECT_TRUE(queueFamilies[device->queueFamilyIndex()].queueFlags & VK_QUEUE_GRAPHICS_BIT);

    EXPECT_TRUE(std::ranges::any_of(device->enabledExtensions(), [](const ASCIICString& name) {
        return UTF8CStringView::unsafeFromUTF8(name.data()) == UTF8CStringView::unsafeFromUTF8(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME);
    }));

    // Other threads see the same device and share its queue.
    std::atomic<unsigned> successfulWaits { 0 };
    auto threads = Vector<Ref<Thread>>(4, [&](size_t) {
        return Thread::create("VulkanDeviceTest"_s, [&] {
            auto* threadDevice = Device::sharedDeviceIfExists();
            EXPECT_EQ(threadDevice, device);
            if (!threadDevice)
                return;
            Locker locker { threadDevice->queueLock() };
            if (threadDevice->dispatchTable().vkQueueWaitIdle(threadDevice->queue().ptr()) == VK_SUCCESS)
                ++successfulWaits;
        });
    });
    for (auto& thread : threads)
        thread->waitForCompletion();
    EXPECT_EQ(successfulWaits, threads.size());
}

} // namespace TestWebKitAPI

#endif // USE(VULKAN)
