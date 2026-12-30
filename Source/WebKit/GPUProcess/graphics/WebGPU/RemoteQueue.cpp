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
#include "RemoteQueue.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "Logging.h"
#include "RemoteBufferProxy.h"
#include "RemoteGPU.h"
#include "RemoteQueueMessages.h"
#include "StreamServerConnection.h"
#include "WebGPUDescriptorDeserializers.h"
#include "WebGPUObjectHeap.h"
#include <WebCore/SharedMemory.h>
#include <WebCore/WebGPUCppAPI.h>
#include <WebCore/WebGPUImageCopyExternalImage.h>
#include <WebCore/WebGPUImageCopyTextureTagged.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(COCOA) && ENABLE(VIDEO)
#include "GPUConnectionToWebProcess.h"
#include "RemoteVideoFrameObjectHeap.h"
#include <WebCore/MediaPlayer.h>
#include <WebCore/VideoFrame.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_streamConnection)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteQueue);

// Transfers of at least WebGPU::largeBufferSize bytes may alias `data`'s mapping; keep it alive until the GPU has consumed the bytes. Smaller transfers are copied, so `data` can be released as soon as we return.
static void keepAliveUntilSubmittedWorkDone(::WebGPU::Queue& backing, RefPtr<WebCore::SharedMemory>&& data)
{
    if (!data || data->size() < ::WebGPU::largeBufferSize)
        return;
    backing.onSubmittedWorkDone([data = WTF::move(data)](bool) mutable {
        data = nullptr;
    });
}

RemoteQueue::RemoteQueue([[maybe_unused]] GPUConnectionToWebProcess& gpuConnectionToWebProcess, ::WebGPU::Queue& queue, WebGPU::ObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, RemoteGPU& gpu, WebGPUQueueIdentifier identifier)
    : m_backing(queue)
    , m_objectHeap(objectHeap)
    , m_streamConnection(WTF::move(streamConnection))
    , m_gpu(gpu)
    , m_identifier(identifier)
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    // A frame shipped across by RemoteQueueProxy is usually a reference into the video frame object
    // heap rather than pixels, because a media player hosted in this process hands the web process a
    // proxy. Reading one needs the heap it names, exactly as RemoteDevice needs it to import an
    // external texture, and the web process' identity attributes any buffer read out of shared memory.
    , m_sharedVideoFrameReader(&gpuConnectionToWebProcess.videoFrameObjectHeap(), gpuConnectionToWebProcess.webProcessIdentity())
#endif
{
    protect(m_streamConnection)->startReceivingMessages(*this, Messages::RemoteQueue::messageReceiverName(), m_identifier.toUInt64());
}

RemoteQueue::~RemoteQueue() = default;

void RemoteQueue::destruct()
{
    protect(m_objectHeap)->removeObject(m_identifier);
}

void RemoteQueue::stopListeningForIPC()
{
    protect(m_streamConnection)->stopReceivingMessages(Messages::RemoteQueue::messageReceiverName(), m_identifier.toUInt64());
}

void RemoteQueue::submit(Vector<WebGPUCommandBufferIdentifier>&& commandBuffersMoveIn)
{
    const auto commandBuffers = WTF::move(commandBuffersMoveIn);
    Vector<Ref<::WebGPU::CommandBuffer>> convertedCommandBuffers(ReserveCapacityTag { }, commandBuffers.size());
    for (WebGPUCommandBufferIdentifier identifier : commandBuffers) {
        auto convertedCommandBuffer = protect(m_objectHeap)->get(identifier);
        ASSERT(convertedCommandBuffer);
        if (!convertedCommandBuffer)
            return;
        convertedCommandBuffers.append(protect(*convertedCommandBuffer));
    }
    protect(m_backing)->submit(WTF::move(convertedCommandBuffers));
}

void RemoteQueue::onSubmittedWorkDone(CompletionHandler<void(bool)>&& callback)
{
    protect(m_backing)->onSubmittedWorkDone(WTF::move(callback));
}

void RemoteQueue::writeBuffer(
    WebGPUBufferIdentifier buffer,
    uint64_t bufferOffset,
    std::optional<WebCore::SharedMemoryHandle>&& dataHandle,
    CompletionHandler<void(bool)>&& completionHandler)
{
    auto data = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    auto convertedBuffer = protect(m_objectHeap)->get(buffer);
    ASSERT(convertedBuffer);
    if (!convertedBuffer || !data || data->size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }

    Ref backing = protect(m_backing);
    backing->writeBuffer(protect(*convertedBuffer), bufferOffset, data->span());
    keepAliveUntilSubmittedWorkDone(backing, WTF::move(data));
    completionHandler(true);
}

void RemoteQueue::writeBufferWithCopy(
    WebGPUBufferIdentifier buffer,
    uint64_t bufferOffset,
    Vector<uint8_t>&& dataMoveIn)
{
    const auto data = WTF::move(dataMoveIn);
    Ref objectHeap = m_objectHeap.get();
    auto convertedBuffer = objectHeap->get(buffer);
    ASSERT(convertedBuffer);
    if (!convertedBuffer)
        return;

    MESSAGE_CHECK(data.size() <= WebGPU::maxCrossProcessResourceCopySize);
    protect(m_backing)->writeBuffer(protect(*convertedBuffer), bufferOffset, data.span());
}

void RemoteQueue::writeTexture(
    const WebGPU::ImageCopyTexture& destination,
    std::optional<WebCore::SharedMemoryHandle>&& dataHandle,
    const WebGPU::ImageDataLayout& dataLayout,
    const WebGPU::Extent3D& size,
    CompletionHandler<void(bool)>&& completionHandler)
{
    auto data = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    Ref objectHeap = m_objectHeap.get();
    auto convertedDestination = deserialize(objectHeap, destination);
    ASSERT(convertedDestination);
    if (!convertedDestination || !data || data->size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }

    Ref backing = protect(m_backing);
    backing->writeTexture(*convertedDestination, data->span(), dataLayout, size);
    keepAliveUntilSubmittedWorkDone(backing, WTF::move(data));
    completionHandler(true);
}

void RemoteQueue::writeTextureWithCopy(
    const WebGPU::ImageCopyTexture& destination,
    Vector<uint8_t>&& dataMoveIn,
    const WebGPU::ImageDataLayout& dataLayout,
    const WebGPU::Extent3D& size)
{
    const auto data = WTF::move(dataMoveIn);
    Ref objectHeap = m_objectHeap.get();
    auto convertedDestination = deserialize(objectHeap, destination);
    ASSERT(convertedDestination);
    if (!convertedDestination)
        return;

    MESSAGE_CHECK(data.size() <= WebGPU::maxCrossProcessResourceCopySize);
    protect(m_backing)->writeTexture(*convertedDestination, data.span(), dataLayout, size);
}

void RemoteQueue::copyExternalImageToTexture(
    const WebGPU::ImageCopyExternalImage& source,
    const WebGPU::ImageCopyTextureTagged& destination,
    const WebGPU::Extent3D& copySize,
    CompletionHandler<void()>&& completionHandler)
{
    // This message is synchronous, so that the source ImageBuffer cannot be released before it is
    // resolved below, and so that drawing recorded against the source after this call cannot be
    // applied before the copy is encoded. Neither is otherwise ordered: the source travels by
    // identifier and lives on the RemoteRenderingBackend's stream, which has no ordering
    // relationship with this one.
    CompletionHandlerCallingScope callCompletionHandler(WTF::move(completionHandler));

    Ref objectHeap = m_objectHeap.get();
    auto convertedSource = deserialize(objectHeap, source);
    ASSERT(convertedSource);
    auto convertedDestination = deserialize(objectHeap, destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    // deserialize() cannot resolve the source, because only RemoteGPU can reach the
    // RemoteRenderingBackend which owns the ImageBuffer.
    if (source.imageBufferIdentifier) {
        RefPtr sourceImageBuffer = protect(m_gpu)->imageBuffer(*source.imageBufferIdentifier);
        if (!sourceImageBuffer)
            return;
        convertedSource->imageBuffer = WTF::move(sourceImageBuffer);
    }

    if (RefPtr gpu = protect(m_gpu)->backing())
        gpu->copyExternalImageToTexture(protect(m_backing), *convertedSource, *convertedDestination, copySize);
}

static std::optional<uint32_t> externalImageDataBytesPerTexel(::WebGPU::TextureFormat format)
{
    switch (format) {
    case ::WebGPU::TextureFormat::Rgba8unorm:
    case ::WebGPU::TextureFormat::Bgra8unorm:
        return 4;
    case ::WebGPU::TextureFormat::Rgba16float:
    case ::WebGPU::TextureFormat::Rgba16unorm:
        return 8;
    default:
        return std::nullopt;
    }
}

void RemoteQueue::copyExternalImageDataToTexture(
    const WebGPU::ImageCopyExternalImageData& source,
    Vector<uint32_t>&& data,
    const WebGPU::ImageCopyTextureTagged& destination,
    const WebGPU::Extent3D& copySize)
{
    Borrow borrowedData = data;
    auto byteSpan = asBytes(borrowedData->span());
    MESSAGE_CHECK(byteSpan.size() <= WebGPU::maxCrossProcessResourceCopySize);
    MESSAGE_CHECK(source.width && source.height && source.width <= WebCore::maxWebGPUExternalImageDataDimension && source.height <= WebCore::maxWebGPUExternalImageDataDimension && source.bytesPerRow);
    auto bytesPerTexel = externalImageDataBytesPerTexel(source.format);
    MESSAGE_CHECK(bytesPerTexel.has_value());
    MESSAGE_CHECK(!(source.bytesPerRow % *bytesPerTexel));
    constexpr uint64_t maxMetalReplaceRegionRowPixels = 32767;
    MESSAGE_CHECK(source.bytesPerRow < maxMetalReplaceRegionRowPixels * *bytesPerTexel);
    CheckedUint64 minimumBytesPerRow = CheckedUint64 { source.width } * *bytesPerTexel;
    MESSAGE_CHECK(!minimumBytesPerRow.hasOverflowed() && source.bytesPerRow >= minimumBytesPerRow.value());
    CheckedUint64 requiredBytes = CheckedUint64 { source.height - 1 } * source.bytesPerRow + minimumBytesPerRow;
    MESSAGE_CHECK(!requiredBytes.hasOverflowed() && byteSpan.size() >= requiredBytes.value());

    Ref objectHeap = m_objectHeap;
    auto convertedDestination = deserialize(objectHeap, destination);
    ASSERT(convertedDestination);
    if (!convertedDestination)
        return;

    WebCore::WebGPUExternalImageSource externalSource;
    externalSource.origin = source.origin;
    externalSource.flipY = source.flipY;
    externalSource.premultipliedAlpha = source.premultipliedAlpha;
    externalSource.pixelData = byteSpan;
    externalSource.pixelDataBytesPerRow = source.bytesPerRow;
    externalSource.pixelDataSize = { source.width, source.height };
    externalSource.pixelDataFormat = source.format;
    externalSource.pixelDataHasAlpha = source.hasAlpha;
    externalSource.pixelDataColorSpace = source.isDisplayP3 ? ::WebGPU::PredefinedColorSpace::DisplayP3 : ::WebGPU::PredefinedColorSpace::SRGB;

    if (RefPtr gpu = protect(m_gpu)->backing())
        gpu->copyExternalImageToTexture(protect(m_backing), externalSource, *convertedDestination, copySize);
}

#if PLATFORM(COCOA) && ENABLE(VIDEO)
void RemoteQueue::setSharedVideoFrameSemaphore(IPC::Semaphore&& semaphore)
{
    m_sharedVideoFrameReader.setSemaphore(WTF::move(semaphore));
}

void RemoteQueue::setSharedVideoFrameMemory(WebCore::SharedMemoryHandle&& handle)
{
    m_sharedVideoFrameReader.setSharedMemory(WTF::move(handle));
}

void RemoteQueue::copyExternalImageFromVideoFrameToTexture(
    WebGPU::ImageCopyExternalImageVideoSource&& source,
    const WebGPU::ImageCopyTextureTagged& destination,
    const WebGPU::Extent3D& copySize)
{
    MESSAGE_CHECK(source.sourceSize.width() >= 0 && source.sourceSize.height() >= 0);

    // Resolved the same way RemoteDevice resolves an external texture's frame: a shared frame is read
    // out of the shared video frame memory, and a media player identifier is asked for the frame it is
    // showing right now.
    RetainPtr<CVPixelBufferRef> pixelBuffer;
    // A frame's pixels are stored as decoded, so the transform that presents them travels separately.
    // A media player has already applied its asset's transform to the buffer it hands over, but a
    // WebCodecs frame carries one of its own.
    auto rotation = WebCore::VideoFrameRotation::None;
    bool isMirrored = false;
    auto takeFrame = [&](WebCore::VideoFrame& videoFrame) {
        pixelBuffer = videoFrame.pixelBuffer();
        rotation = videoFrame.rotation();
        isMirrored = videoFrame.isMirrored();
    };
    if (source.sharedFrame) {
        if (auto videoFrame = m_sharedVideoFrameReader.read(WTF::move(*source.sharedFrame)))
            takeFrame(*videoFrame);
    } else if (source.mediaIdentifier) {
        if (RefPtr connection = protect(m_gpu)->gpuConnectionToWebProcess()) {
            connection->performWithMediaPlayerOnMainThread(*source.mediaIdentifier, [&](auto& player) mutable {
                if (auto videoFrame = player.videoFrameForCurrentTime())
                    takeFrame(*videoFrame);
                auto naturalSize = player.naturalSize();
                source.sourceSize = { clampTo<int>(clampToUnsigned(naturalSize.width())), clampTo<int>(clampToUnsigned(naturalSize.height())) };
            });
        }
    }

    // A frame which could not be resolved leaves the destination texture alone, exactly as a video
    // with nothing decoded yet did on the readback path.
    if (!pixelBuffer)
        return;

    Ref objectHeap = m_objectHeap.get();
    auto convertedSource = deserialize(objectHeap, source, WTF::move(pixelBuffer), rotation, isMirrored);
    ASSERT(convertedSource);
    auto convertedDestination = deserialize(objectHeap, destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    if (RefPtr gpu = protect(m_gpu)->backing())
        gpu->copyExternalImageToTexture(protect(m_backing), *convertedSource, *convertedDestination, copySize);
}
#endif

void RemoteQueue::setLabel(String&& label)
{
    protect(m_backing)->setLabel(label.releaseImpl());
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
