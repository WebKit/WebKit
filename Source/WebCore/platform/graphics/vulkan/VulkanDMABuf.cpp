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

#include "config.h"
#include "VulkanDMABuf.h"

#if USE(VULKAN) && USE(COORDINATED_GRAPHICS) && USE(LIBDRM)
#include "DMABufBufferAttributes.h"
#include <algorithm>
#include <array>
#include <bit>
#include <drm_fourcc.h>
#include <sys/stat.h>
#include <tuple>
#include <unistd.h>

namespace WebCore {
namespace Vulkan {

struct DRMFormat {
    uint32_t fourcc;
    VkFormat format;
    uint32_t bytesPerPixel;
};

// DRM FourCC names list components from the most significant byte (little endian).
static constexpr std::array<DRMFormat, 4> drmFormats { {
    { DRM_FORMAT_ARGB8888, VK_FORMAT_B8G8R8A8_UNORM, 4 },
    { DRM_FORMAT_XRGB8888, VK_FORMAT_B8G8R8A8_UNORM, 4 },
    { DRM_FORMAT_ABGR8888, VK_FORMAT_R8G8B8A8_UNORM, 4 },
    { DRM_FORMAT_XBGR8888, VK_FORMAT_R8G8B8A8_UNORM, 4 },
} };

static std::optional<DRMFormat> drmFormatForFourCC(uint32_t fourcc)
{
    for (const auto& drmFormat : drmFormats) {
        if (drmFormat.fourcc == fourcc)
            return drmFormat;
    }
    return std::nullopt;
}

VkFormat formatForDRMFourCC(uint32_t fourcc)
{
    auto drmFormat = drmFormatForFourCC(fourcc);
    return drmFormat ? drmFormat->format : VK_FORMAT_UNDEFINED;
}

// Images with DRM format modifiers have up to four memory planes.
static constexpr size_t maxMemoryPlaneCount = 4;

static bool planesShareDMABuf(std::span<const UnixFileDescriptor> fds)
{
    //
    // Planes of one DMA-BUF have distinct descriptors, so compare the inodes, which
    // are unique per DMA-BUF since Linux 5.3. Before, all DMA-BUFs shared one
    // inode, which is harmless because only the first descriptor is imported.
    //
    struct stat firstStat;
    if (fstat(fds[0].value(), &firstStat) == -1)
        return false;

    return std::ranges::all_of(fds.subspan(1), [&firstStat](const auto& fd) -> bool {
        struct stat planeStat;
        return !fstat(fd.value(), &planeStat) && planeStat.st_dev == firstStat.st_dev && planeStat.st_ino == firstStat.st_ino;
    });
}

Result<DMABufImage> DMABufImage::importForRendering(const Device& device, const DMABufBufferAttributes& attributes, uint64_t modifier)
{
    if (!device.supportsDMABufSharing())
        return makeUnexpected(VK_ERROR_EXTENSION_NOT_PRESENT);

    auto planeCount = attributes.fds.size();
    if (!planeCount || planeCount > maxMemoryPlaneCount || attributes.offsets.size() != planeCount || attributes.strides.size() != planeCount)
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    if (!planesShareDMABuf(attributes.fds.span()))
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    // The planes must start within the DMA-BUF. Seeking to the end of a DMA-BUF reports its size without moving the offset.
    auto bufferSize = lseek(attributes.fds[0].value(), 0, SEEK_END);
    if (bufferSize <= 0 || std::ranges::any_of(attributes.offsets, [bufferSize](uint32_t offset) { return offset >= static_cast<uint64_t>(bufferSize); }))
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    auto drmFormat = drmFormatForFourCC(attributes.fourcc.value);
    if (!drmFormat)
        return makeUnexpected(VK_ERROR_FORMAT_NOT_SUPPORTED);
    auto format = drmFormat->format;

    // The buffer must have the planes of the modifier and a size that the device can import.
    auto limits = device.dmaBufImportLimits(format, modifier, dmaBufRenderingImageUsage);
    if (!limits)
        return makeUnexpected(VK_ERROR_FORMAT_NOT_SUPPORTED);
    if (limits->planeCount != planeCount || attributes.size.isEmpty() || static_cast<uint32_t>(attributes.size.width()) > limits->maxExtent.width || static_cast<uint32_t>(attributes.size.height()) > limits->maxExtent.height)
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    // The color plane must fit in the DMA-BUF. The driver knows the sizes of the other planes, which only need to start within it.
    uint64_t width = attributes.size.width();
    uint64_t height = attributes.size.height();
    if (attributes.strides[0] < width * drmFormat->bytesPerPixel || attributes.offsets[0] + attributes.strides[0] * height > static_cast<uint64_t>(bufferSize))
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    Vector<VkSubresourceLayout, maxMemoryPlaneCount> planeLayouts(planeCount, [&attributes](size_t i) {
        VkSubresourceLayout layout { };
        layout.offset = attributes.offsets[i];
        layout.rowPitch = attributes.strides[i];
        return layout;
    });

    VkExtent2D extent { static_cast<uint32_t>(attributes.size.width()), static_cast<uint32_t>(attributes.size.height()) };
    ImageCreateInfo imageInfo(format, extent, VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT, dmaBufRenderingImageUsage);
    auto externalInfo = imageInfo.next<ExternalMemoryImageCreateInfo>(VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT);
    auto modifierInfo = externalInfo.next<ImageDRMFormatModifierExplicitCreateInfo>(modifier, planeLayouts.span());

    auto image = Image::create(device, imageInfo);
    if (!image)
        return makeUnexpected(image.error());

    MemoryFDProperties fdProperties;
    if (auto result = device.fillMemoryFDProperties(VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, attributes.fds[0].value(), fdProperties); result != VK_SUCCESS)
        return makeUnexpected(result);

    auto requirements = image->memoryRequirements();
    auto memoryTypeBits = requirements.memoryTypeBits & fdProperties->memoryTypeBits;
    if (!memoryTypeBits || requirements.size > static_cast<uint64_t>(bufferSize))
        return makeUnexpected(VK_ERROR_INVALID_EXTERNAL_HANDLE);

    // A successful import takes ownership of the descriptor, so pass a duplicate.
    auto fd = attributes.fds[0].duplicate();
    if (!fd)
        return makeUnexpected(VK_ERROR_TOO_MANY_OBJECTS);

    MemoryAllocateInfo allocationInfo(requirements.size, static_cast<uint32_t>(std::countr_zero(memoryTypeBits)));
    auto dedicatedInfo = allocationInfo.next<MemoryDedicatedAllocateInfo>(*image);
    auto importInfo = dedicatedInfo.next<ImportMemoryFDInfo>(VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, fd.value());

    auto memory = DeviceMemory::allocate(device, allocationInfo);
    if (!memory)
        return makeUnexpected(memory.error());

    // The memory owns the descriptor now.
    std::ignore = fd.release();

    if (auto result = image->bindMemory(*memory); result != VK_SUCCESS)
        return makeUnexpected(result);

    return DMABufImage { WTF::move(*memory), WTF::move(*image), requirements.size, format };
}

} // namespace Vulkan
} // namespace WebCore

#endif // USE(VULKAN) && USE(COORDINATED_GRAPHICS) && USE(LIBDRM)
