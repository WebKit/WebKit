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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if USE(VULKAN) && USE(COORDINATED_GRAPHICS) && USE(LIBDRM)
#include "VulkanTypes.h"

namespace WebCore {

class DMABufBufferAttributes;

namespace Vulkan {

//
// Usage of images imported from DMA-BUFs to render into them. Skia requires
// every image it wraps to support transfers.
//
constexpr VkImageUsageFlags dmaBufRenderingImageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
    | VK_IMAGE_USAGE_SAMPLED_BIT
    | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
    | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

// Returns VK_FORMAT_UNDEFINED for DRM FourCC codes without a matching format.
[[nodiscard]] VkFormat formatForDRMFourCC(uint32_t fourcc);

//
// An image imported from a DMA-BUF, together with the memory it is bound to.
// All the memory planes of the buffer must be in the same DMA-BUF, at their
// respective offsets.
//
struct DMABufImage {
    //
    // The modifier must be the actual one of the buffer, which can differ from
    // the one in the attributes when the buffer was allocated without explicit
    // modifiers.
    //
    [[nodiscard]] static Result<DMABufImage> importForRendering(const Device&, const DMABufBufferAttributes&, uint64_t modifier);

    // Declared first, so that the image is destroyed before its memory is freed.
    DeviceMemory memory;
    Image image;
    VkDeviceSize memorySize { 0 };
    VkFormat format { VK_FORMAT_UNDEFINED };
};

} // namespace Vulkan
} // namespace WebCore

#endif // USE(VULKAN) && USE(COORDINATED_GRAPHICS) && USE(LIBDRM)
