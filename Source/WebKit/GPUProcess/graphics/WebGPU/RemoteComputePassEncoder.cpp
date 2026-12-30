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
#include "RemoteComputePassEncoder.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "RemoteComputePassEncoderMessages.h"
#include "StreamServerConnection.h"
#include "WebGPUObjectHeap.h"
#include <WebCore/WebGPUCppAPI.h>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteComputePassEncoder);

RemoteComputePassEncoder::RemoteComputePassEncoder(::WebGPU::ComputePassEncoder& computePassEncoder, WebGPU::ObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, RemoteGPU& gpu, WebGPUComputePassEncoderIdentifier identifier)
    : m_backing(computePassEncoder)
    , m_objectHeap(objectHeap)
    , m_streamConnection(WTF::move(streamConnection))
    , m_gpu(gpu)
    , m_identifier(identifier)
{
    protect(m_streamConnection)->startReceivingMessages(*this, Messages::RemoteComputePassEncoder::messageReceiverName(), m_identifier.toUInt64());
}

RemoteComputePassEncoder::~RemoteComputePassEncoder() = default;

void RemoteComputePassEncoder::destruct()
{
    protect(m_objectHeap)->removeObject(m_identifier);
}

void RemoteComputePassEncoder::stopListeningForIPC()
{
    protect(m_streamConnection)->stopReceivingMessages(Messages::RemoteComputePassEncoder::messageReceiverName(), m_identifier.toUInt64());
}

void RemoteComputePassEncoder::setPipeline(WebGPUComputePipelineIdentifier computePipeline)
{
    auto convertedComputePipeline = protect(m_objectHeap)->get(computePipeline);
    ASSERT(convertedComputePipeline);
    if (!convertedComputePipeline)
        return;

    protect(m_backing)->setPipeline(protect(*convertedComputePipeline));
}

void RemoteComputePassEncoder::dispatch(uint32_t workgroupCountX, uint32_t workgroupCountY, uint32_t workgroupCountZ)
{
    protect(m_backing)->dispatch(workgroupCountX, workgroupCountY, workgroupCountZ);
}

void RemoteComputePassEncoder::dispatchIndirect(WebGPUBufferIdentifier indirectBuffer, uint64_t indirectOffset)
{
    auto convertedIndirectBuffer = protect(m_objectHeap)->get(indirectBuffer);
    ASSERT(convertedIndirectBuffer);
    if (!convertedIndirectBuffer)
        return;

    protect(m_backing)->dispatchIndirect(protect(*convertedIndirectBuffer), indirectOffset);
}

void RemoteComputePassEncoder::end()
{
    protect(m_backing)->end();
}

void RemoteComputePassEncoder::setBindGroup(uint32_t index, std::optional<WebGPUBindGroupIdentifier> bindGroup,
    std::optional<Vector<uint32_t>>&& offsets)
{
    if (!bindGroup) {
        protect(m_backing)->setBindGroup(index, nullptr, offsets ? std::optional { offsets->span() } : std::nullopt);
        return;
    }

    RefPtr convertedBindGroup = protect(m_objectHeap)->get(*bindGroup);
    ASSERT(convertedBindGroup);
    if (!convertedBindGroup)
        return;

    protect(m_backing)->setBindGroup(index, convertedBindGroup.get(), offsets ? std::optional { offsets->span() } : std::nullopt);
}

void RemoteComputePassEncoder::setImmediates(uint32_t rangeOffset, Vector<uint32_t>&& data)
{
    protect(m_backing)->setImmediates(rangeOffset, asByteSpan(borrow(data)->span()));
}

void RemoteComputePassEncoder::pushDebugGroup(String&& groupLabel)
{
    protect(m_backing)->pushDebugGroup(groupLabel.releaseImpl());
}

void RemoteComputePassEncoder::popDebugGroup()
{
    protect(m_backing)->popDebugGroup();
}

void RemoteComputePassEncoder::insertDebugMarker(String&& markerLabel)
{
    protect(m_backing)->insertDebugMarker(markerLabel.releaseImpl());
}

void RemoteComputePassEncoder::setLabel(String&& label)
{
    protect(m_backing)->setLabel(label.releaseImpl());
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
