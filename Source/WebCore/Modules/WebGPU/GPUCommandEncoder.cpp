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
#include "GPUCommandEncoder.h"

#if ENABLE(WEBGPU)

#include "ExceptionOr.h"
#include "GPUBuffer.h"
#include "GPUCommandBuffer.h"
#include "GPUDevice.h"
#include "GPUQuerySet.h"
#include <wtf/Borrow.h>

namespace WebCore {

static bool isCanvasBacking(const auto& textureOrView)
{
    return WTF::switchOn(textureOrView, [](const auto& value) {
        return value->isCanvasBacking();
    });
}

static uint8_t canvasColorAttachmentMaskForDescriptor(const GPURenderPassDescriptor& descriptor)
{
    uint8_t result = 0;
    Borrow colorAttachments { descriptor.colorAttachments };
    for (size_t i = 0; i < colorAttachments->size() && i < 8; ++i) {
        auto& colorAttachment = colorAttachments[i];
        if (!colorAttachment)
            continue;
        bool rendersDirectlyToCanvas = isCanvasBacking(colorAttachment->view);
        // Highlighting also modifies a multisample source attachment, so only do so when the page discards that source after resolving it to the canvas.
        bool safelyResolvesToCanvas = colorAttachment->storeOp == GPUStoreOp::Discard && colorAttachment->resolveTarget && isCanvasBacking(*colorAttachment->resolveTarget);
        if (rendersDirectlyToCanvas || safelyResolvesToCanvas)
            result |= static_cast<uint8_t>(1 << i);
    }
    return result;
}

GPUCommandEncoder::GPUCommandEncoder(Ref<WebGPU::CommandEncoder>&& backing, String&& label, GPUDevice& device)
    : m_backing(WTF::move(backing))
    , m_label(WTF::move(label))
    , m_device(device)
{
}

bool GPUCommandEncoder::hasActiveInspectorCanvasCallTracer() const
{
    RefPtr device = m_device;
    return device && device->hasActiveInspectorCanvasCallTracer();
}

GPUDevice* GPUCommandEncoder::device() const
{
    return m_device;
}

String GPUCommandEncoder::label() const
{
    return m_overrideLabel ? *m_overrideLabel : m_label;
}

void GPUCommandEncoder::setLabel(String&& label)
{
    m_label = label;
    protect(backing())->setLabel(label.releaseImpl());
}

ExceptionOr<Ref<GPURenderPassEncoder>> GPUCommandEncoder::beginRenderPass(const GPURenderPassDescriptor& renderPassDescriptor)
{
    auto canvasColorAttachmentMask = canvasColorAttachmentMaskForDescriptor(renderPassDescriptor);
    Vector<std::optional<WebGPU::RenderPassColorAttachment>> colorAttachments;
    RefPtr encoder = protect(backing())->beginRenderPass(renderPassDescriptor.convertToBacking(colorAttachments));
    if (!encoder)
        return Exception { ExceptionCode::InvalidStateError, "GPUCommandEncoder.beginRenderPass: Unable to begin render pass."_s };
    return GPURenderPassEncoder::create(encoder.releaseNonNull(), String { renderPassDescriptor.label }, *this, canvasColorAttachmentMask);
}

ExceptionOr<Ref<GPUComputePassEncoder>> GPUCommandEncoder::beginComputePass(const std::optional<GPUComputePassDescriptor>& computePassDescriptor)
{
    RefPtr computePass = protect(backing())->beginComputePass(computePassDescriptor ? std::optional { computePassDescriptor->convertToBacking() } : std::nullopt);
    if (!computePass)
        return Exception { ExceptionCode::InvalidStateError, "GPUCommandEncoder.beginComputePass: Unable to begin compute pass."_s };
    return GPUComputePassEncoder::create(computePass.releaseNonNull(), computePassDescriptor ? String { computePassDescriptor->label } : String { }, *this);
}

void GPUCommandEncoder::copyBufferToBuffer(
    const GPUBuffer& source,
    GPUBuffer& destination,
    std::optional<GPUSize64> size)
{
    return copyBufferToBuffer(source, 0u, destination, 0u, size);
}

void GPUCommandEncoder::copyBufferToBuffer(
    const GPUBuffer& source,
    GPUSize64 sourceOffset,
    GPUBuffer& destination,
    GPUSize64 destinationOffset,
    std::optional<GPUSize64> size)
{
    protect(backing())->copyBufferToBuffer(source.backing(), sourceOffset, destination.backing(), destinationOffset, size.value_or(sourceOffset < source.size() ? source.size() - sourceOffset : 0u));
}

void GPUCommandEncoder::copyBufferToTexture(
    const GPUImageCopyBuffer& source,
    const GPUImageCopyTexture& destination,
    const GPUExtent3D& copySize)
{
    protect(backing())->copyBufferToTexture(source.convertToBacking(), destination.convertToBacking(), convertToBacking(copySize));
}

void GPUCommandEncoder::copyTextureToBuffer(
    const GPUImageCopyTexture& source,
    const GPUImageCopyBuffer& destination,
    const GPUExtent3D& copySize)
{
    protect(backing())->copyTextureToBuffer(source.convertToBacking(), destination.convertToBacking(), convertToBacking(copySize));
}

void GPUCommandEncoder::copyTextureToTexture(
    const GPUImageCopyTexture& source,
    const GPUImageCopyTexture& destination,
    const GPUExtent3D& copySize)
{
    protect(backing())->copyTextureToTexture(source.convertToBacking(), destination.convertToBacking(), convertToBacking(copySize));
}


void GPUCommandEncoder::clearBuffer(
    GPUBuffer& buffer,
    GPUSize64 offset,
    std::optional<GPUSize64> size)
{
    protect(backing())->clearBuffer(buffer.backing(), offset, size);
}

void GPUCommandEncoder::pushDebugGroup(String&& groupLabel)
{
    protect(backing())->pushDebugGroup(groupLabel.releaseImpl());
}

void GPUCommandEncoder::popDebugGroup()
{
    protect(backing())->popDebugGroup();
}

void GPUCommandEncoder::insertDebugMarker(String&& markerLabel)
{
    protect(backing())->insertDebugMarker(markerLabel.releaseImpl());
}

void GPUCommandEncoder::writeTimestamp(GPUQuerySet& querySet, GPUSize32 queryIndex)
{
    protect(backing())->writeTimestamp(querySet.backing(), queryIndex);
}

void GPUCommandEncoder::resolveQuerySet(
    const GPUQuerySet& querySet,
    GPUSize32 firstQuery,
    GPUSize32 queryCount,
    GPUBuffer& destination,
    GPUSize64 destinationOffset)
{
    protect(backing())->resolveQuerySet(querySet.backing(), firstQuery, queryCount, destination.backing(), destinationOffset);
}

NODELETE static WebGPU::CommandBufferDescriptor convertToBacking(const std::optional<GPUCommandBufferDescriptor>& commandBufferDescriptor)
{
    if (!commandBufferDescriptor)
        return { };

    return commandBufferDescriptor->convertToBacking();
}

ExceptionOr<Ref<GPUCommandBuffer>> GPUCommandEncoder::finish(const std::optional<GPUCommandBufferDescriptor>& commandBufferDescriptor)
{
    auto backingDescriptor = convertToBacking(commandBufferDescriptor);
    RefPtr buffer = protect(backing())->finish(backingDescriptor);
    if (!buffer)
        return Exception { ExceptionCode::InvalidStateError, "GPUCommandEncoder.finish: Unable to finish."_s };
    auto result = GPUCommandBuffer::create(buffer.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, *this);
    if (RefPtr device = m_device) {
        m_overrideLabel = label();
        m_backing = device->invalidCommandEncoder();
    }
    m_isFinished = true;
    for (Ref pass : std::exchange(m_endedComputePasses, { }))
        pass->releaseBacking();
    for (Ref pass : std::exchange(m_endedRenderPasses, { }))
        pass->releaseBacking();
    return result;
}

void GPUCommandEncoder::releaseBackingWhenFinished(GPUComputePassEncoder& pass)
{
    if (m_isFinished)
        pass.releaseBacking();
    else
        m_endedComputePasses.add(pass);
}

void GPUCommandEncoder::releaseBackingWhenFinished(GPURenderPassEncoder& pass)
{
    if (m_isFinished)
        pass.releaseBacking();
    else
        m_endedRenderPasses.add(pass);
}

void GPUCommandEncoder::setBacking(WebGPU::CommandEncoder& newBacking)
{
    m_backing = newBacking;
}

}

#endif // ENABLE(WEBGPU)
