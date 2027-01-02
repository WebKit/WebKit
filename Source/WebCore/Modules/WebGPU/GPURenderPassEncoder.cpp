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
#include "GPURenderPassEncoder.h"

#if ENABLE(WEBGPU)

#include "ExceptionOr.h"
#include "GPUBindGroup.h"
#include "GPUBuffer.h"
#include "GPUCommandEncoder.h"
#include "GPUDevice.h"
#include "GPUQuerySet.h"
#include "GPURenderBundle.h"
#include "GPURenderPipeline.h"
#include "InspectorInstrumentation.h"
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/Scope.h>

namespace WebCore {

static RefPtr<WebGPU::RenderPipeline> applyInspectorPipelineHighlight(WebGPU::RenderPassEncoder& encoder, GPURenderPipeline& pipeline, unsigned canvasColorAttachmentMask)
{
    if (!canvasColorAttachmentMask)
        return nullptr;

    RefPtr highlightedPipeline = InspectorInstrumentation::renderPipelineForWebGPUHighlighting(pipeline, canvasColorAttachmentMask);
    if (!highlightedPipeline)
        return nullptr;

    encoder.setPipeline(*highlightedPipeline);
    encoder.setBlendConstant(WebGPU::Color { 111.0 / 255.0, 168.0 / 255.0, 220.0 / 255.0, 2.0 / 3.0 });
    return highlightedPipeline;
}

static void restorePipelineAfterInspectorHighlight(WebGPU::RenderPassEncoder& encoder, GPURenderPipeline& pipeline, const GPUColor& blendConstant)
{
    encoder.setPipeline(protect(pipeline.backing()));
    encoder.setBlendConstant(convertToBacking(blendConstant));
}

GPURenderPassEncoder::GPURenderPassEncoder(Ref<WebGPU::RenderPassEncoder>&& backing, String&& label, GPUCommandEncoder& commandEncoder, uint8_t canvasColorAttachmentMask)
    : m_backing(WTF::move(backing))
    , m_label(WTF::move(label))
    , m_device(commandEncoder.device())
    , m_commandEncoder(commandEncoder)
    , m_canvasColorAttachmentMask(canvasColorAttachmentMask)
{
}

bool GPURenderPassEncoder::hasActiveInspectorCanvasCallTracer() const
{
    RefPtr device = m_device;
    return device && device->hasActiveInspectorCanvasCallTracer();
}

GPUDevice* GPURenderPassEncoder::device() const
{
    return m_device;
}

String GPURenderPassEncoder::label() const
{
    return m_overrideLabel ? *m_overrideLabel : m_label;
}

void GPURenderPassEncoder::setLabel(String&& label)
{
    m_label = label;
    protect(backing())->setLabel(label.releaseImpl());
}

void GPURenderPassEncoder::setPipeline(const GPURenderPipeline& renderPipeline)
{
    m_currentPipeline = renderPipeline;
    protect(backing())->setPipeline(protect(renderPipeline.backing()));
}

void GPURenderPassEncoder::setIndexBuffer(GPUBuffer& buffer, GPUIndexFormat indexFormat, GPUSize64 offset, std::optional<GPUSize64> size)
{
    protect(backing())->setIndexBuffer(buffer.backing(), convertToBacking(indexFormat), offset, size);
}

void GPURenderPassEncoder::setVertexBuffer(GPUIndex32 slot, GPUBuffer* buffer, GPUSize64 offset, std::optional<GPUSize64> size)
{
    protect(backing())->setVertexBuffer(slot, buffer ? &buffer->backing() : nullptr, offset, size);
}

void GPURenderPassEncoder::draw(GPUSize32 vertexCount, GPUSize32 instanceCount,
    GPUSize32 firstVertex, GPUSize32 firstInstance)
{
    RefPtr pipeline = m_currentPipeline;
    if (pipeline && InspectorInstrumentation::isWebGPURenderPipelineDisabled(*pipeline)) [[unlikely]]
        return;

    Ref protectedBacking = backing();

    RefPtr highlightedPipeline = pipeline ? applyInspectorPipelineHighlight(protectedBacking, *pipeline, m_canvasColorAttachmentMask) : nullptr;
    auto restorePipeline = makeScopeExit([&] {
        if (highlightedPipeline)
            restorePipelineAfterInspectorHighlight(protectedBacking, *pipeline, m_blendConstant);
    });

    protectedBacking->draw(vertexCount, instanceCount, firstVertex, firstInstance);
}

void GPURenderPassEncoder::drawIndexed(GPUSize32 indexCount, GPUSize32 instanceCount,
    GPUSize32 firstIndex,
    GPUSignedOffset32 baseVertex,
    GPUSize32 firstInstance)
{
    RefPtr pipeline = m_currentPipeline;
    if (pipeline && InspectorInstrumentation::isWebGPURenderPipelineDisabled(*pipeline)) [[unlikely]]
        return;

    Ref protectedBacking = backing();

    RefPtr highlightedPipeline = pipeline ? applyInspectorPipelineHighlight(protectedBacking, *pipeline, m_canvasColorAttachmentMask) : nullptr;
    auto restorePipeline = makeScopeExit([&] {
        if (highlightedPipeline)
            restorePipelineAfterInspectorHighlight(protectedBacking, *pipeline, m_blendConstant);
    });

    protectedBacking->drawIndexed(indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
}

void GPURenderPassEncoder::drawIndirect(GPUBuffer& indirectBuffer, GPUSize64 indirectOffset)
{
    RefPtr pipeline = m_currentPipeline;
    if (pipeline && InspectorInstrumentation::isWebGPURenderPipelineDisabled(*pipeline)) [[unlikely]]
        return;

    Ref protectedBacking = backing();

    RefPtr highlightedPipeline = pipeline ? applyInspectorPipelineHighlight(protectedBacking, *pipeline, m_canvasColorAttachmentMask) : nullptr;
    auto restorePipeline = makeScopeExit([&] {
        if (highlightedPipeline)
            restorePipelineAfterInspectorHighlight(protectedBacking, *pipeline, m_blendConstant);
    });

    protectedBacking->drawIndirect(indirectBuffer.backing(), indirectOffset);
}

void GPURenderPassEncoder::drawIndexedIndirect(GPUBuffer& indirectBuffer, GPUSize64 indirectOffset)
{
    RefPtr pipeline = m_currentPipeline;
    if (pipeline && InspectorInstrumentation::isWebGPURenderPipelineDisabled(*pipeline)) [[unlikely]]
        return;

    Ref protectedBacking = backing();

    RefPtr highlightedPipeline = pipeline ? applyInspectorPipelineHighlight(protectedBacking, *pipeline, m_canvasColorAttachmentMask) : nullptr;
    auto restorePipeline = makeScopeExit([&] {
        if (highlightedPipeline)
            restorePipelineAfterInspectorHighlight(protectedBacking, *pipeline, m_blendConstant);
    });

    protectedBacking->drawIndexedIndirect(indirectBuffer.backing(), indirectOffset);
}

void GPURenderPassEncoder::setBindGroup(GPUIndex32 index, const GPUBindGroup* bindGroup,
    std::optional<Vector<GPUBufferDynamicOffset>>&& dynamicOffsets)
{
    protect(backing())->setBindGroup(index, bindGroup ? &bindGroup->backing() : nullptr, dynamicOffsets ? std::optional { dynamicOffsets->span() } : std::nullopt);
}

ExceptionOr<void> GPURenderPassEncoder::setBindGroup(GPUIndex32 index, const GPUBindGroup* bindGroup,
    const Uint32Array& dynamicOffsetsData,
    GPUSize64 dynamicOffsetsDataStart,
    GPUSize32 dynamicOffsetsDataLength)
{
    auto offset = checkedSum<uint64_t>(dynamicOffsetsDataStart, dynamicOffsetsDataLength);
    if (offset.hasOverflowed() || offset > dynamicOffsetsData.length())
        return Exception { ExceptionCode::RangeError, "dynamic offsets overflowed"_s };

    protect(backing())->setBindGroup(index, bindGroup ? &bindGroup->backing() : nullptr, std::optional { dynamicOffsetsData.typedSpan().subspan(dynamicOffsetsDataStart, dynamicOffsetsDataLength) });
    return { };
}

ExceptionOr<void> GPURenderPassEncoder::setImmediates(GPUSize32 rangeOffset, BufferSource&& data, GPUSize64 optionalDataOffset, std::optional<GPUSize64> optionalSize)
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

void GPURenderPassEncoder::pushDebugGroup(String&& groupLabel)
{
    protect(backing())->pushDebugGroup(groupLabel.releaseImpl());
}

void GPURenderPassEncoder::popDebugGroup()
{
    protect(backing())->popDebugGroup();
}

void GPURenderPassEncoder::insertDebugMarker(String&& markerLabel)
{
    protect(backing())->insertDebugMarker(markerLabel.releaseImpl());
}

void GPURenderPassEncoder::setViewport(float x, float y,
    float width, float height,
    float minDepth, float maxDepth)
{
    protect(backing())->setViewport(x, y, width, height, minDepth, maxDepth);
}

void GPURenderPassEncoder::setScissorRect(GPUIntegerCoordinate x, GPUIntegerCoordinate y,
    GPUIntegerCoordinate width, GPUIntegerCoordinate height)
{
    protect(backing())->setScissorRect(x, y, width, height);
}

void GPURenderPassEncoder::setBlendConstant(GPUColor color)
{
    m_blendConstant = WTF::move(color);
    protect(backing())->setBlendConstant(convertToBacking(m_blendConstant));
}

void GPURenderPassEncoder::setStencilReference(GPUStencilValue stencilValue)
{
    protect(backing())->setStencilReference(stencilValue);
}

void GPURenderPassEncoder::beginOcclusionQuery(GPUSize32 queryIndex)
{
    protect(backing())->beginOcclusionQuery(queryIndex);
}

void GPURenderPassEncoder::endOcclusionQuery()
{
    protect(backing())->endOcclusionQuery();
}

void GPURenderPassEncoder::executeBundles(Vector<Ref<GPURenderBundle>>&& bundles)
{
    auto result = WTF::map(bundles, [](auto& bundle) -> Ref<WebGPU::RenderBundle> {
        return bundle->backing();
    });
    protect(backing())->executeBundles(borrow(result)->span());
    m_currentPipeline = nullptr;
}

void GPURenderPassEncoder::end()
{
    protect(backing())->end();
    m_currentPipeline = nullptr;
    if (RefPtr commandEncoder = m_commandEncoder)
        commandEncoder->releaseBackingWhenFinished(*this);
    else
        releaseBacking();
}

void GPURenderPassEncoder::releaseBacking()
{
    if (RefPtr device = m_device) {
        m_overrideLabel = label();
        m_backing = device->invalidRenderPassEncoder();
    }
}

}

#endif // ENABLE(WEBGPU)
