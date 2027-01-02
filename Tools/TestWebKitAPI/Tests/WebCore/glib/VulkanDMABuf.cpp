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

#if USE(VULKAN) && USE(GBM) && USE(LIBDRM)
#include "Helpers/Test.h"
#include <WebCore/DMABufBufferAttributes.h>
#include <WebCore/GBMDevice.h>
#include <WebCore/VulkanDMABuf.h>
#include <WebCore/VulkanUtilities.h>
#include <drm_fourcc.h>
#include <gbm.h>
#include <poll.h>
#include <wtf/Scope.h>
#include <wtf/text/MakeString.h>

namespace TestWebKitAPI {
using namespace WebCore;
using namespace WebCore::Vulkan;

class VulkanDMABufTest : public ::testing::Test {
protected:
    void SetUp() override // NOLINT
    {
        initializeIfNeeded();
        m_device = Device::sharedDeviceIfExists();
        if (!m_device || !m_device->supportsDMABufSharing())
            GTEST_SKIP() << "Vulkan DMA-BUF sharing is not available";

        // Allocate buffers with the render node of the Vulkan device.
        PhysicalDeviceProperties properties;
        auto drmProperties = properties.next<PhysicalDeviceDRMProperties>();
        m_device->physicalDevice().fillProperties(properties);
        if (!drmProperties->hasRender)
            GTEST_SKIP() << "The Vulkan device does not have a DRM render node";

        m_gbmDevice = GBMDevice::create(makeUTF8CString(makeString("/dev/dri/renderD"_s, drmProperties->renderMinor)));
        if (!m_gbmDevice)
            GTEST_SKIP() << "Cannot open the DRM render node of the Vulkan device";
    }

    struct Buffer {
        DMABufBufferAttributes attributes;
        uint64_t modifier { DRM_FORMAT_MOD_INVALID };
    };

    std::optional<Buffer> createBuffer(uint32_t fourcc, const Vector<uint64_t>& modifiers)
    {
        auto* bo = gbm_bo_create_with_modifiers2(m_gbmDevice->device(), 64, 64, fourcc, modifiers.span().data(), modifiers.size(), GBM_BO_USE_RENDERING);
        if (!bo)
            return std::nullopt;

        auto attributes = DMABufBufferAttributes::fromGBMBufferObject(bo);
        uint64_t modifier = gbm_bo_get_modifier(bo);
        gbm_bo_destroy(bo);
        if (!attributes)
            return std::nullopt;
        return Buffer { WTF::move(*attributes), modifier };
    }

    std::optional<Buffer> createImportableBuffer()
    {
        return createBuffer(DRM_FORMAT_ARGB8888, m_device->importableDRMFormatModifiers(VK_FORMAT_B8G8R8A8_UNORM, dmaBufRenderingImageUsage));
    }

    static void appendPlane(Buffer& buffer, UnixFileDescriptor&& fd)
    {
        buffer.attributes.fds.append(WTF::move(fd));
        buffer.attributes.offsets.append(0);
        buffer.attributes.strides.append(buffer.attributes.strides[0]);
    }

    const Device* m_device { nullptr };
    RefPtr<GBMDevice> m_gbmDevice;
};

TEST(VulkanDMABuf, FormatForDRMFourCC)
{
    EXPECT_EQ(formatForDRMFourCC(DRM_FORMAT_ARGB8888), VK_FORMAT_B8G8R8A8_UNORM);
    EXPECT_EQ(formatForDRMFourCC(DRM_FORMAT_XRGB8888), VK_FORMAT_B8G8R8A8_UNORM);
    EXPECT_EQ(formatForDRMFourCC(DRM_FORMAT_ABGR8888), VK_FORMAT_R8G8B8A8_UNORM);
    EXPECT_EQ(formatForDRMFourCC(DRM_FORMAT_XBGR8888), VK_FORMAT_R8G8B8A8_UNORM);
    EXPECT_EQ(formatForDRMFourCC(DRM_FORMAT_NV12), VK_FORMAT_UNDEFINED);
}

TEST_F(VulkanDMABufTest, ImportGBMBuffer)
{
    auto modifiers = m_device->importableDRMFormatModifiers(VK_FORMAT_B8G8R8A8_UNORM, dmaBufRenderingImageUsage);
    ASSERT_FALSE(modifiers.isEmpty());

    auto buffer = createBuffer(DRM_FORMAT_ARGB8888, modifiers);
    ASSERT_TRUE(buffer);
    EXPECT_TRUE(modifiers.contains(buffer->modifier));

    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_TRUE(image) << resultString(image);
    EXPECT_TRUE(image->image);
    EXPECT_TRUE(image->memory);
    EXPECT_GT(image->memorySize, 0u);
    EXPECT_EQ(image->format, VK_FORMAT_B8G8R8A8_UNORM);
}

TEST_F(VulkanDMABufTest, ImportRejectsPlanesInSeparateBuffers)
{
    auto buffer = createImportableBuffer();
    auto otherBuffer = createImportableBuffer();
    ASSERT_TRUE(buffer && otherBuffer);

    appendPlane(*buffer, WTF::move(otherBuffer->attributes.fds[0]));

    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ImportRejectsWrongPlaneCount)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    // Add a plane that the modifier does not have, in the same DMA-BUF.
    appendPlane(*buffer, buffer->attributes.fds[0].duplicate());

    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ImportRejectsInvalidSize)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    buffer->attributes.size = { 0, 64 };
    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ImportRejectsPlaneOutsideBuffer)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    buffer->attributes.offsets[0] = std::numeric_limits<uint32_t>::max();
    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ImportRejectsStrideOutsideBuffer)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    buffer->attributes.strides[0] = std::numeric_limits<uint32_t>::max();
    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ImportRejectsUnknownFormat)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    buffer->attributes.fourcc = fourcc_code('W', 'K', 'I', 'T');
    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_FORMAT_NOT_SUPPORTED);
}

TEST_F(VulkanDMABufTest, ImportRejectsUnsupportedModifier)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, DRM_FORMAT_MOD_INVALID);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_FORMAT_NOT_SUPPORTED);
}

TEST_F(VulkanDMABufTest, ImportRejectsSizeBeyondLimits)
{
    auto buffer = createImportableBuffer();
    ASSERT_TRUE(buffer);

    auto limits = m_device->dmaBufImportLimits(VK_FORMAT_B8G8R8A8_UNORM, buffer->modifier, dmaBufRenderingImageUsage);
    ASSERT_TRUE(limits);
    buffer->attributes.size = { static_cast<int>(limits->maxExtent.width + 1), 64 };
    auto image = DMABufImage::importForRendering(*m_device, buffer->attributes, buffer->modifier);
    ASSERT_FALSE(image);
    EXPECT_EQ(image.error(), VK_ERROR_INVALID_EXTERNAL_HANDLE);
}

TEST_F(VulkanDMABufTest, ExchangeSyncFiles)
{
    auto signalSemaphore = Semaphore::createExportable(*m_device);
    ASSERT_TRUE(signalSemaphore) << resultString(signalSemaphore);

    // Exporting a sync file needs a pending signal operation.
    const auto& dispatchTable = m_device->dispatchTable();
    VkSemaphore signalHandle = signalSemaphore->ptr();
    VkSubmitInfo signalSubmit { };
    signalSubmit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    signalSubmit.signalSemaphoreCount = 1;
    signalSubmit.pSignalSemaphores = &signalHandle;
    {
        Locker locker { m_device->queueLock() };
        ASSERT_EQ(dispatchTable.vkQueueSubmit(m_device->queue().ptr(), 1, &signalSubmit, VK_NULL_HANDLE), VK_SUCCESS);
    }

    auto syncFile = signalSemaphore->exportSyncFile();
    ASSERT_TRUE(syncFile) << resultString(syncFile);

    // A null descriptor means already signaled, which can still be imported.
    if (*syncFile) {
        struct pollfd fds = { syncFile->value(), POLLIN, 0 };
        EXPECT_EQ(poll(&fds, 1, 5000), 1);
    }

    auto waitSemaphore = Semaphore::create(*m_device, { });
    ASSERT_TRUE(waitSemaphore) << resultString(waitSemaphore);
    ASSERT_EQ(waitSemaphore->importSyncFile(WTF::move(*syncFile)), VK_SUCCESS);

    VkSemaphore waitHandle = waitSemaphore->ptr();
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo waitSubmit { };
    waitSubmit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    waitSubmit.waitSemaphoreCount = 1;
    waitSubmit.pWaitSemaphores = &waitHandle;
    waitSubmit.pWaitDstStageMask = &waitStage;
    Locker locker { m_device->queueLock() };
    EXPECT_EQ(dispatchTable.vkQueueSubmit(m_device->queue().ptr(), 1, &waitSubmit, VK_NULL_HANDLE), VK_SUCCESS);
    EXPECT_EQ(dispatchTable.vkQueueWaitIdle(m_device->queue().ptr()), VK_SUCCESS);
}

} // namespace TestWebKitAPI

#endif // USE(VULKAN) && USE(GBM) && USE(LIBDRM)
