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
#include "RemoteQueueProxy.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "RemoteBufferProxy.h"
#include "RemoteQueueMessages.h"
#include "WebGPUDescriptorSerializers.h"
#include "WebGPUProxyIdentifiers.h"
#include "WebProcess.h"
#include <WebCore/NativeImage.h>
#include <WebCore/WebCodecsVideoFrame.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit::WebGPU {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteQueueProxy);

RemoteQueueProxy::RemoteQueueProxy(RemoteAdapterProxy& parent, WebGPUQueueIdentifier identifier)
    : m_backing(identifier)
    , m_parent(parent)
{
#if ENABLE(VIDEO) && PLATFORM(COCOA) && ENABLE(WEB_CODECS)
    RefPtr<RemoteVideoFrameObjectHeapProxy> videoFrameObjectHeapProxy;
    callOnMainRunLoopAndWait([&videoFrameObjectHeapProxy] {
        videoFrameObjectHeapProxy = protect(WebProcess::singleton().ensureGPUProcessConnection())->videoFrameObjectHeapProxy();
    });

    lazyInitialize(m_videoFrameObjectHeapProxy, videoFrameObjectHeapProxy.releaseNonNull());
#endif
}

RemoteQueueProxy::~RemoteQueueProxy()
{
    auto sendResult = send(Messages::RemoteQueue::Destruct());
    UNUSED_VARIABLE(sendResult);
}

void RemoteQueueProxy::submit(Vector<Ref<::WebGPU::CommandBuffer>>&& commandBuffers)
{
    auto convertedCommandBuffers = WTF::compactMap(commandBuffers, [&](auto& commandBuffer) -> std::optional<WebGPUCommandBufferIdentifier> {
        auto convertedCommandBuffer = identifier(commandBuffer);
        return convertedCommandBuffer;
    });

    auto sendResult = send(Messages::RemoteQueue::Submit(convertedCommandBuffers));
    UNUSED_VARIABLE(sendResult);
}

void RemoteQueueProxy::onSubmittedWorkDone(CompletionHandler<void(bool)>&& callback)
{
    // A reply that does not arrive, because the GPU Process is gone, completes with false.
    auto sendResult = sendWithAsyncReply(Messages::RemoteQueue::OnSubmittedWorkDone(), [callback = WTF::move(callback)](bool success) mutable {
        callback(success);
    });
    UNUSED_PARAM(sendResult);
}

void RemoteQueueProxy::writeBuffer(::WebGPU::Buffer& buffer, uint64_t bufferOffset, std::span<const uint8_t> data)
{
    auto convertedBuffer = identifier(buffer);

    if (data.size() > maxCrossProcessResourceCopySize) {
        auto handle = WebCore::SharedMemoryHandle::createCopy(data, WebCore::SharedMemoryProtection::ReadOnly);
        auto sendResult = sendWithAsyncReply(Messages::RemoteQueue::WriteBuffer(convertedBuffer, bufferOffset, WTF::move(handle)), [](auto) mutable {
        });
        UNUSED_VARIABLE(sendResult);
    } else {
        auto sendResult = send(Messages::RemoteQueue::WriteBufferWithCopy(convertedBuffer, bufferOffset, data));
        UNUSED_VARIABLE(sendResult);
    }
}

void RemoteQueueProxy::writeTexture(const ::WebGPU::TexelCopyTextureInfo& destination, std::span<const uint8_t> data, const ::WebGPU::TexelCopyBufferLayout& dataLayout, const ::WebGPU::Extent3D& writeSize)
{
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedDestination)
        return;

    if (data.size() > maxCrossProcessResourceCopySize) {
        auto handle = WebCore::SharedMemoryHandle::createCopy(data, WebCore::SharedMemoryProtection::ReadOnly);
        auto sendResult = sendWithAsyncReply(Messages::RemoteQueue::WriteTexture(*convertedDestination, WTF::move(handle), dataLayout, writeSize), [](auto) mutable {
        });
        UNUSED_VARIABLE(sendResult);
    } else {
        auto sendResult = send(Messages::RemoteQueue::WriteTextureWithCopy(*convertedDestination, Vector(data), dataLayout, writeSize));
        UNUSED_VARIABLE(sendResult);
    }
}

#if PLATFORM(COCOA)
void RemoteQueueProxy::copyExternalImageToTexture(const ::WebGPU::ImageCopyExternalImage&, const ::WebGPU::ImageCopyTextureTagged&, const ::WebGPU::Extent3D&)
{
    // The Web Process cannot name an IOSurface or a pixel buffer to the GPU process. RemoteGPUProxy
    // sends the WebCore source instead, through the overload that takes it.
    RELEASE_ASSERT_NOT_REACHED();
}
#endif

void RemoteQueueProxy::copyExternalImageToTexture(
    const WebCore::WebGPUExternalImageSource& source,
    const WebCore::WebGPUImageCopyTextureTagged& destination,
    const ::WebGPU::Extent3D& copySize)
{
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    if (source.videoSource) {
        copyExternalImageFromVideoFrameToTexture(source, destination, copySize);
        return;
    }
#endif


    if (!source.pixelData.empty()) {
        // Ship pixel words as Vector<uint32_t> rather than an opaque Vector<uint8_t> IPC parameter;
        // every supported direct pixel format is 4 or 8 bytes per texel.
        ASSERT(!(source.pixelData.size() % sizeof(uint32_t)));
        ASSERT(source.pixelDataFormat);
        ASSERT(source.pixelData.size() <= maxCrossProcessResourceCopySize);
        if ((source.pixelData.size() % sizeof(uint32_t)) || !source.pixelDataFormat || source.pixelData.size() > maxCrossProcessResourceCopySize)
            return;
        auto convertedDestination = serialize(destination);
        ASSERT(convertedDestination);
        if (!convertedDestination)
            return;
        ImageCopyExternalImageData dataSource {
            .origin = source.origin,
            .flipY = source.flipY,
            .premultipliedAlpha = source.premultipliedAlpha,
            .hasAlpha = source.pixelDataHasAlpha,
            .isDisplayP3 = source.pixelDataColorSpace == ::WebGPU::PredefinedColorSpace::DisplayP3,
            .format = *source.pixelDataFormat,
            .width = source.pixelDataSize.width,
            .height = source.pixelDataSize.height,
            .bytesPerRow = source.pixelDataBytesPerRow,
        };
        Vector<uint32_t> wordData(source.pixelData.size() / sizeof(uint32_t));
        memcpySpan(asMutableByteSpan(wordData.mutableSpan()), source.pixelData);
        auto sendResult = send(Messages::RemoteQueue::CopyExternalImageDataToTexture(dataSource, WTF::move(wordData), *convertedDestination, copySize));
        UNUSED_VARIABLE(sendResult);
        return;
    }

    // The GPU process resolves the source by identifier through its RemoteRenderingBackend, so make
    // sure every drawing command recorded against the source buffer has been submitted first.
    RefPtr sourceImageBuffer = source.imageBuffer;
    if (sourceImageBuffer)
        sourceImageBuffer->flushDrawingContext();

    auto convertedSource = serialize(source);
    ASSERT(convertedSource);
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    // Sent synchronously, because the source is identified rather than referenced: releasing it, or
    // drawing into it again, travels on the RemoteRenderingBackend's stream, which is not ordered
    // against this one. Blocking until the GPU process has resolved the identifier and encoded the
    // copy is what keeps `sourceImageBuffer` from being released, or overwritten, too early.
    auto sendResult = sendSync(Messages::RemoteQueue::CopyExternalImageToTexture(*convertedSource, *convertedDestination, copySize));
    UNUSED_VARIABLE(sendResult);
}

#if PLATFORM(COCOA) && ENABLE(VIDEO)
void RemoteQueueProxy::copyExternalImageFromVideoFrameToTexture(
    const WebCore::WebGPUExternalImageSource& source,
    const WebCore::WebGPUImageCopyTextureTagged& destination,
    const ::WebGPU::Extent3D& copySize)
{

    auto convertedSource = serializeVideoSource(source);
    ASSERT(convertedSource);
    auto convertedDestination = serialize(destination);
    ASSERT(convertedDestination);
    if (!convertedSource || !convertedDestination)
        return;

    // A frame with no media player behind it - every WebCodecs frame, and a media element whose
    // player has not been given an identifier - has to be shipped across itself, the same way
    // RemoteDeviceProxy ships one for an external texture.
    if (!convertedSource->mediaIdentifier) {
        auto* videoFrame = std::get_if<RefPtr<WebCore::VideoFrame>>(&*source.videoSource);
        if (!videoFrame || !videoFrame->get())
            return;

        convertedSource->sharedFrame = m_sharedVideoFrameWriter.write(*videoFrame->get(), protect(root().gpuProcessIPCConnection()), [this, protectedThis = protect(*this)](auto& semaphore) {
            auto sendResult = send(Messages::RemoteQueue::SetSharedVideoFrameSemaphore { semaphore });
            UNUSED_VARIABLE(sendResult);
        }, [this, protectedThis = protect(*this)](WebCore::SharedMemory::Handle&& handle) {
            auto sendResult = send(Messages::RemoteQueue::SetSharedVideoFrameMemory { WTF::move(handle) });
            UNUSED_VARIABLE(sendResult);
        });
        if (!convertedSource->sharedFrame)
            return;
    }

    // Sent asynchronously, unlike the ImageBuffer copy above: the frame either travels with the
    // message or is named by a media player the GPU process resolves for itself, so there is no
    // identifier on another stream whose lifetime this call has to hold open.
    auto sendResult = send(Messages::RemoteQueue::CopyExternalImageFromVideoFrameToTexture(WTF::move(*convertedSource), *convertedDestination, copySize));
    UNUSED_VARIABLE(sendResult);
}
#endif

void RemoteQueueProxy::setLabel(RefPtr<StringImpl>&& label)
{
    auto sendResult = send(Messages::RemoteQueue::SetLabel(String { WTF::move(label) }));
    UNUSED_VARIABLE(sendResult);
}

bool RemoteQueueProxy::isValid() const
{
    // The Web Process cannot know. RemoteGPU::isValid() answers it for tests.
    RELEASE_ASSERT_NOT_REACHED();
}

RefPtr<WebCore::NativeImage> RemoteQueueProxy::getNativeImage(WebCore::VideoFrame& videoFrame)
{
    RefPtr<WebCore::NativeImage> nativeImage;
#if ENABLE(VIDEO) && PLATFORM(COCOA) && ENABLE(WEB_CODECS)
    callOnMainRunLoopAndWait([&nativeImage, videoFrame = protect(videoFrame), videoFrameHeap = protect(m_videoFrameObjectHeapProxy)] {
        // FIXME: WebGPU uploads the native image as is, so the rotation has to be applied in GPU process. Apply the rotation when drawing instead.
        nativeImage = videoFrameHeap->getNativeImage(videoFrame, ShouldApplyRotation::Yes);
    });
#endif
    return nativeImage;
}


} // namespace WebKit::WebGPU

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
