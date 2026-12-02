/*
 * Copyright (C) 2018-2022 Apple Inc. All rights reserved.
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
#include "SharedBufferReference.h"

#include "Decoder.h"
#include "Encoder.h"
#include <WebCore/SharedMemory.h>

namespace IPC {

using namespace WebCore;

#if !USE(UNIX_DOMAIN_SOCKETS)
SharedBufferReference::SharedBufferReference(std::optional<SerializableBuffer>&& serializableBuffer)
{
    if (!serializableBuffer)
        return;

    if (!serializableBuffer->size) {
        m_buffer = SharedBuffer::create();
        return;
    }

    if (!serializableBuffer->handle)
        return;

    if (auto ledger = serializableBuffer->ledger)
        serializableBuffer->handle->takeOwnershipOfMemory(*ledger);

    RefPtr sharedMemoryBuffer = SharedMemory::mapTransfer(WTF::move(*serializableBuffer->handle));
    if (!sharedMemoryBuffer || sharedMemoryBuffer->size() < serializableBuffer->size)
        return;

    m_size = serializableBuffer->size;
    m_memory = WTF::move(sharedMemoryBuffer);
}

auto SharedBufferReference::serializableBuffer() const -> std::optional<SerializableBuffer>
{
    if (isNull())
        return std::nullopt;
    if (!m_size)
        return SerializableBuffer { 0, std::nullopt, std::nullopt };
    auto sharedMemoryBuffer = m_memory ? m_memory : SharedMemory::copyBuffer(protect(*m_buffer));
    if (!sharedMemoryBuffer)
        return std::nullopt;
    auto handle = sharedMemoryBuffer->createHandle(SharedMemory::Protection::ReadOnly);
    if (handle && m_senderLedger)
        handle->takeOwnershipOfMemory(*m_senderLedger);
    return SerializableBuffer { m_size, WTF::move(handle), m_receiverLedger };
}
#endif

RefPtr<WebCore::SharedBuffer> SharedBufferReference::unsafeBuffer() const
{
#if !USE(UNIX_DOMAIN_SOCKETS)
    RELEASE_ASSERT_WITH_MESSAGE(isEmpty() || (!m_buffer && m_memory), "Must only be called on IPC's receiver side");

    if (RefPtr memory = m_memory)
        return memory->createSharedBuffer(m_size);
#endif
    if (RefPtr buffer = m_buffer)
        return buffer->makeContiguous();
    return nullptr;
}

std::span<const uint8_t> SharedBufferReference::span() const LIFETIME_BOUND
{
#if !USE(UNIX_DOMAIN_SOCKETS)
    RELEASE_ASSERT_WITH_MESSAGE(isEmpty() || (!m_buffer && m_memory), "Must only be called on IPC's receiver side");

    if (m_memory)
        return m_memory->span().first(m_size);
#endif
    if (!m_buffer)
        return { };

    if (!m_buffer->isContiguous())
        m_buffer = protect(m_buffer)->makeContiguous();

    return protect(downcast<SharedBuffer>(*m_buffer))->span().first(m_size);
}

RefPtr<WebCore::SharedMemory> SharedBufferReference::sharedCopy() const
{
    if (!m_size)
        return nullptr;
    return SharedMemory::copyBuffer(*unsafeBuffer());
}

RefPtr<WebCore::SharedBuffer> SharedBufferReference::exclusiveBuffer() const
{
    RefPtr memory = m_memory;
    if (!memory || !memory->isExclusive())
        return nullptr;
    return memory->createSharedBuffer(m_size);
}

Ref<WebCore::SharedBuffer> SharedBufferReference::isolatedBuffer() const
{
    if (RefPtr memory = m_memory)
        return memory->createIsolatedSharedBuffer(m_size);
    if (RefPtr buffer = m_buffer)
        return buffer->makeContiguous();
    return SharedBuffer::create();
}

} // namespace IPC
