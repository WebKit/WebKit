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

#if USE(VULKAN)
#include "VulkanHandle.h"
#include "VulkanStructure.h"
#include <expected>
#include <wtf/Lock.h>
#include <wtf/text/CString.h>
#include <wtf/text/UTF8CStringView.h>
#include <wtf/text/WTFString.h>
#include <wtf/unix/UnixFileDescriptor.h>

namespace WebCore {

class PlatformDisplay;

namespace Vulkan {

template <typename Type>
using Result = std::expected<Type, VkResult>;

struct ApplicationInfo : Structure<VkApplicationInfo, VK_STRUCTURE_TYPE_APPLICATION_INFO> {
    ApplicationInfo(UTF8CStringView applicationName LIFETIME_BOUND, uint32_t apiVersion = VK_API_VERSION_1_3);
};

struct InstanceCreateInfo : Structure<VkInstanceCreateInfo, VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO> {
    InstanceCreateInfo(const ApplicationInfo& applicationInfo LIFETIME_BOUND, std::span<const char* const> enabledLayers LIFETIME_BOUND = { }, std::span<const char* const> enabledExtensions LIFETIME_BOUND = { });
};

using QueueFamilyProperties = VkQueueFamilyProperties;

struct DeviceQueueCreateInfo : Structure<VkDeviceQueueCreateInfo, VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO> {
    DeviceQueueCreateInfo(uint32_t familyIndex, std::span<const float> queuePriorities);
};

struct PhysicalDeviceProperties : Structure<VkPhysicalDeviceProperties2, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2> {
    const VkPhysicalDeviceProperties* LIFETIME_BOUND operator->() const { return &ptr()->properties; }
    VkPhysicalDeviceProperties* LIFETIME_BOUND operator->() { return &ptr()->properties; }
};

struct PhysicalDeviceDRMProperties : Structure<VkPhysicalDeviceDrmPropertiesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT> {
};

struct PhysicalDeviceIDProperties : Structure<VkPhysicalDeviceIDProperties, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES> {
    std::span<const uint8_t> deviceUUID() const;
    std::span<const uint8_t> driverUUID() const;
};

struct FormatProperties : Structure<VkFormatProperties2, VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2> {
};

struct DRMFormatModifierPropertiesList : Structure<VkDrmFormatModifierPropertiesListEXT, VK_STRUCTURE_TYPE_DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT> {
};

struct PhysicalDeviceImageFormatInfo : Structure<VkPhysicalDeviceImageFormatInfo2, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2> {
    PhysicalDeviceImageFormatInfo(VkFormat, VkImageTiling, VkImageUsageFlags);
};

struct PhysicalDeviceExternalImageFormatInfo : Structure<VkPhysicalDeviceExternalImageFormatInfo, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO> {
    explicit PhysicalDeviceExternalImageFormatInfo(VkExternalMemoryHandleTypeFlagBits);
};

struct PhysicalDeviceImageDRMFormatModifierInfo : Structure<VkPhysicalDeviceImageDrmFormatModifierInfoEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT> {
    explicit PhysicalDeviceImageDRMFormatModifierInfo(uint64_t modifier);
};

struct ImageFormatProperties : Structure<VkImageFormatProperties2, VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2> {
};

struct ExternalImageFormatProperties : Structure<VkExternalImageFormatProperties, VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES> {
    VkExternalMemoryFeatureFlags features() const { return value().externalMemoryProperties.externalMemoryFeatures; }
};

struct PhysicalDeviceExternalSemaphoreInfo : Structure<VkPhysicalDeviceExternalSemaphoreInfo, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO> {
    explicit PhysicalDeviceExternalSemaphoreInfo(VkExternalSemaphoreHandleTypeFlagBits);
};

struct ExternalSemaphoreProperties : Structure<VkExternalSemaphoreProperties, VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES> {
};

struct PhysicalDevice : BorrowedHandle<VkPhysicalDevice> {
    void fillProperties(PhysicalDeviceProperties&) const;
    void fillFormatProperties(VkFormat, FormatProperties&) const;
    [[nodiscard]] VkResult fillImageFormatProperties(const PhysicalDeviceImageFormatInfo&, ImageFormatProperties&) const;
    void fillExternalSemaphoreProperties(const PhysicalDeviceExternalSemaphoreInfo&, ExternalSemaphoreProperties&) const;
    Vector<QueueFamilyProperties> queueFamilies() const;
    [[nodiscard]] Result<Vector<VkExtensionProperties>> availableExtensions() const;

    //
    // Returns the device extensions to enable, besides VK_KHR_external_memory_fd,
    // for DMA-BUF sharing, or nothing when the device does not support it.
    //
    [[nodiscard]] Vector<const char*> dmaBufSharingExtensions() const;
};

struct Queue : BorrowedHandle<VkQueue> {
    using BorrowedHandle::BorrowedHandle;
};

struct DeviceCreateInfo : Structure<VkDeviceCreateInfo, VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO> {
    DeviceCreateInfo(const DeviceQueueCreateInfo&, std::span<const char* const> enabledExtensions = { });
};

struct MemoryFDProperties : Structure<VkMemoryFdPropertiesKHR, VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR> {
};

struct Device : Handle<VkDevice> {
    [[nodiscard]] static Result<Device> create(const PhysicalDevice&, const DeviceCreateInfo&);
    ~Device();

    Device(Device&& other) { swap(other); }
    Device& operator=(Device&& other) { swap(other); return *this; }

    // The queue lock stays with each device, so it is not swapped.
    void swap(Device&);

    static void setSharedDevice(Device&&);
    // The shared device is const, so that nothing moves it while handles point to it.
    [[nodiscard]] static const Device* sharedDeviceIfExists();
    [[nodiscard]] static const Device& sharedDevice();

    const PhysicalDevice& physicalDevice() const LIFETIME_BOUND { return m_physicalDevice; }
    const Vector<ASCIICString>& enabledExtensions() const LIFETIME_BOUND { return m_enabledExtensions; }
    [[nodiscard]] bool hasEnabledExtension(const char* const extensionName) const;

    uint32_t queueFamilyIndex() const { return m_queueFamilyIndex; }
    const Queue& queue() const LIFETIME_BOUND WTF_REQUIRES_LOCK(m_queueLock) { return m_queue; }

    // Also hold it around vkDeviceWaitIdle(), which uses the queue too.
    Lock& queueLock() const LIFETIME_BOUND WTF_RETURNS_LOCK(m_queueLock) { return m_queueLock; }

    //
    // Whether images can be imported from DMA-BUFs with explicit DRM format
    // modifiers, handed over to other queue families, and synchronized with
    // other processes through semaphores exchanged as sync files.
    //
    [[nodiscard]] bool supportsDMABufSharing() const { return m_supportsDMABufSharing; }

    //
    // Returns the DRM format modifiers with which images of the given format and
    // usage can be imported from DMA-BUFs. Modifiers with several memory planes,
    // for example the ones that carry compression metadata, are included.
    //
    [[nodiscard]] Vector<uint64_t> importableDRMFormatModifiers(VkFormat, VkImageUsageFlags) const;

    struct DMABufImportLimits {
        uint32_t planeCount { 0 };
        VkExtent3D maxExtent { };
    };
    [[nodiscard]] std::optional<DMABufImportLimits> dmaBufImportLimits(VkFormat, uint64_t modifier, VkImageUsageFlags) const;

    [[nodiscard]] VkResult fillMemoryFDProperties(VkExternalMemoryHandleTypeFlagBits, int fd, MemoryFDProperties&) const;

    // The per-device dispatch table from volk, to call device functions without
    // the global device prototypes (see VulkanVolk.h).
    const VolkDeviceTable& dispatchTable() const LIFETIME_BOUND { return m_dispatchTable; }

private:
    Device(VkDevice, const PhysicalDevice&, const DeviceCreateInfo&);

    VolkDeviceTable m_dispatchTable;
    PhysicalDevice m_physicalDevice;
    uint32_t m_queueFamilyIndex { 0 };
    mutable Lock m_queueLock;
    // The lock guards the use of the queue. The handle only changes when an unshared device is moved.
    Queue m_queue;
    Vector<ASCIICString> m_enabledExtensions;
    bool m_supportsDMABufSharing { false };
};

//
// A handle that keeps a pointer to the shared device, which is never moved or
// destroyed, so it can only be created from it. Move assignment destroys the
// replaced handle right away.
//
template <typename VulkanType, auto destroyFunction>
struct DeviceHandle : Handle<VulkanType> {
    ~DeviceHandle()
    {
        if (auto handle = this->ptr())
            (m_device->dispatchTable().*destroyFunction)(m_device->ptr(), handle, nullptr);
    }

    DeviceHandle(DeviceHandle&& other) { swap(other); }
    DeviceHandle& operator=(DeviceHandle&& other)
    {
        DeviceHandle(WTF::move(other)).swap(*this);
        return *this;
    }

    void swap(DeviceHandle& other)
    {
        Handle<VulkanType>::swap(other);
        std::swap(m_device, other.m_device);
    }

protected:
    DeviceHandle() = default;

    DeviceHandle(const Device& device, VulkanType handle)
        : Handle<VulkanType>(handle)
        , m_device(&device)
    {
    }

    // Called before creating the handle, so that no other device is passed to Vulkan.
    static void assertIsSharedDevice(const Device& device)
    {
        RELEASE_ASSERT(&device == Device::sharedDeviceIfExists());
    }

    const Device& device() const LIFETIME_BOUND { return *m_device; }

private:
    const Device* m_device { nullptr };
};

struct MemoryAllocateInfo : Structure<VkMemoryAllocateInfo, VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO> {
    MemoryAllocateInfo(VkDeviceSize, uint32_t memoryTypeIndex);
};

struct ImportMemoryFDInfo : Structure<VkImportMemoryFdInfoKHR, VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR> {
    // A successful allocation takes ownership of the file descriptor.
    ImportMemoryFDInfo(VkExternalMemoryHandleTypeFlagBits, int fd);
};

struct DeviceMemory : DeviceHandle<VkDeviceMemory, &VolkDeviceTable::vkFreeMemory> {
    [[nodiscard]] static Result<DeviceMemory> allocate(const Device&, const MemoryAllocateInfo&);

private:
    using DeviceHandle::DeviceHandle;
};

struct ImageCreateInfo : Structure<VkImageCreateInfo, VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO> {
    // Describes a 2D image with a single sample, mipmap level and array layer.
    ImageCreateInfo(VkFormat, VkExtent2D, VkImageTiling, VkImageUsageFlags);
};

struct ExternalMemoryImageCreateInfo : Structure<VkExternalMemoryImageCreateInfo, VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO> {
    explicit ExternalMemoryImageCreateInfo(VkExternalMemoryHandleTypeFlags);
};

struct ImageDRMFormatModifierExplicitCreateInfo : Structure<VkImageDrmFormatModifierExplicitCreateInfoEXT, VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT> {
    ImageDRMFormatModifierExplicitCreateInfo(uint64_t modifier, std::span<const VkSubresourceLayout> planeLayouts LIFETIME_BOUND);
};

struct Image : DeviceHandle<VkImage, &VolkDeviceTable::vkDestroyImage> {
    [[nodiscard]] static Result<Image> create(const Device&, const ImageCreateInfo&);

    [[nodiscard]] VkMemoryRequirements memoryRequirements() const;
    [[nodiscard]] VkResult bindMemory(const DeviceMemory&, VkDeviceSize offset = 0) const;

private:
    using DeviceHandle::DeviceHandle;
};

struct MemoryDedicatedAllocateInfo : Structure<VkMemoryDedicatedAllocateInfo, VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO> {
    explicit MemoryDedicatedAllocateInfo(const Image&);
};

struct SemaphoreCreateInfo : Structure<VkSemaphoreCreateInfo, VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO> {
};

struct Semaphore : DeviceHandle<VkSemaphore, &VolkDeviceTable::vkDestroySemaphore> {
    [[nodiscard]] static Result<Semaphore> create(const Device&, const SemaphoreCreateInfo&);
    // Creates a semaphore whose payload can be exported as a sync file.
    [[nodiscard]] static Result<Semaphore> createExportable(const Device&);

    //
    // Exports the payload as a sync file, which requires a semaphore created with
    // createExportable() and a pending or completed signal operation, and leaves
    // the semaphore unsignaled. The descriptor is null when the semaphore was
    // already signaled.
    //
    [[nodiscard]] Result<UnixFileDescriptor> exportSyncFile() const;

    //
    // Replaces the payload with a sync file until the next wait operation. A null
    // descriptor means that the sync file was already signaled.
    //
    [[nodiscard]] VkResult importSyncFile(UnixFileDescriptor) const;

private:
    using DeviceHandle::DeviceHandle;

    bool m_isExportable { false };
};

struct Instance : Handle<VkInstance> {
    [[nodiscard]] static const Vector<VkLayerProperties>& availableLayers();
    [[nodiscard]] static bool hasLayers(std::span<const char* const> layerNames);
    [[nodiscard]] static bool hasLayer(const char* const layerName);

    [[nodiscard]] static Result<Vector<VkExtensionProperties>> availableExtensions(const char* layerName = nullptr);
    [[nodiscard]] static bool hasExtensions(const Vector<VkExtensionProperties>&, std::span<const char* const> extensionNames);
    [[nodiscard]] static bool hasExtension(const Vector<VkExtensionProperties>&, const char* const extensionName);
    [[nodiscard]] static bool hasExtensions(std::span<const char* const> extensionNames, const char* layerName = nullptr);
    [[nodiscard]] static bool hasExtension(const char* const extensionName, const char* layerName = nullptr);

    static void setSharedInstance(Instance&&);
    [[nodiscard]] static Instance* sharedInstanceIfExists();
    [[nodiscard]] static Instance& sharedInstance();

    [[nodiscard]] static Result<Instance> create(const InstanceCreateInfo&);
    ~Instance();

    Instance(Instance&& other) { swap(other); }
    Instance& operator=(Instance&& other) { swap(other); return *this; }

#ifdef VK_EXT_debug_utils
    void swap(Instance& other)
    {
        Base::swap(other);
        std::swap(m_debugMessenger, other.m_debugMessenger);
    }
#endif // VK_EXT_debug_utils

    [[nodiscard]] Result<Vector<PhysicalDevice>> availableDevices() const;
    [[nodiscard]] Result<PhysicalDevice> deviceForDisplay(PlatformDisplay&);
    [[nodiscard]] VkResult installDebugMessenger();

private:
    using Base::Base;

    explicit Instance(VkInstance);

#ifdef VK_EXT_debug_utils
    VkDebugUtilsMessengerEXT m_debugMessenger { VK_NULL_HANDLE };
#endif
};

} // namespace Vulkan
} // namespace WebCore

#endif // USE(VULKAN)
