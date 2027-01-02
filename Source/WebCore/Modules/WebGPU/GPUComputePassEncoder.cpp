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
#include "GPUComputePassEncoder.h"

#if ENABLE(WEBGPU)

#include "ExceptionOr.h"
#include "GPUBindGroup.h"
#include "GPUBuffer.h"
#include "GPUCommandEncoder.h"
#include "GPUComputePipeline.h"
#include "GPUDevice.h"
#include "GPUQuerySet.h"
#include <wtf/CheckedArithmetic.h>

namespace WebCore {

GPUComputePassEncoder::GPUComputePassEncoder(Ref<WebGPU::ComputePassEncoder>&& backing, String&& label, GPUCommandEncoder& commandEncoder)
    : m_backing(WTF::move(backing))
    , m_label(WTF::move(label))
    , m_device(commandEncoder.device())
    , m_commandEncoder(commandEncoder)
{
}

bool GPUComputePassEncoder::hasActiveInspectorCanvasCallTracer() const
{
    RefPtr device = m_device;
    return device && device->hasActiveInspectorCanvasCallTracer();
}

GPUDevice* GPUComputePassEncoder::device() const
{
    return m_device;
}

String GPUComputePassEncoder::label() const
{
    return m_overrideLabel ? *m_overrideLabel : m_label;
}

void GPUComputePassEncoder::setLabel(String&& label)
{
    m_label = label;
    protect(backing())->setLabel(label.releaseImpl());
}

void GPUComputePassEncoder::setPipeline(const GPUComputePipeline& computePipeline)
{
    protect(backing())->setPipeline(protect(computePipeline.backing()));
}

void GPUComputePassEncoder::dispatchWorkgroups(GPUSize32 workgroupCountX, GPUSize32 workgroupCountY, GPUSize32 workgroupCountZ)
{
    protect(backing())->dispatch(workgroupCountX, workgroupCountY, workgroupCountZ);
}

void GPUComputePassEncoder::dispatchWorkgroupsIndirect(const GPUBuffer& indirectBuffer, GPUSize64 indirectOffset)
{
    protect(backing())->dispatchIndirect(indirectBuffer.backing(), indirectOffset);
}

void GPUComputePassEncoder::end()
{
    protect(backing())->end();
    if (RefPtr commandEncoder = m_commandEncoder)
        commandEncoder->releaseBackingWhenFinished(*this);
    else
        releaseBacking();
}

void GPUComputePassEncoder::releaseBacking()
{
    if (RefPtr device = m_device) {
        m_overrideLabel = label();
        m_backing = device->invalidComputePassEncoder();
    }
}

void GPUComputePassEncoder::setBindGroup(GPUIndex32 index, const GPUBindGroup* bindGroup,
    std::optional<Vector<GPUBufferDynamicOffset>>&& dynamicOffsets)
{
    protect(backing())->setBindGroup(index, bindGroup ? &bindGroup->backing() : nullptr, dynamicOffsets ? std::optional { dynamicOffsets->span() } : std::nullopt);
}

ExceptionOr<void> GPUComputePassEncoder::setBindGroup(GPUIndex32 index, const GPUBindGroup* bindGroup,
    const JSC::Uint32Array& dynamicOffsetsData,
    GPUSize64 dynamicOffsetsDataStart,
    GPUSize32 dynamicOffsetsDataLength)
{
    auto offset = checkedSum<uint64_t>(dynamicOffsetsDataStart, dynamicOffsetsDataLength);
    if (offset.hasOverflowed() || offset > dynamicOffsetsData.length())
        return Exception { ExceptionCode::RangeError, "dynamic offsets overflowed"_s };

    protect(backing())->setBindGroup(index, bindGroup ? &bindGroup->backing() : nullptr, std::optional { dynamicOffsetsData.typedSpan().subspan(dynamicOffsetsDataStart, dynamicOffsetsDataLength) });
    return { };
}

ExceptionOr<void> GPUComputePassEncoder::setImmediates(GPUSize32 rangeOffset, BufferSource&& data, GPUSize64 optionalDataOffset, std::optional<GPUSize64> optionalSize)
{
    auto elementSize = data.switchOn(
        [&](const Ref<JSC::ArrayBufferView>& bufferView) {
            return static_cast<GPUSize64>(JSC::elementSize(bufferView->getType()));
        },
        [&](const Ref<JSC::ArrayBuffer>&) {
            return static_cast<GPUSize64>(1);
        }
    );
    CheckedUint64 dataOffset = CheckedUint64 { elementSize } * optionalDataOffset;
    size_t dataSize = data.byteLength();
    if (dataOffset.hasOverflowed() || dataOffset.value() > dataSize)
        return Exception { ExceptionCode::OperationError };
    CheckedUint64 contentSize = optionalSize.has_value() ? (CheckedUint64 { elementSize } * optionalSize.value()) : CheckedUint64 { dataSize - dataOffset.value() };
    CheckedUint64 endOffset = dataOffset + contentSize;
    if (contentSize.hasOverflowed() || endOffset.hasOverflowed() || endOffset.value() > dataSize || (contentSize.value() % 4))
        return Exception { ExceptionCode::OperationError };

    protect(backing())->setImmediates(rangeOffset, data.span().subspan(dataOffset.value(), contentSize.value()));
    return { };
}

void GPUComputePassEncoder::pushDebugGroup(String&& groupLabel)
{
    protect(backing())->pushDebugGroup(groupLabel.releaseImpl());
}

void GPUComputePassEncoder::popDebugGroup()
{
    protect(backing())->popDebugGroup();
}

void GPUComputePassEncoder::insertDebugMarker(String&& markerLabel)
{
    protect(backing())->insertDebugMarker(markerLabel.releaseImpl());
}

}

#endif // ENABLE(WEBGPU)
