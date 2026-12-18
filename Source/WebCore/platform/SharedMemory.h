/*
 * Copyright (C) 2010-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2017 Sony Interactive Entertainment Inc.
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

#pragma once

#include <span>
#include <wtf/ArgumentCoder.h>
#include <wtf/Forward.h>
#include <wtf/Platform.h>
#include <wtf/ThreadSafeRefCounted.h>

#if USE(UNIX_DOMAIN_SOCKETS)
#include <wtf/unix/UnixFileDescriptor.h>
#endif

#if OS(WINDOWS)
#include <wtf/win/Win32Handle.h>
#endif

#if OS(DARWIN)
#include <wtf/MachSendRight.h>
#endif

#if PLATFORM(COCOA)
OBJC_CLASS NSData;
#endif

namespace WebCore {

class FragmentedSharedBuffer;
class ProcessIdentity;
class SharedBuffer;

enum class MemoryLedger : uint8_t { None, Default, Network, Media, Graphics, Neural };
enum class SharedMemoryProtection : bool { ReadOnly, ReadWrite };

WEBCORE_EXPORT bool isMemoryAttributionDisabled();

class SharedMemoryHandle {
public:
    using Type =
#if USE(UNIX_DOMAIN_SOCKETS)
        UnixFileDescriptor;
#elif OS(DARWIN)
        MachSendRight;
#elif OS(WINDOWS)
        Win32Handle;
#endif

    // Note: this function should not be used to share writable arbitrary malloc memory to
    // another process, as a misbehaving process needs to be destroyed before the memory
    // can be reused by malloc. Typically this is not possible to guarantee.
    // The memory objects must be controllable by the caller.
    WEBCORE_EXPORT static std::optional<SharedMemoryHandle> createVMShare(std::span<const uint8_t>, SharedMemoryProtection);
    // Creates copy that reuses current virtual memory mappings.
    WEBCORE_EXPORT static std::optional<SharedMemoryHandle> createVMCopy(std::span<const uint8_t>, SharedMemoryProtection);
    // Creates copy with new memory mappings.
    WEBCORE_EXPORT static std::optional<SharedMemoryHandle> createCopy(std::span<const uint8_t>, SharedMemoryProtection);

    SharedMemoryHandle(SharedMemoryHandle&&) = default;
#if USE(UNIX_DOMAIN_SOCKETS)
    explicit SharedMemoryHandle(const SharedMemoryHandle&);
#else
    explicit SharedMemoryHandle(const SharedMemoryHandle&) = default;
#endif
    NODELETE WEBCORE_EXPORT SharedMemoryHandle(SharedMemoryHandle::Type&&, uint64_t);

    SharedMemoryHandle& operator=(SharedMemoryHandle&&) = default;

    size_t size() const { return m_size; }

    // Take ownership of the memory for process memory accounting purposes.
    WEBCORE_EXPORT void takeOwnershipOfMemory(MemoryLedger) const;
    // Transfer ownership of the memory for process memory accounting purposes.
    WEBCORE_EXPORT void setOwnershipOfMemory(const WebCore::ProcessIdentity&, MemoryLedger) const;

#if USE(UNIX_DOMAIN_SOCKETS)
    UnixFileDescriptor releaseHandle();
#elif OS(DARWIN)
    MachSendRight releaseHandle() { return std::exchange(m_handle, MachSendRight { }); }
#endif

private:
    friend struct IPC::ArgumentCoder<SharedMemoryHandle>;
    friend class SharedMemory;

    Type m_handle;
    uint64_t m_size { 0 };
};

class SharedMemory : public ThreadSafeRefCounted<SharedMemory> {
public:
    using Handle = SharedMemoryHandle;
    using Protection = SharedMemoryProtection;
    enum class CopyOnWrite : bool { No, Yes };

    // FIXME: Change these factory functions to return Ref<SharedMemory> and crash on failure.
    WEBCORE_EXPORT static RefPtr<SharedMemory> allocate(size_t);
    WEBCORE_EXPORT static RefPtr<SharedMemory> copyBuffer(const WebCore::FragmentedSharedBuffer&);
    WEBCORE_EXPORT static RefPtr<SharedMemory> map(Handle&&, Protection, CopyOnWrite = CopyOnWrite::No);
    // Maps read-only and destroys the handle. Ownership of the memory can no longer be taken afterwards.
    WEBCORE_EXPORT static RefPtr<SharedMemory> mapTransfer(Handle&&);
    // When the reference is the memory's only one, clears it and returns a read-only handle, so that a receiver mapping
    // it with mapTransfer() gets exclusive access. The sender takes ownership of the memory with the ledger if given.
    // Returns { } and leaves the reference untouched otherwise.
    WEBCORE_EXPORT static std::optional<Handle> tryDonate(RefPtr<SharedMemory>&, std::optional<MemoryLedger>);
#if USE(UNIX_DOMAIN_SOCKETS)
    WEBCORE_EXPORT static RefPtr<SharedMemory> wrapMap(void*, size_t, int fileDescriptor);
#elif OS(DARWIN)
    WEBCORE_EXPORT static RefPtr<SharedMemory> wrapMap(std::span<const uint8_t>, Protection);

    // Like wrapMap() with Protection::ReadOnly, but only the interior pages of the shared memory
    // are virtual copies of pages from the input span. The first and last page may be physical
    // copies to prevent the receiver from reading non-page-aligned data adjacent to the input span.
    WEBCORE_EXPORT static RefPtr<SharedMemory> wrapMapWithZeroedEdges(std::span<const uint8_t>);
#endif

    WEBCORE_EXPORT ~SharedMemory();

    WEBCORE_EXPORT std::optional<Handle> createHandle(Protection);

    size_t size() const { return m_size; }

    std::span<const uint8_t> span() const LIFETIME_BOUND { return unsafeMakeSpan(static_cast<const uint8_t*>(m_data), m_size); }
    std::span<uint8_t> mutableSpan() const LIFETIME_BOUND { return unsafeMakeSpan(static_cast<uint8_t*>(m_data), m_size); }

#if OS(WINDOWS)
    HANDLE handle() const { return m_handle.get(); }
#endif

#if PLATFORM(COCOA)
    Protection protection() const { return m_protection; }
    WEBCORE_EXPORT RetainPtr<NSData> toNSData() const;
#endif

    WEBCORE_EXPORT Ref<WebCore::SharedBuffer> createSharedBuffer(size_t, std::optional<MemoryLedger> = { }) const;

    // True when a mapping from mapTransfer() is the only reference to the memory, so no other process can modify it.
    WEBCORE_EXPORT bool isExclusive() const;
    // Wraps the memory when isExclusive(), copies it otherwise.
    WEBCORE_EXPORT Ref<WebCore::SharedBuffer> createIsolatedSharedBuffer(size_t) const;

private:
#if OS(DARWIN)
    MachSendRight createSendRight(Protection) const;
#endif

    size_t m_size;
    void* m_data;
#if PLATFORM(COCOA)
    Protection m_protection;
#endif
    bool m_isTransferred { false };

#if USE(UNIX_DOMAIN_SOCKETS)
    UnixFileDescriptor m_fileDescriptor;
    bool m_isWrappingMap { false };
#elif OS(DARWIN)
    MachSendRight m_sendRight;
#elif OS(WINDOWS)
    Win32Handle m_handle;
#endif
};

} // namespace WebCore
