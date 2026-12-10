/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
#include "RemoteBuffer.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "Logging.h"
#include "RemoteBufferMessages.h"
#include "RemoteBufferProxy.h"
#include "StreamServerConnection.h"
#include "WebGPUObjectHeap.h"

#include <WebCore/SharedMemory.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/TZoneMalloc.h>

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_streamConnection)
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, m_streamConnection, completion)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteBuffer);

RemoteBuffer::RemoteBuffer(::WebGPU::Buffer& buffer, WebGPU::ObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, RemoteGPU& gpu, bool mappedAtCreation, WebGPUBufferIdentifier identifier)
    : m_backing(buffer)
    , m_objectHeap(objectHeap)
    , m_streamConnection(WTF::move(streamConnection))
    , m_gpu(gpu)
    , m_identifier(identifier)
    , m_isMapped(mappedAtCreation)
    , m_mapModeFlags(mappedAtCreation ? OptionSet<::WebGPU::MapMode>(::WebGPU::MapMode::Write) : OptionSet<::WebGPU::MapMode>())
{
    protect(m_streamConnection)->startReceivingMessages(*this, Messages::RemoteBuffer::messageReceiverName(), m_identifier.toUInt64());
}

RemoteBuffer::~RemoteBuffer() = default;

void RemoteBuffer::stopListeningForIPC()
{
    protect(m_streamConnection)->stopReceivingMessages(Messages::RemoteBuffer::messageReceiverName(), m_identifier.toUInt64());
}

void RemoteBuffer::mapAsync(OptionSet<::WebGPU::MapMode> mapModeFlags, uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(bool, std::optional<Vector<uint8_t>>&&)>&& callback)
{
    if (m_pendingMap) {
        callback(false, std::nullopt);
        return;
    }

    m_pendingMap = true;

    protect(m_backing)->mapAsync(mapModeFlags, offset, size, [protectedThis = Ref<RemoteBuffer>(*this), callback = WTF::move(callback), mapModeFlags, offset, size](bool success) mutable {
        bool mapWasPending = protectedThis->m_pendingMap;
        protectedThis->m_pendingMap = false;
        if (!success) {
            callback(false, std::nullopt);
            return;
        }

        std::optional<Vector<uint8_t>> data;
        if (mapWasPending) {
            protectedThis->m_isMapped = true;
            protectedThis->m_mapModeFlags = mapModeFlags;
            if (size) {
                uint64_t rangeSize = *size;
                if (!rangeSize)
                    data = Vector<uint8_t> { };
                else if (rangeSize <= WebGPU::maxCrossProcessResourceCopySize) {
                    auto bufferContents = protect(protectedThis->m_backing)->getBufferContents();
                    if (offset <= bufferContents.size() && rangeSize <= bufferContents.size() - offset)
                        data = Vector<uint8_t> { bufferContents.subspan(offset, rangeSize) };
                }
            }
        }
        callback(true, WTF::move(data));
    });
}

void RemoteBuffer::getMappedRange(uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& callback)
{
    MESSAGE_CHECK_COMPLETION(m_isMapped, callback(std::nullopt));
    protect(m_backing)->getMappedRange(offset, size, [protectedThis = protect(*this), &callback] (auto mappedRange) {
        protectedThis->m_isMapped = true;
        callback(mappedRange);
    });
}

void RemoteBuffer::unmap()
{
    if (m_isMapped || m_pendingMap)
        protect(m_backing)->unmap();
    m_isMapped = false;
    m_pendingMap = false;
    m_mapModeFlags = { };
}

void RemoteBuffer::copyWithCopy(Vector<uint8_t>&& data, uint64_t offset)
{
    if (m_pendingMap || !m_isMapped || !m_mapModeFlags.contains(::WebGPU::MapMode::Write))
        return;

    auto buffer = protect(m_backing)->getBufferContents();
    if (buffer.empty())
        return;

    auto dataSize = data.size();
    auto endOffset = checkedSum<size_t>(offset, dataSize);
    if (endOffset.hasOverflowed() || endOffset.value() > buffer.size())
        return;

    memcpySpan(buffer.subspan(offset), data.span());
}

void RemoteBuffer::copy(std::optional<WebCore::SharedMemoryHandle>&& dataHandle, uint64_t offset, CompletionHandler<void(bool)>&& completionHandler)
{
    if (m_pendingMap || !m_isMapped || !m_mapModeFlags.contains(::WebGPU::MapMode::Write)) {
        completionHandler(false);
        return;
    }

    auto sharedData = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    auto data = sharedData ? sharedData->span() : std::span<const uint8_t> { };
    if (data.size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }

#if !ENABLE(WEBGPU_SWIFT)
    auto buffer = protect(m_backing)->getBufferContents();
    if (buffer.empty()) {
        completionHandler(false);
        return;
    }

    auto endOffset = checkedSum<size_t>(offset, data.size());
    if (endOffset.hasOverflowed() || endOffset.value() > buffer.size()) {
        completionHandler(false);
        return;
    }

    memcpySpan(buffer.subspan(offset), data);
#else
    backing().copyFrom(data, offset);
#endif
    completionHandler(true);

}

void RemoteBuffer::destroy()
{
    unmap();
    protect(m_backing)->destroy();
}

void RemoteBuffer::destruct()
{
    protect(m_objectHeap)->removeObject(m_identifier);
}

void RemoteBuffer::setLabel(String&& label)
{
    protect(m_backing)->setLabel(WTF::move(label));
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
