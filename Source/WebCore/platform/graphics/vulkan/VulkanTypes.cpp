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
#include "VulkanTypes.h"

#if USE(VULKAN)
#include "GLContext.h"
#include "Logging.h"
#include "PlatformDisplay.h"
#include "VulkanUtilities.h"
#include <algorithm>
#include <atomic>
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <tuple>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/posix/POSIXExtras.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/UTF8CStringView.h>

#if USE(GBM)
#include "DRMDeviceManager.h"
#include "GBMDevice.h"
#include "PlatformDisplayGBM.h"
#include <fcntl.h>
#include <gbm.h>
#endif

#if USE(LIBDRM)
#include <xf86drm.h>
#endif

// Epoxy does not yet define this macro as of version 1.5.10
#ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#endif

namespace WebCore {
namespace Vulkan {

ApplicationInfo::ApplicationInfo(UTF8CStringView applicationName, uint32_t apiVersion)
{
    value().pApplicationName = applicationName.utf8();
    value().apiVersion = apiVersion;
}

InstanceCreateInfo::InstanceCreateInfo(const ApplicationInfo& applicationInfo, std::span<const char* const> enabledLayers, std::span<const char* const> enabledExtensions)
{
    value().pApplicationInfo = applicationInfo.ptr();

    value().enabledLayerCount = enabledLayers.size();
    value().ppEnabledLayerNames = enabledLayers.data();

    value().enabledExtensionCount = enabledExtensions.size();
    value().ppEnabledExtensionNames = enabledExtensions.data();
}

std::span<const uint8_t> PhysicalDeviceIDProperties::deviceUUID() const
{
    return unsafeMakeSpan(value().deviceUUID, VK_UUID_SIZE);
}

std::span<const uint8_t> PhysicalDeviceIDProperties::driverUUID() const
{
    return unsafeMakeSpan(value().driverUUID, VK_UUID_SIZE);
}

PhysicalDeviceImageFormatInfo::PhysicalDeviceImageFormatInfo(VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage)
{
    value().format = format;
    value().type = VK_IMAGE_TYPE_2D;
    value().tiling = tiling;
    value().usage = usage;
}

PhysicalDeviceExternalImageFormatInfo::PhysicalDeviceExternalImageFormatInfo(VkExternalMemoryHandleTypeFlagBits handleType)
{
    value().handleType = handleType;
}

PhysicalDeviceImageDRMFormatModifierInfo::PhysicalDeviceImageDRMFormatModifierInfo(uint64_t modifier)
{
    value().drmFormatModifier = modifier;
    value().sharingMode = VK_SHARING_MODE_EXCLUSIVE;
}

PhysicalDeviceExternalSemaphoreInfo::PhysicalDeviceExternalSemaphoreInfo(VkExternalSemaphoreHandleTypeFlagBits handleType)
{
    value().handleType = handleType;
}

void PhysicalDevice::fillProperties(PhysicalDeviceProperties& properties) const
{
    vkGetPhysicalDeviceProperties2(ptr(), properties.ptr());
}

void PhysicalDevice::fillFormatProperties(VkFormat format, FormatProperties& properties) const
{
    vkGetPhysicalDeviceFormatProperties2(ptr(), format, properties.ptr());
}

VkResult PhysicalDevice::fillImageFormatProperties(const PhysicalDeviceImageFormatInfo& formatInfo, ImageFormatProperties& properties) const
{
    return vkGetPhysicalDeviceImageFormatProperties2(ptr(), formatInfo.ptr(), properties.ptr());
}

void PhysicalDevice::fillExternalSemaphoreProperties(const PhysicalDeviceExternalSemaphoreInfo& semaphoreInfo, ExternalSemaphoreProperties& properties) const
{
    vkGetPhysicalDeviceExternalSemaphoreProperties(ptr(), semaphoreInfo.ptr(), properties.ptr());
}

Vector<QueueFamilyProperties> PhysicalDevice::queueFamilies() const
{
    uint32_t queueFamilyCount;
    vkGetPhysicalDeviceQueueFamilyProperties(ptr(), &queueFamilyCount, nullptr);

    Vector<QueueFamilyProperties> queueFamilies(queueFamilyCount);
    static_assert(sizeof(QueueFamilyProperties) == sizeof(VkQueueFamilyProperties));
    auto queueFamiliesSpan = spanReinterpretCast<VkQueueFamilyProperties>(queueFamilies.mutableSpan());
    ASSERT(queueFamiliesSpan.size() == queueFamilyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(ptr(), &queueFamilyCount, queueFamiliesSpan.data());

    return queueFamilies;
}

Result<Vector<VkExtensionProperties>> PhysicalDevice::availableExtensions() const
{
    uint32_t extensionCount;
    if (auto result = vkEnumerateDeviceExtensionProperties(ptr(), nullptr, &extensionCount, nullptr); result != VK_SUCCESS)
        return makeUnexpected(result);

    Vector<VkExtensionProperties> extensions(extensionCount);
    if (auto result = vkEnumerateDeviceExtensionProperties(ptr(), nullptr, &extensionCount, extensions.mutableSpan().data()); result != VK_SUCCESS)
        return makeUnexpected(result);

    extensions.shrink(extensionCount);
    return extensions;
}

Vector<const char*> PhysicalDevice::dmaBufSharingExtensions() const
{
    // The extensions below depend on extensions and entry points of Vulkan 1.1.
    PhysicalDeviceProperties properties;
    fillProperties(properties);
    if (properties->apiVersion < VK_API_VERSION_1_1)
        return { };

    Vector<const char*> extensions {
        VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
        VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME,
        VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
    };
    // VK_EXT_image_drm_format_modifier needs VK_KHR_image_format_list before Vulkan 1.2.
    if (properties->apiVersion < VK_API_VERSION_1_2)
        extensions.append(VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME);

    auto availableExtensions = this->availableExtensions();
    if (!availableExtensions || !Instance::hasExtensions(*availableExtensions, extensions.span()))
        return { };

    PhysicalDeviceExternalSemaphoreInfo semaphoreInfo(VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT);
    ExternalSemaphoreProperties semaphoreProperties;
    fillExternalSemaphoreProperties(semaphoreInfo, semaphoreProperties);
    constexpr VkExternalSemaphoreFeatureFlags requiredFeatures = VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT;
    if ((semaphoreProperties->externalSemaphoreFeatures & requiredFeatures) != requiredFeatures)
        return { };

    return extensions;
}

static Vector<VkDrmFormatModifierPropertiesEXT> drmFormatModifierProperties(const PhysicalDevice& physicalDevice, VkFormat format)
{
    FormatProperties formatProperties;
    auto modifierList = formatProperties.next<DRMFormatModifierPropertiesList>();
    physicalDevice.fillFormatProperties(format, formatProperties);
    if (!modifierList->drmFormatModifierCount)
        return { };

    Vector<VkDrmFormatModifierPropertiesEXT> modifierProperties(modifierList->drmFormatModifierCount);
    modifierList->pDrmFormatModifierProperties = modifierProperties.mutableSpan().data();
    physicalDevice.fillFormatProperties(format, formatProperties);
    modifierProperties.shrink(modifierList->drmFormatModifierCount);
    return modifierProperties;
}

static std::optional<VkExtent3D> importableMaxExtent(const PhysicalDevice& physicalDevice, VkFormat format, uint64_t modifier, VkImageUsageFlags usage)
{
    PhysicalDeviceImageFormatInfo formatInfo(format, VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT, usage);
    auto externalInfo = formatInfo.next<PhysicalDeviceExternalImageFormatInfo>(VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT);
    auto modifierInfo = externalInfo.next<PhysicalDeviceImageDRMFormatModifierInfo>(modifier);

    ImageFormatProperties imageFormatProperties;
    auto externalProperties = imageFormatProperties.next<ExternalImageFormatProperties>();
    if (physicalDevice.fillImageFormatProperties(formatInfo, imageFormatProperties) != VK_SUCCESS)
        return std::nullopt;

    if (!(externalProperties.features() & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT))
        return std::nullopt;

    return imageFormatProperties->imageFormatProperties.maxExtent;
}

DeviceQueueCreateInfo::DeviceQueueCreateInfo(uint32_t familyIndex, std::span<const float> queuePriorities)
{
    value().queueFamilyIndex = familyIndex;
    value().queueCount = queuePriorities.size();
    value().pQueuePriorities = queuePriorities.data();
}

DeviceCreateInfo::DeviceCreateInfo(const DeviceQueueCreateInfo& queueCreateInfo, std::span<const char* const> enabledExtensions)
{
    value().queueCreateInfoCount = 1;
    value().pQueueCreateInfos = queueCreateInfo.ptr();

    value().enabledExtensionCount = enabledExtensions.size();
    value().ppEnabledExtensionNames = enabledExtensions.data();
}

Device::Device(VkDevice device, const PhysicalDevice& physicalDevice, const DeviceCreateInfo& creationInfo)
    : Base(device)
    , m_physicalDevice(physicalDevice)
{
    auto queueCreateInfos = unsafeMakeSpan(creationInfo->pQueueCreateInfos, creationInfo->queueCreateInfoCount);
    RELEASE_ASSERT(queueCreateInfos.size() == 1 && queueCreateInfos[0].queueCount);
    m_queueFamilyIndex = queueCreateInfos[0].queueFamilyIndex;

    // Keep copies of the extension names, which only need to outlive the creation of the device.
    auto extensionNames = unsafeMakeSpan(creationInfo->ppEnabledExtensionNames, creationInfo->enabledExtensionCount);
    m_enabledExtensions = WTF::map(extensionNames, [](const char* name) {
        return ASCIICString { name };
    });

    volkLoadDeviceTable(&m_dispatchTable, device);
    VkQueue queue;
    m_dispatchTable.vkGetDeviceQueue(device, m_queueFamilyIndex, 0, &queue);
    m_queue = queue;

    auto dmaBufSharingExtensions = m_physicalDevice.dmaBufSharingExtensions();
    m_supportsDMABufSharing = !dmaBufSharingExtensions.isEmpty() && hasEnabledExtension(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME)
        && std::ranges::all_of(dmaBufSharingExtensions, [this](auto* extensionName) {
            return hasEnabledExtension(extensionName);
        });
}

void Device::swap(Device& other)
{
    Base::swap(other);
    std::swap(m_dispatchTable, other.m_dispatchTable);
    std::swap(m_physicalDevice, other.m_physicalDevice);
    std::swap(m_queueFamilyIndex, other.m_queueFamilyIndex);
    std::swap(m_queue, other.m_queue);
    std::swap(m_enabledExtensions, other.m_enabledExtensions);
    std::swap(m_supportsDMABufSharing, other.m_supportsDMABufSharing);
}

Device::~Device()
{
    if (VkDevice device = ptr()) {
        ASSERT(m_dispatchTable.vkDestroyDevice);
        m_dispatchTable.vkDestroyDevice(device, nullptr);
    }
}

Result<Device> Device::create(const PhysicalDevice& deviceInfo, const DeviceCreateInfo& creationInfo)
{
    VkDevice device;
    if (auto result = vkCreateDevice(deviceInfo.ptr(), creationInfo.ptr(), nullptr, &device); result != VK_SUCCESS)
        return makeUnexpected(result);

    return Device(device, deviceInfo, creationInfo);
}

bool Device::hasEnabledExtension(const char* const extensionName) const
{
    return m_enabledExtensions.containsIf([extensionName](const ASCIICString& name) -> bool {
        return UTF8CStringView::unsafeFromUTF8(name.data()) == UTF8CStringView::unsafeFromUTF8(extensionName);
    });
}

VkResult Device::fillMemoryFDProperties(VkExternalMemoryHandleTypeFlagBits handleType, int fd, MemoryFDProperties& properties) const
{
    return m_dispatchTable.vkGetMemoryFdPropertiesKHR(ptr(), handleType, fd, properties.ptr());
}

Vector<uint64_t> Device::importableDRMFormatModifiers(VkFormat format, VkImageUsageFlags usage) const
{
    if (!m_supportsDMABufSharing)
        return { };

    Vector<uint64_t> modifiers;
    for (const auto& properties : drmFormatModifierProperties(m_physicalDevice, format)) {
        if (importableMaxExtent(m_physicalDevice, format, properties.drmFormatModifier, usage))
            modifiers.append(properties.drmFormatModifier);
    }
    return modifiers;
}

auto Device::dmaBufImportLimits(VkFormat format, uint64_t modifier, VkImageUsageFlags usage) const -> std::optional<DMABufImportLimits>
{
    if (!m_supportsDMABufSharing)
        return std::nullopt;

    auto modifierProperties = drmFormatModifierProperties(m_physicalDevice, format);
    auto index = modifierProperties.findIf([modifier](const auto& properties) {
        return properties.drmFormatModifier == modifier;
    });
    if (index == notFound)
        return std::nullopt;

    auto maxExtent = importableMaxExtent(m_physicalDevice, format, modifier, usage);
    if (!maxExtent)
        return std::nullopt;

    return DMABufImportLimits { modifierProperties[index].drmFormatModifierPlaneCount, *maxExtent };
}

ImageCreateInfo::ImageCreateInfo(VkFormat format, VkExtent2D extent, VkImageTiling tiling, VkImageUsageFlags usage)
{
    value().imageType = VK_IMAGE_TYPE_2D;
    value().format = format;
    value().extent = { extent.width, extent.height, 1 };
    value().mipLevels = 1;
    value().arrayLayers = 1;
    value().samples = VK_SAMPLE_COUNT_1_BIT;
    value().tiling = tiling;
    value().usage = usage;
    value().sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    value().initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
}

ExternalMemoryImageCreateInfo::ExternalMemoryImageCreateInfo(VkExternalMemoryHandleTypeFlags handleTypes)
{
    value().handleTypes = handleTypes;
}

ImageDRMFormatModifierExplicitCreateInfo::ImageDRMFormatModifierExplicitCreateInfo(uint64_t modifier, std::span<const VkSubresourceLayout> planeLayouts)
{
    value().drmFormatModifier = modifier;
    value().drmFormatModifierPlaneCount = planeLayouts.size();
    value().pPlaneLayouts = planeLayouts.data();
}

Result<Image> Image::create(const Device& device, const ImageCreateInfo& creationInfo)
{
    assertIsSharedDevice(device);
    VkImage image;
    if (auto result = device.dispatchTable().vkCreateImage(device.ptr(), creationInfo.ptr(), nullptr, &image); result != VK_SUCCESS)
        return makeUnexpected(result);

    return Image(device, image);
}

VkMemoryRequirements Image::memoryRequirements() const
{
    VkMemoryRequirements requirements;
    device().dispatchTable().vkGetImageMemoryRequirements(device().ptr(), ptr(), &requirements);
    return requirements;
}

VkResult Image::bindMemory(const DeviceMemory& memory, VkDeviceSize offset) const
{
    return device().dispatchTable().vkBindImageMemory(device().ptr(), ptr(), memory.ptr(), offset);
}

MemoryAllocateInfo::MemoryAllocateInfo(VkDeviceSize size, uint32_t memoryTypeIndex)
{
    value().allocationSize = size;
    value().memoryTypeIndex = memoryTypeIndex;
}

MemoryDedicatedAllocateInfo::MemoryDedicatedAllocateInfo(const Image& image)
{
    value().image = image.ptr();
}

ImportMemoryFDInfo::ImportMemoryFDInfo(VkExternalMemoryHandleTypeFlagBits handleType, int fd)
{
    value().handleType = handleType;
    value().fd = fd;
}

Result<DeviceMemory> DeviceMemory::allocate(const Device& device, const MemoryAllocateInfo& allocationInfo)
{
    assertIsSharedDevice(device);
    VkDeviceMemory memory;
    if (auto result = device.dispatchTable().vkAllocateMemory(device.ptr(), allocationInfo.ptr(), nullptr, &memory); result != VK_SUCCESS)
        return makeUnexpected(result);

    return DeviceMemory(device, memory);
}

struct ExportSemaphoreCreateInfo : Structure<VkExportSemaphoreCreateInfo, VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO> {
    explicit ExportSemaphoreCreateInfo(VkExternalSemaphoreHandleTypeFlags handleTypes)
    {
        value().handleTypes = handleTypes;
    }
};

struct SemaphoreGetFDInfo : Structure<VkSemaphoreGetFdInfoKHR, VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR> {
    SemaphoreGetFDInfo(const Semaphore& semaphore, VkExternalSemaphoreHandleTypeFlagBits handleType)
    {
        value().semaphore = semaphore.ptr();
        value().handleType = handleType;
    }
};

struct ImportSemaphoreFDInfo : Structure<VkImportSemaphoreFdInfoKHR, VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR> {
    ImportSemaphoreFDInfo(const Semaphore& semaphore, VkSemaphoreImportFlags flags, VkExternalSemaphoreHandleTypeFlagBits handleType, int fd)
    {
        value().semaphore = semaphore.ptr();
        value().flags = flags;
        value().handleType = handleType;
        value().fd = fd;
    }
};

Result<Semaphore> Semaphore::create(const Device& device, const SemaphoreCreateInfo& creationInfo)
{
    assertIsSharedDevice(device);
    VkSemaphore semaphore;
    if (auto result = device.dispatchTable().vkCreateSemaphore(device.ptr(), creationInfo.ptr(), nullptr, &semaphore); result != VK_SUCCESS)
        return makeUnexpected(result);

    return Semaphore(device, semaphore);
}

Result<Semaphore> Semaphore::createExportable(const Device& device)
{
    SemaphoreCreateInfo creationInfo;
    auto exportInfo = creationInfo.next<ExportSemaphoreCreateInfo>(VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT);
    auto semaphore = create(device, creationInfo);
    if (semaphore)
        semaphore->m_isExportable = true;
    return semaphore;
}

Result<UnixFileDescriptor> Semaphore::exportSyncFile() const
{
    RELEASE_ASSERT(m_isExportable);
    if (!device().supportsDMABufSharing())
        return makeUnexpected(VK_ERROR_EXTENSION_NOT_PRESENT);

    SemaphoreGetFDInfo getInfo(*this, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT);
    int fd = -1;
    if (auto result = device().dispatchTable().vkGetSemaphoreFdKHR(device().ptr(), getInfo.ptr(), &fd); result != VK_SUCCESS)
        return makeUnexpected(result);

    return UnixFileDescriptor { fd, UnixFileDescriptor::Adopt };
}

VkResult Semaphore::importSyncFile(UnixFileDescriptor fd) const
{
    if (!device().supportsDMABufSharing())
        return VK_ERROR_EXTENSION_NOT_PRESENT;

    // Sync files can only be imported temporarily.
    ImportSemaphoreFDInfo importInfo(*this, VK_SEMAPHORE_IMPORT_TEMPORARY_BIT, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT, fd.value());
    auto result = device().dispatchTable().vkImportSemaphoreFdKHR(device().ptr(), importInfo.ptr());
    if (result == VK_SUCCESS) {
        // The semaphore owns the file descriptor now.
        std::ignore = fd.release();
    }
    return result;
}

//
// The shared instance and device are never destroyed, because other threads may
// still own objects created from them at exit. They are set in the main thread,
// and the atomic pointer publishes them to the other threads.
//
template<typename Type>
class SharedObject {
public:
    void set(Type&& object)
    {
        // Checking and constructing the object are separate steps, so only one thread may set it.
        RELEASE_ASSERT(isMainThread());
        RELEASE_ASSERT_WITH_MESSAGE(!get(), "Attempted to reset an already initialized Vulkan shared object");
        m_object.construct(WTF::move(object));
        m_pointer.store(&m_object.get(), std::memory_order_release);
    }

    Type* get() const { return m_pointer.load(std::memory_order_acquire); }

private:
    LazyNeverDestroyed<Type> m_object;
    std::atomic<Type*> m_pointer { nullptr };
};

static SharedObject<Device>& sharedDeviceObject()
{
    static SharedObject<Device> sharedDevice;
    return sharedDevice;
}

void Device::setSharedDevice(Device&& device)
{
    sharedDeviceObject().set(WTF::move(device));
}

const Device* Device::sharedDeviceIfExists()
{
    return sharedDeviceObject().get();
}

const Device& Device::sharedDevice()
{
    auto* device = sharedDeviceIfExists();
    RELEASE_ASSERT_WITH_MESSAGE(device, "Attempted to use Vulkan shared device before its initialization");
    return *device;
}

const Vector<VkLayerProperties>& Instance::availableLayers()
{
    static const auto layerProperties = ([]() -> Vector<VkLayerProperties> {
        uint32_t layerCount;
        if (auto result = vkEnumerateInstanceLayerProperties(&layerCount, nullptr); result != VK_SUCCESS) {
            RELEASE_LOG_ERROR(Vulkan, "Cannot enumerate instance layers: %s", resultString(result));
            return { };
        }

        Vector<VkLayerProperties> result(layerCount);
        auto resultSpan = result.mutableSpan();
        ASSERT(resultSpan.size() == layerCount);

        if (auto result = vkEnumerateInstanceLayerProperties(&layerCount, resultSpan.data()); result != VK_SUCCESS) {
            RELEASE_LOG_ERROR(Vulkan, "Cannot enumerate instance layers: %s", resultString(result));
            return { };
        }

#if !RELEASE_LOG_DISABLED
        for (const auto& item : result)
            RELEASE_LOG_DEBUG(Vulkan, "Available layer: %s (spec %" PRIu32 ", version %" PRIu32 ")", item.layerName, item.specVersion, item.implementationVersion);
#endif

        return result;
    })();
    return layerProperties;
}

bool Instance::hasLayers(std::span<const char* const> layerNames)
{
    return std::ranges::all_of(layerNames, [](auto* layerName) -> bool {
        return availableLayers().containsIf([layerName](const auto& layer) -> bool {
            return UTF8CStringView::unsafeFromUTF8(layerName) == UTF8CStringView::unsafeFromUTF8(layer.layerName);
        });
    });
}

bool Instance::hasLayer(const char* const layerName)
{
    std::array<const char* const, 1> layerNames = { layerName };
    return hasLayers(std::span(layerNames));
}

Result<Vector<VkExtensionProperties>> Instance::availableExtensions(const char* layerName)
{
    uint32_t extensionCount;
    if (auto result = vkEnumerateInstanceExtensionProperties(layerName, &extensionCount, nullptr); result != VK_SUCCESS)
        return makeUnexpected(result);

    Vector<VkExtensionProperties> result(extensionCount);
    auto resultSpan = result.mutableSpan();
    ASSERT(resultSpan.size() == extensionCount);

    if (auto result = vkEnumerateInstanceExtensionProperties(layerName, &extensionCount, resultSpan.data()); result != VK_SUCCESS)
        return makeUnexpected(result);

    return result;
}

bool Instance::hasExtensions(const Vector<VkExtensionProperties>& availableExtensions, std::span<const char* const> extensionNames)
{
    return std::ranges::all_of(extensionNames, [&availableExtensions](auto* extensionName) -> bool {
        return availableExtensions.containsIf([extensionName](const auto& extension) -> bool {
            return UTF8CStringView::unsafeFromUTF8(extensionName) == UTF8CStringView::unsafeFromUTF8(extension.extensionName);
        });
    });
}

bool Instance::hasExtension(const Vector<VkExtensionProperties>& availableExtensions, const char* const extensionName)
{
    std::array<const char* const, 1> extensionNames = { extensionName };
    return hasExtensions(availableExtensions, std::span(extensionNames));
}

bool Instance::hasExtensions(std::span<const char* const> extensionNames, const char* layerName)
{
    if (auto extensions = availableExtensions(layerName))
        return hasExtensions(*extensions, extensionNames);
    return false;
}

bool Instance::hasExtension(const char* const extensionName, const char *layerName)
{
    std::array<const char* const, 1> extensionNames = { extensionName };
    return hasExtensions(std::span(extensionNames), layerName);
}

static SharedObject<Instance>& sharedInstanceObject()
{
    static SharedObject<Instance> sharedInstance;
    return sharedInstance;
}

void Instance::setSharedInstance(Instance&& instance)
{
    sharedInstanceObject().set(WTF::move(instance));
}

Instance* Instance::sharedInstanceIfExists()
{
    return sharedInstanceObject().get();
}

Instance& Instance::sharedInstance()
{
    auto* instance = sharedInstanceIfExists();
    RELEASE_ASSERT_WITH_MESSAGE(instance, "Attempted to use Vulkan shared instance before its initialization");
    return *instance;
}

Result<Instance> Instance::create(const InstanceCreateInfo& creationInfo)
{
    VkInstance instance;
    if (auto result = vkCreateInstance(creationInfo.ptr(), nullptr, &instance); result != VK_SUCCESS)
        return makeUnexpected(result);

    return Instance(instance);
}

Instance::Instance(VkInstance instance)
    : Base(instance)
{
    if (VkInstance instance = ptr())
        volkLoadInstanceOnly(instance);
}

Instance::~Instance()
{
    if (VkInstance instance = ptr()) {
#ifdef VK_EXT_debug_utils
        if (m_debugMessenger)
            vkDestroyDebugUtilsMessengerEXT(instance, m_debugMessenger, nullptr);
#endif // VK_EXT_debug_utils

        vkDestroyInstance(instance, nullptr);
    }
}

Result<Vector<PhysicalDevice>> Instance::availableDevices() const
{
    uint32_t deviceCount;
    if (auto result = vkEnumeratePhysicalDevices(ptr(), &deviceCount, nullptr); result != VK_SUCCESS)
        return makeUnexpected(result);

    Vector<PhysicalDevice> devices(deviceCount);
    static_assert(sizeof(PhysicalDevice) == sizeof(VkPhysicalDevice));
    auto devicesSpan = spanReinterpretCast<VkPhysicalDevice>(devices.mutableSpan());
    ASSERT(devicesSpan.size() == deviceCount);
    if (auto result = vkEnumeratePhysicalDevices(ptr(), &deviceCount, devicesSpan.data()); result != VK_SUCCESS)
        return makeUnexpected(result);

    return devices;
}

#if USE(GBM)
static UnixFileDescriptor drmFileDescriptorForGBMDisplay()
{
    auto& deviceManager = DRMDeviceManager::singleton();
    if (!deviceManager.isInitialized())
        return { };

    // Same logic used in WebProcessGLib::initializePlatformDisplayIfNeeded() to obtain the gbm_device.
    if (auto device = deviceManager.mainGBMDevice(DRMDeviceManager::NodeType::Render))
        return { gbm_device_get_fd(device->device()), UnixFileDescriptor::Borrow };

    const auto& device = deviceManager.mainDevice();
    auto& deviceNode = device.renderNode.isNull() ? device.primaryNode : device.renderNode;
    return { posixOpen(deviceNode, O_RDWR | O_CLOEXEC), UnixFileDescriptor::Adopt };
}
#endif // USE(GBM)

#if USE(LIBDRM)
static UnixFileDescriptor drmFileDescriptorForDisplay(const PlatformDisplay& display)
{
    auto eglDisplay = display.eglDisplay();
    if (eglDisplay == EGL_NO_DISPLAY)
        return { };

    if (!GLContext::isExtensionSupported(eglQueryString(nullptr, EGL_EXTENSIONS), "EGL_EXT_device_query"))
        return { };

    EGLDeviceEXT eglDevice;
    if (!eglQueryDisplayAttribEXT(eglDisplay, EGL_DEVICE_EXT, reinterpret_cast<EGLAttrib*>(&eglDevice)))
        return { };

    const char* deviceExtensionsString = eglQueryDeviceStringEXT(eglDevice, EGL_EXTENSIONS);
    if (!GLContext::isExtensionSupported(deviceExtensionsString, "EGL_EXT_device_drm"))
        return { };

    // Prefer the render node path, if available; use the main device node otherwise.
    const char* devicePath = nullptr;
    if (GLContext::isExtensionSupported(deviceExtensionsString, "EGL_EXT_device_drm_render_node"))
        devicePath = eglQueryDeviceStringEXT(eglDevice, EGL_DRM_RENDER_NODE_FILE_EXT);

    if (!devicePath || !*devicePath)
        devicePath = eglQueryDeviceStringEXT(eglDevice, EGL_DRM_DEVICE_FILE_EXT);

    if (!devicePath || !*devicePath)
        return { };

    return { open(devicePath, O_RDWR | O_CLOEXEC), UnixFileDescriptor::Adopt };
}
#endif // USE(LIBDRM)

Result<PhysicalDevice> Instance::deviceForDisplay(PlatformDisplay& display)
{
    auto devices = availableDevices();
    if (!devices)
        return makeUnexpected(devices.error());

    //
    // The best (exact!) match can be found by comparing the unique device and driver
    // identifiers provided by the GL_EXT_memory_object extension, because both OpenGL
    // and Vulkan will report the same values.
    //
    if (auto* context = display.sharingGLContext()) {
        GLContext::ScopedGLContextCurrent scopedContext(*context);
        RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: GL_EXT_memory_object = %s", context->glExtensions().EXT_memory_object ? "yes" : "no");
        if (context->glExtensions().EXT_memory_object) {
            GLint deviceUUIDCount = 0;
            glGetIntegerv(GL_NUM_DEVICE_UUIDS_EXT, &deviceUUIDCount);
            RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: found %d device UUIDs", deviceUUIDCount);
            if (deviceUUIDCount == 1) {
                std::array<GLubyte, GL_UUID_SIZE_EXT> deviceUUID;
                glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, deviceUUID.data());

                std::array<GLubyte, GL_UUID_SIZE_EXT> driverUUID;
                glGetUnsignedBytei_vEXT(GL_DRIVER_UUID_EXT, 0, driverUUID.data());

                auto index = devices->findIf([&deviceUUID, &driverUUID](const auto& deviceInfo) {
                    PhysicalDeviceProperties properties;
                    auto idProperties = properties.next<PhysicalDeviceIDProperties>();
                    deviceInfo.fillProperties(properties);
                    return equalSpans(std::span(deviceUUID), idProperties.deviceUUID())
                        && equalSpans(std::span(driverUUID), idProperties.driverUUID());
                });
                if (index != notFound) {
                    RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: matched device/driver UUIDs");
                    return devices->at(index);
                }
            }
        }
    }

    //
    // The next best option is to obtain the PCI bus vendor and device identifiers,
    // and match those to the identifiers reported by Vulkan.
    //
    UnixFileDescriptor drmFileDescriptor;
#if USE(GBM)
    if (is<PlatformDisplayGBM>(display))
        drmFileDescriptor = drmFileDescriptorForGBMDisplay();
#endif

    if (!drmFileDescriptor)
        drmFileDescriptor = drmFileDescriptorForDisplay(display);

#if USE(LIBDRM)
    if (drmFileDescriptor) {
        drmDevice* device { nullptr };
        auto deviceScope = makeScopeExit([&device]() {
            if (device) {
                drmFreeDevice(&device);
                device = nullptr;
            }
        });
        if (!drmGetDevice(drmFileDescriptor.value(), &device) && device->bustype == DRM_BUS_PCI) {
            auto index = devices->findIf([pciInfo = device->deviceinfo.pci](const auto& deviceInfo) {
                PhysicalDeviceProperties properties;
                deviceInfo.fillProperties(properties);
                return pciInfo->vendor_id == properties->vendorID && pciInfo->device_id == properties->deviceID;
            });
            if (index != notFound) {
                RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: matched PCI device %04x:%04x",
                    device->deviceinfo.pci->vendor_id, device->deviceinfo.pci->device_id);
                return devices->at(index);
            }
        }
    }
#endif // USE(LIBDRM)

    //
    // Try to match the major+minor device numbers.
    //
    struct stat statBuffer;
    if (drmFileDescriptor && !fstat(drmFileDescriptor.value(), &statBuffer)) {
        auto index = devices->findIf([deviceID = statBuffer.st_dev](const auto& deviceInfo) {
            PhysicalDeviceProperties properties;
            auto drmProperties = properties.next<PhysicalDeviceDRMProperties>();
            deviceInfo.fillProperties(properties);
            return (major(deviceID) == drmProperties->renderMajor && minor(deviceID) == drmProperties->renderMinor)
                || (major(deviceID) == drmProperties->primaryMajor && minor(deviceID) == drmProperties->primaryMinor);
        });
        if (index != notFound) {
            RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: matched device major=%d, minor=%d", major(statBuffer.st_dev), minor(statBuffer.st_dev));
            return devices->at(index);
        }
    }

    //
    // As a last resort, try to split the list of devices in software renderers (CPU based)
    // and hardware ones (the rest). If the resulting set has only one device of the same
    // type as the GL display, that one must be the device to use.
    //
    // Note that it is better to NOT pick a device (and avoid using Vulkan) if it is not
    // possible to be completely sure that both OpenGL and Vulkan will be using the same
    // device. Therefore, a choice is only made if there is only a single Vulkan device.
    // Splitting the list of devices in software-based and actual GPUs increases
    // chances of covering single-GPU setups where swrast is also installed.
    //
    Vector<PhysicalDevice, 2> softwareDevices;
    Vector<PhysicalDevice, 2> hardwareDevices;
    for (auto& deviceInfo : *devices) {
        PhysicalDeviceProperties properties;
        deviceInfo.fillProperties(properties);
        if (properties->deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            softwareDevices.append(deviceInfo);
        else
            hardwareDevices.append(deviceInfo);
    }

    if (display.glDisplay().isSoftwareRendered()) {
        if (softwareDevices.size() == 1) {
            RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: matched single software-based device");
            return softwareDevices[0];
        }
    } else {
        if (hardwareDevices.size() == 1) {
            RELEASE_LOG_DEBUG(Vulkan, "deviceForDisplay: matched single hardware-based device");
            return hardwareDevices[0];
        }
    }

    return makeUnexpected(VK_ERROR_DEVICE_LOST);
}

#ifdef VK_EXT_debug_utils
struct DebugUtilsMessengerCreateInfo : Structure<VkDebugUtilsMessengerCreateInfoEXT, VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT> {
};

static VkBool32 debugUtilsMessengerHandleMessage(VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity, VkDebugUtilsMessageTypeFlagsEXT messageTypes, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
    ASSERT(data->pMessage);

    const WTFLogLevel logLevel = [messageSeverity] {
        switch (messageSeverity) {
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
            return WTFLogLevel::Error;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:
            return WTFLogLevel::Info;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
            return WTFLogLevel::Warning;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT:
            return WTFLogLevel::Debug;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
    }();
    UNUSED_VARIABLE(logLevel);

    StringBuilder messageTypeString;
    if (messageTypes & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT)
        messageTypeString.append("General, "_s);
    if (messageTypes & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)
        messageTypeString.append("Validation, "_s);
    if (messageTypes & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)
        messageTypeString.append("Performance, "_s);
    RELEASE_ASSERT(messageTypeString.length() > 2);
    messageTypeString.shrink(messageTypeString.length() - 2);

    if (data->pMessageIdName)
        RELEASE_LOG_WITH_LEVEL(Vulkan, logLevel, "[%s: %s] %s", data->pMessageIdName, messageTypeString.toString(), data->pMessage);
    else
        RELEASE_LOG_WITH_LEVEL(Vulkan, logLevel, "[%s] %s", messageTypeString.toString(), data->pMessage);

    return VK_FALSE;
}

VkResult Instance::installDebugMessenger()
{
    if (m_debugMessenger)
        return VK_SUCCESS;

    DebugUtilsMessengerCreateInfo createInfo;
    createInfo->pfnUserCallback = debugUtilsMessengerHandleMessage;
    createInfo->messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    createInfo->messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
#if !LOG_DISABLED || !RELEASE_LOG_DISABLED
    if (LOG_CHANNEL(Vulkan).level >= WTFLogLevel::Info)
        createInfo->messageSeverity |= VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
    if (LOG_CHANNEL(Vulkan).level >= WTFLogLevel::Warning)
        createInfo->messageSeverity |= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    if (LOG_CHANNEL(Vulkan).level >= WTFLogLevel::Debug)
        createInfo->messageSeverity |= VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT;
#endif

    return vkCreateDebugUtilsMessengerEXT(ptr(), createInfo.ptr(), nullptr, &m_debugMessenger);
}
#else
VkResult Instance::installDebugMessenger() const
{
    return VK_ERROR_EXTENSION_NOT_PRESENT;
}
#endif // VK_EXT_debug_utils

} // namespace Vulkan
} // namespace WebCore

#endif // USE(VULKAN)
