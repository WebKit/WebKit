/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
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
#include "RemoteCommandEncoderProxy.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "RemoteCommandBufferProxy.h"
#include "RemoteCommandEncoderMessages.h"
#include "RemoteComputePassEncoderProxy.h"
#include "RemoteRenderPassEncoderProxy.h"
#include "WebGPUDescriptorSerializers.h"
#include "WebGPUProxyIdentifiers.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebKit::WebGPU {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteCommandEncoderProxy);

RemoteCommandEncoderProxy::RemoteCommandEncoderProxy(RemoteGPUProxy& root, WebGPUCommandEncoderIdentifier identifier)
    : m_backing(identifier)
    , m_root(root)
{
}

RemoteCommandEncoderProxy::~RemoteCommandEncoderProxy()
{
    auto sendResult = send(Messages::RemoteCommandEncoder::Destruct());
    UNUSED_VARIABLE(sendResult);
}

RefPtr<::WebGPU::RenderPassEncoder> RemoteCommandEncoderProxy::beginRenderPass(const ::WebGPU::RenderPassDescriptor& descriptor)
{
    auto convertedDescriptor = serialize(descriptor);

    if (!convertedDescriptor)
        return nullptr;

    auto identifier = WebGPURenderPassEncoderIdentifier::generate();
    auto sendResult = send(Messages::RemoteCommandEncoder::BeginRenderPass(*convertedDescriptor, identifier));
    if (sendResult != IPC::Error::NoError)
        return nullptr;

    auto result = RemoteRenderPassEncoderProxy::create(*this, identifier);
    if (convertedDescriptor && !convertedDescriptor->label.isEmpty())
        result->setLabel(convertedDescriptor->label.releaseImpl());
    return result;
}

RefPtr<::WebGPU::ComputePassEncoder> RemoteCommandEncoderProxy::beginComputePass(const std::optional<::WebGPU::ComputePassDescriptor>& descriptor)
{
    std::optional<WebKit::WebGPU::ComputePassDescriptor> convertedDescriptor;

    if (descriptor) {
        convertedDescriptor = serialize(*descriptor);
        if (!convertedDescriptor)
            return nullptr;
    }

    auto identifier = WebGPUComputePassEncoderIdentifier::generate();
    auto sendResult = send(Messages::RemoteCommandEncoder::BeginComputePass(convertedDescriptor, identifier));
    if (sendResult != IPC::Error::NoError)
        return nullptr;

    auto result = RemoteComputePassEncoderProxy::create(*this, identifier);
    if (convertedDescriptor && !convertedDescriptor->label.isEmpty())
        result->setLabel(convertedDescriptor->label.releaseImpl());
    return result;
}

RefPtr<::WebGPU::RenderPassEncoder> RemoteCommandEncoderProxy::beginInvalidRenderPass(RefPtr<StringImpl>&& error)
{
    auto identifier = WebGPURenderPassEncoderIdentifier::generate();
    auto sendResult = send(Messages::RemoteCommandEncoder::BeginInvalidRenderPass(String { WTF::move(error) }, identifier));
    if (sendResult != IPC::Error::NoError)
        return nullptr;

    return RemoteRenderPassEncoderProxy::create(*this, identifier);
}

RefPtr<::WebGPU::ComputePassEncoder> RemoteCommandEncoderProxy::beginInvalidComputePass(RefPtr<StringImpl>&& error)
{
    auto identifier = WebGPUComputePassEncoderIdentifier::generate();
    auto sendResult = send(Messages::RemoteCommandEncoder::BeginInvalidComputePass(String { WTF::move(error) }, identifier));
    if (sendResult != IPC::Error::NoError)
        return nullptr;

    return RemoteComputePassEncoderProxy::create(*this, identifier);
}

void RemoteCommandEncoderProxy::copyBufferToBuffer(
    const ::WebGPU::Buffer& source,
    uint64_t sourceOffset,
    ::WebGPU::Buffer& destination,
    uint64_t destinationOffset,
    uint64_t size)
{
    auto convertedSource = identifier(source);
    auto convertedDestination = identifier(destination);

    auto sendResult = send(Messages::RemoteCommandEncoder::CopyBufferToBuffer(convertedSource, sourceOffset, convertedDestination, destinationOffset, size));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::copyBufferToTexture(
    const ::WebGPU::TexelCopyBufferInfo& source,
    const ::WebGPU::TexelCopyTextureInfo& destination,
    const ::WebGPU::Extent3D& copySize)
{
    auto convertedSource = serialize(source);
    ASSERT(convertedSource);
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    auto sendResult = send(Messages::RemoteCommandEncoder::CopyBufferToTexture(*convertedSource, *convertedDestination, copySize));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::copyTextureToBuffer(
    const ::WebGPU::TexelCopyTextureInfo& source,
    const ::WebGPU::TexelCopyBufferInfo& destination,
    const ::WebGPU::Extent3D& copySize)
{
    auto convertedSource = serialize(source);
    ASSERT(convertedSource);
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    auto sendResult = send(Messages::RemoteCommandEncoder::CopyTextureToBuffer(*convertedSource, *convertedDestination, copySize));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::copyTextureToTexture(
    const ::WebGPU::TexelCopyTextureInfo& source,
    const ::WebGPU::TexelCopyTextureInfo& destination,
    const ::WebGPU::Extent3D& copySize)
{
    auto convertedSource = serialize(source);
    ASSERT(convertedSource);
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    auto sendResult = send(Messages::RemoteCommandEncoder::CopyTextureToTexture(*convertedSource, *convertedDestination, copySize));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::clearBuffer(
    ::WebGPU::Buffer& buffer,
    uint64_t offset,
    std::optional<uint64_t> size)
{
    auto convertedBuffer = identifier(buffer);

    auto sendResult = send(Messages::RemoteCommandEncoder::ClearBuffer(convertedBuffer, offset, size));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::pushDebugGroup(RefPtr<StringImpl>&& groupLabel)
{
    auto sendResult = send(Messages::RemoteCommandEncoder::PushDebugGroup(String { WTF::move(groupLabel) }));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::popDebugGroup()
{
    auto sendResult = send(Messages::RemoteCommandEncoder::PopDebugGroup());
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::insertDebugMarker(RefPtr<StringImpl>&& markerLabel)
{
    auto sendResult = send(Messages::RemoteCommandEncoder::InsertDebugMarker(String { WTF::move(markerLabel) }));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::writeTimestamp(::WebGPU::QuerySet& querySet, uint32_t queryIndex)
{
    auto convertedQuerySet = identifier(querySet);

    auto sendResult = send(Messages::RemoteCommandEncoder::WriteTimestamp(convertedQuerySet, queryIndex));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::resolveQuerySet(
    const ::WebGPU::QuerySet& querySet,
    uint32_t firstQuery,
    uint32_t queryCount,
    ::WebGPU::Buffer& destination,
    uint64_t destinationOffset)
{
    auto convertedQuerySet = identifier(querySet);
    auto convertedDestination = identifier(destination);

    auto sendResult = send(Messages::RemoteCommandEncoder::ResolveQuerySet(convertedQuerySet, firstQuery, queryCount, convertedDestination, destinationOffset));
    UNUSED_VARIABLE(sendResult);
}

RefPtr<::WebGPU::CommandBuffer> RemoteCommandEncoderProxy::finish(const ::WebGPU::CommandBufferDescriptor& descriptor)
{
    auto identifier = WebGPUCommandBufferIdentifier::generate();
    auto sendResult = send(Messages::RemoteCommandEncoder::Finish(descriptor, identifier));
    if (sendResult != IPC::Error::NoError)
        return nullptr;

    auto result = RemoteCommandBufferProxy::create(m_root, identifier);
    if (!isEmpty(descriptor.label))
        result->setLabel(RefPtr { descriptor.label });
    return result;
}

void RemoteCommandEncoderProxy::makeInvalid(RefPtr<StringImpl>&& error)
{
    auto sendResult = send(Messages::RemoteCommandEncoder::MakeInvalid(String { WTF::move(error) }));
    UNUSED_VARIABLE(sendResult);
}

void RemoteCommandEncoderProxy::setLabel(RefPtr<StringImpl>&& label)
{
    auto sendResult = send(Messages::RemoteCommandEncoder::SetLabel(String { WTF::move(label) }));
    UNUSED_VARIABLE(sendResult);
}

bool RemoteCommandEncoderProxy::isValid() const
{
    // The Web Process cannot know. RemoteGPU::isValid() answers it for tests.
    RELEASE_ASSERT_NOT_REACHED();
}

} // namespace WebKit::WebGPU

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
