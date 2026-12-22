/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "SharedMemory.h"

#import "Logging.h"
#import "ProcessIdentity.h"
#import "SharedBuffer.h"
#import <mach/mach_error.h>
#import <mach/mach_init.h>
#import <mach/mach_port.h>
#import <mach/vm_map.h>
#import <mach/vm_purgable.h>
#import <mach/vm_region.h>
#import <wtf/MachSendRight.h>
#import <wtf/RefPtr.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/Scope.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/spi/cocoa/MachVMSPI.h>

#if HAVE(MACH_MEMORY_ENTRY)
#import <mach/memory_entry.h>
#endif

#if HAVE(SAFE_MEMORY_TRANSFER) && !defined(VM_REGION_FLAG_EXCL_WRITE_ACCESS)
#error "HAVE(SAFE_MEMORY_TRANSFER) requires an SDK defining VM_REGION_FLAG_EXCL_WRITE_ACCESS"
#endif

namespace WebCore {

#if HAVE(MACH_MEMORY_ENTRY)
NODELETE static int toVMMemoryLedger(MemoryLedger memoryLedger)
{
    switch (memoryLedger) {
    case MemoryLedger::None:
        return VM_LEDGER_TAG_NONE;
    case MemoryLedger::Default:
        return VM_LEDGER_TAG_DEFAULT;
    case MemoryLedger::Network:
        return VM_LEDGER_TAG_NETWORK;
    case MemoryLedger::Media:
        return VM_LEDGER_TAG_MEDIA;
    case MemoryLedger::Graphics:
        return VM_LEDGER_TAG_GRAPHICS;
    case MemoryLedger::Neural:
        return VM_LEDGER_TAG_NEURAL;
    }
}
#endif

void SharedMemoryHandle::takeOwnershipOfMemory(MemoryLedger memoryLedger) const
{
    if (isMemoryAttributionDisabled())
        return;
#if HAVE(MACH_MEMORY_ENTRY)
    if (!m_handle)
        return;

    kern_return_t kr = mach_memory_entry_ownership(m_handle.sendRight(), mach_task_self(), toVMMemoryLedger(memoryLedger), 0);
    RELEASE_LOG_ERROR_IF(kr != KERN_SUCCESS, VirtualMemory, "SharedMemoryHandle::takeOwnershipOfMemory: Failed ownership of shared memory. Error: %" PUBLIC_LOG_STRING " (%x)", mach_error_string(kr), kr);
#else
    UNUSED_PARAM(memoryLedger);
#endif
}

void SharedMemoryHandle::setOwnershipOfMemory(const ProcessIdentity& processIdentity, MemoryLedger memoryLedger) const
{
#if HAVE(TASK_IDENTITY_TOKEN)
    if (!m_handle || !processIdentity)
        return;

    kern_return_t kr = mach_memory_entry_ownership(m_handle.sendRight(), processIdentity.taskIdToken(), toVMMemoryLedger(memoryLedger), 0);
    RELEASE_LOG_ERROR_IF(kr != KERN_SUCCESS, VirtualMemory, "SharedMemoryHandle::setOwnershipOfMemory: Failed ownership of shared memory. Error: %" PUBLIC_LOG_STRING " (%x)", mach_error_string(kr), kr);
#else
    UNUSED_PARAM(memoryLedger);
    UNUSED_PARAM(processIdentity);
#endif
}

NODELETE static inline void* toPointer(mach_vm_address_t address)
{
    return reinterpret_cast<void*>(static_cast<uintptr_t>(address));
}

NODELETE static inline mach_vm_address_t toVMAddress(void* pointer)
{
    return static_cast<mach_vm_address_t>(reinterpret_cast<uintptr_t>(pointer));
}

RefPtr<SharedMemory> SharedMemory::allocate(size_t size)
{
    ASSERT(size);

    mach_vm_address_t address = 0;
    // Using VM_FLAGS_PURGABLE so that we can later transfer ownership of the memory via mach_memory_entry_ownership().
    kern_return_t kr = mach_vm_allocate(mach_task_self(), &address, size, VM_FLAGS_ANYWHERE | VM_FLAGS_PURGABLE);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "%p - SharedMemory::allocate: Failed to allocate mach_vm_allocate shared memory (%zu bytes). %" PUBLIC_LOG_STRING " (%x)", nullptr, size, mach_error_string(kr), kr);
        return nullptr;
    }

    Ref sharedMemory = adoptRef(*new SharedMemory);
    sharedMemory->m_size = size;
    sharedMemory->m_data = toPointer(address);
    sharedMemory->m_protection = Protection::ReadWrite;
    return WTF::move(sharedMemory);
}

NODELETE static inline vm_prot_t machProtection(SharedMemory::Protection protection)
{
    switch (protection) {
    case SharedMemory::Protection::ReadOnly:
        return VM_PROT_READ;
    case SharedMemory::Protection::ReadWrite:
        return VM_PROT_READ | VM_PROT_WRITE;
    }

    ASSERT_NOT_REACHED();
    return VM_PROT_NONE;
}

static MachSendRight makeMemoryEntry(size_t size, vm_offset_t offset, SharedMemory::Protection protection, mach_port_t parentEntry)
{
    memory_object_size_t memoryObjectSize = size;
    mach_port_t port = MACH_PORT_NULL;

    kern_return_t kr = mach_make_memory_entry_64(mach_task_self(), &memoryObjectSize, offset, machProtection(protection) | VM_PROT_IS_MASK | MAP_MEM_VM_SHARE | MAP_MEM_USE_DATA_ADDR, &port, parentEntry);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "SharedMemory::makeMemoryEntry: Failed to create a mach port for shared memory. Error: %" PUBLIC_LOG_STRING " (%x)", mach_error_string(kr), kr);
        return { };
    }

    RELEASE_ASSERT(memoryObjectSize >= size);

    return MachSendRight::adopt(port);
}

RefPtr<SharedMemory> SharedMemory::wrapMap(std::span<const uint8_t> data, Protection protection)
{
    ASSERT(!data.empty());

    auto handle = Handle::createVMShare(data, protection);
    if (!handle)
        return nullptr;

    Ref sharedMemory = adoptRef(*new SharedMemory);
    sharedMemory->m_size = data.size();
    sharedMemory->m_data = nullptr;
    sharedMemory->m_sendRight = WTF::move(handle->m_handle);
    sharedMemory->m_protection = protection;

    return sharedMemory;
}

RefPtr<SharedMemory> SharedMemory::wrapMapWithZeroedEdges(std::span<const uint8_t> data)
{
    ASSERT(!data.empty());

    auto start = reinterpret_cast<uintptr_t>(data.data());
    auto end = start + data.size();
    mach_vm_address_t pageStart = roundDownToMultipleOf(vm_page_size, static_cast<uintptr_t>(start));
    auto pageEnd = roundUpToMultipleOf(vm_page_size, end);
    auto interiorStart = roundUpToMultipleOf(vm_page_size, start);
    mach_vm_address_t interiorEnd = roundDownToMultipleOf(vm_page_size, static_cast<uintptr_t>(end));
    if (interiorStart >= interiorEnd)
        return nullptr;

    if (start == interiorStart && end == interiorEnd)
        return wrapMap(data, Protection::ReadOnly);

    auto compositeSize = pageEnd - pageStart;
    mach_vm_address_t composite = 0;
    kern_return_t kr = mach_vm_allocate(mach_task_self(), &composite, compositeSize, VM_FLAGS_ANYWHERE | VM_FLAGS_PURGABLE);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "SharedMemory::wrapMapWithZeroedEdges: Failed to allocate (%zu bytes). %" PUBLIC_LOG_STRING " (%x)", compositeSize, mach_error_string(kr), kr);
        return nullptr;
    }
    auto deallocateComposite = makeScopeExit([&] {
        mach_vm_deallocate(mach_task_self(), composite, compositeSize);
    });

    auto compositeInterior = composite + (interiorStart - pageStart);
    vm_prot_t currentProtection = VM_PROT_NONE;
    vm_prot_t maxProtection = VM_PROT_NONE;
    kr = mach_vm_remap(mach_task_self(), &compositeInterior, interiorEnd - interiorStart, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(), interiorStart, true, &currentProtection, &maxProtection, VM_INHERIT_NONE);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "SharedMemory::wrapMapWithZeroedEdges: Failed to remap (%zu bytes). %" PUBLIC_LOG_STRING " (%x)", interiorEnd - interiorStart, mach_error_string(kr), kr);
        return nullptr;
    }

    auto compositeSpan = unsafeMakeSpan(static_cast<uint8_t*>(toPointer(composite)), compositeSize);
    auto headSize = interiorStart - start;
    auto tailSize = end - interiorEnd;
    memcpySpan(compositeSpan.subspan(start - pageStart, headSize), data.first(headSize));
    memcpySpan(compositeSpan.subspan(interiorEnd - pageStart, tailSize), data.last(tailSize));

    if (mach_vm_protect(mach_task_self(), composite, compositeSize, true, VM_PROT_READ) != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "SharedMemory::wrapMapWithZeroedEdges: Failed to protect.");
        return nullptr;
    }

    return wrapMap(compositeSpan.subspan(start - pageStart, data.size()), Protection::ReadOnly);
}

RefPtr<SharedMemory> SharedMemory::map(Handle&& handle, Protection protection, CopyOnWrite copyOnWrite)
{
    vm_prot_t vmProtection = machProtection(protection);
    mach_vm_address_t mappedAddress = 0;

    kern_return_t kr = mach_vm_map(mach_task_self(), &mappedAddress, handle.m_size, 0, VM_FLAGS_ANYWHERE | VM_FLAGS_RETURN_DATA_ADDR, handle.m_handle.sendRight(), 0, copyOnWrite == CopyOnWrite::Yes, vmProtection, vmProtection, VM_INHERIT_NONE);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "%p - SharedMemory::map: Failed to map shared memory. %" PUBLIC_LOG_STRING " (%x)", nullptr, mach_error_string(kr), kr);
        return nullptr;
    }

    Ref sharedMemory = adoptRef(*new SharedMemory);
    sharedMemory->m_size = handle.m_size;
    sharedMemory->m_data = toPointer(mappedAddress);
    sharedMemory->m_protection = protection;

    return WTF::move(sharedMemory);
}

std::optional<SharedMemoryHandle> SharedMemoryHandle::createVMShare(std::span<const uint8_t> data, SharedMemoryProtection protection)
{
    // Creating a handle to an existing memory range implies that the ownership is never transferred.
    memory_object_size_t memoryObjectSize = data.size();
    mach_port_t port = MACH_PORT_NULL;
    const memory_object_offset_t offset = reinterpret_cast<uintptr_t>(data.data());
    kern_return_t kr = mach_make_memory_entry_64(mach_task_self(), &memoryObjectSize, offset, machProtection(protection) | VM_PROT_IS_MASK | MAP_MEM_VM_SHARE | MAP_MEM_USE_DATA_ADDR, &port, MACH_PORT_NULL);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(VirtualMemory, "Failed to create memory entry for shared memory. Error: %" PUBLIC_LOG_STRING " (%x)", mach_error_string(kr), kr);
        return std::nullopt;
    }
    auto result = WTF::MachSendRight::adopt(port);
    if (memoryObjectSize < data.size()) {
        RELEASE_LOG_ERROR(VirtualMemory, "Failed to create memory entry for shared memory. Unexpected memory object size with MAP_MEM_VM_SHARE: %lld < %zu at %llx", memoryObjectSize, data.size(), offset);
        ASSERT_WITH_MESSAGE(memoryObjectSize >= data.size(), "Unexpected memory object size with MAP_MEM_VM_SHARE: %lld < %zu at %llx", memoryObjectSize, data.size(), offset);
        return std::nullopt;
    }
    return std::optional<SharedMemoryHandle> { std::in_place, WTF::move(result), data.size() };
}

std::optional<SharedMemoryHandle> SharedMemoryHandle::createVMCopy(std::span<const uint8_t> data, SharedMemoryProtection protection)
{
    memory_object_size_t memoryObjectSize = data.size();
    mach_port_t port = MACH_PORT_NULL;
    const memory_object_offset_t offset = reinterpret_cast<uintptr_t>(data.data());
    kern_return_t kr = mach_make_memory_entry_64(mach_task_self(), &memoryObjectSize, offset, machProtection(protection) | VM_PROT_IS_MASK | MAP_MEM_VM_COPY | MAP_MEM_USE_DATA_ADDR, &port, MACH_PORT_NULL);
    if (kr != KERN_SUCCESS)
        return std::nullopt; // No redundant logging -- failing VM copy is expected for some WebKit use-cases.

    auto result = WTF::MachSendRight::adopt(port);
    if (memoryObjectSize < data.size()) {
        RELEASE_LOG_ERROR(VirtualMemory, "Failed to create memory entry for copy.");
        ASSERT_WITH_MESSAGE(memoryObjectSize >= data.size(), "Unexpected memory object size with copy: %lld < %zu at %llx", memoryObjectSize, data.size(), offset);
        return std::nullopt;
    }
    return std::optional<SharedMemoryHandle> { std::in_place, WTF::move(result), data.size() };
}

SharedMemory::~SharedMemory()
{
    if (m_data) {
        kern_return_t kr = mach_vm_deallocate(mach_task_self(), toVMAddress(m_data), m_size);
        if (kr != KERN_SUCCESS) {
            RELEASE_LOG_ERROR(VirtualMemory, "%p - SharedMemory::~SharedMemory: Failed to deallocate shared memory. %" PUBLIC_LOG_STRING " (%x)", this, mach_error_string(kr), kr);
            ASSERT_NOT_REACHED();
        }
    }
}

auto SharedMemory::createHandle(Protection protection) -> std::optional<Handle>
{
    auto sendRight = createSendRight(protection);
    if (!sendRight)
        return std::nullopt;
    return { Handle(WTF::move(sendRight), m_size) };
}

WTF::MachSendRight SharedMemory::createSendRight(Protection protection) const
{
    RELEASE_ASSERT(m_protection == protection || m_protection == Protection::ReadWrite && protection == Protection::ReadOnly);
    ASSERT(!!m_data ^ !!m_sendRight);

    if (m_sendRight && m_protection == protection)
        return MachSendRight { m_sendRight };

    ASSERT(m_data);
    return makeMemoryEntry(m_size, toVMAddress(m_data), protection, MACH_PORT_NULL);
}

RetainPtr<NSData> SharedMemory::toNSData() const
{
    return WTF::toNSData(span());
}

bool SharedMemory::isExclusive() const
{
#if HAVE(SAFE_MEMORY_TRANSFER)
    // Only memory mapped by mapTransfer() can be exclusive.
    if (!m_isTransferred || !m_data || !m_size)
        return false;

    // The content process only receives transferred memory from trusted processes.
    if (isInWebProcess())
        return true;

    // Memory from SharedMemory::allocate() always maps as a single region; anything else reads as not exclusive.
    mach_vm_address_t start = toVMAddress(m_data);
    mach_vm_address_t regionStart = start;
    mach_vm_size_t regionSize = 0;
    uint32_t depth = 0;
    vm_region_submap_short_info_data_64_t info { };
    mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
    if (mach_vm_region_recurse(mach_task_self(), &regionStart, &regionSize, &depth, reinterpret_cast<vm_region_recurse_info_t>(&info), &count) != KERN_SUCCESS)
        return false;
    if (regionStart > start || regionStart + regionSize < start + m_size)
        return false;
    if (info.is_submap || !(info.flags & VM_REGION_FLAG_EXCL_WRITE_ACCESS))
        return false;

    // The flag ignores purgeable state, and volatile memory can be emptied under us.
    // KERN_INVALID_ARGUMENT means the memory isn't purgeable.
    int state = 0;
    kern_return_t kr = mach_vm_purgable_control(mach_task_self(), start, VM_PURGABLE_GET_STATE, &state);
    if (kr == KERN_INVALID_ARGUMENT)
        return true;
    if (kr != KERN_SUCCESS)
        return false;
    state &= VM_PURGABLE_STATE_MASK;
    return state == VM_PURGABLE_NONVOLATILE || state == VM_PURGABLE_DENY;
#else
    return false;
#endif
}

} // namespace WebCore
