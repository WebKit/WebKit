/*
 * Copyright (C) 2020-2023 Apple Inc. All rights reserved.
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
#include "RemoteGraphicsContextGLProxy.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGL)

#include "GPUConnectionToWebProcess.h"
#include "GPUProcessConnection.h"
#include "RemoteGraphicsContextGLInitializationState.h"
#include "RemoteGraphicsContextGLMessages.h"
#include "RemoteGraphicsContextGLProxyMessages.h"
#include "RemoteNativeImageProxy.h"
#include "RemoteRenderingBackendProxy.h"
#include "RemoteSharedResourceCacheProxy.h"
#include "RemoteVideoFrameObjectHeapProxy.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <WebCore/BitmapImage.h>
#include <WebCore/GCGLSpan.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/PixelBufferConversion.h>
#include <limits>
#include <wtf/StdLibExtras.h>
#include <wtf/text/ParsingUtilities.h>

#if ENABLE(VIDEO)
#include "RemoteVideoFrameObjectHeapProxy.h"
#include "RemoteVideoFrameProxy.h"
#include <WebCore/MediaPlayer.h>
#endif

namespace WebKit {

using namespace WebCore;

namespace {

template<typename... Types, typename... SpanTupleTypes, size_t... Indices>
IPC::ArrayReferenceTuple<Types...> toArrayReferenceTuple(const GCGLSpanTuple<SpanTupleTypes...>& spanTuple, std::index_sequence<Indices...>)
{
    return IPC::ArrayReferenceTuple<Types...> {
        reinterpret_cast<const std::tuple_element_t<Indices, std::tuple<Types...>>*>(spanTuple.template data<Indices>())...,
        spanTuple.bufSize };
}

template<typename... Types, typename... SpanTupleTypes>
IPC::ArrayReferenceTuple<Types...> toArrayReferenceTuple(const GCGLSpanTuple<SpanTupleTypes...>& spanTuple)
{
    static_assert(sizeof...(Types) == sizeof...(SpanTupleTypes));
    return toArrayReferenceTuple<Types...>(spanTuple, std::index_sequence_for<Types...> { });
}

std::optional<size_t> estimatedMemoryCostFromIPC(std::optional<uint64_t> memoryCost)
{
    if (!memoryCost || *memoryCost > std::numeric_limits<size_t>::max())
        return std::nullopt;
    return static_cast<size_t>(*memoryCost);
}

}

RefPtr<RemoteGraphicsContextGLProxy> RemoteGraphicsContextGLProxy::create(const WebCore::GraphicsContextGLAttributes& attributes, WebPage& page)
{
    return RemoteGraphicsContextGLProxy::create(attributes, protect(page.ensureRemoteRenderingBackendProxy()), RunLoop::mainSingleton());
}

RefPtr<RemoteGraphicsContextGLProxy> RemoteGraphicsContextGLProxy::create(const WebCore::GraphicsContextGLAttributes& attributes, RemoteRenderingBackendProxy& renderingBackend, SerialFunctionDispatcher& dispatcher)
{
    constexpr unsigned defaultConnectionBufferSizeLog2 = 21;
    unsigned connectionBufferSizeLog2 = defaultConnectionBufferSizeLog2;
    if (attributes.failContextCreationForTesting == WebCore::GraphicsContextGLAttributes::SimulatedCreationFailure::IPCBufferOOM)
        connectionBufferSizeLog2 = 50; // Expect this to fail.
    auto connectionPair = IPC::StreamClientConnection::create(connectionBufferSizeLog2, WebProcess::singleton().gpuProcessTimeoutDuration());
    if (!connectionPair)
        return nullptr;
    auto [clientConnection, serverConnectionHandle] = WTF::move(*connectionPair);
    Ref instance = platformCreate(attributes, renderingBackend);
    instance->initializeIPC(WTF::move(clientConnection), renderingBackend.ensureBackendCreated(), WTF::move(serverConnectionHandle), dispatcher);
    if (attributes.failContextCreationForTesting == WebCore::GraphicsContextGLAttributes::SimulatedCreationFailure::CreationTimeout)
        instance->markContextLost();
    // TODO: We must wait until initialized, because at the moment we cannot receive IPC messages
    // during wait while in synchronous stream send. Should be fixed as part of https://bugs.webkit.org/show_bug.cgi?id=217211.
    instance->waitUntilInitialized();
    return instance;
}

RemoteGraphicsContextGLProxy::RemoteGraphicsContextGLProxy(const GraphicsContextGLAttributes& attributes, RemoteRenderingBackendProxy& renderingBackend)
    : GraphicsContextGL(attributes)
    , m_renderingBackend(renderingBackend)
{
}

RemoteGraphicsContextGLProxy::~RemoteGraphicsContextGLProxy()
{
    waitUntilCopyNativeImageHandled();
    disconnectGpuProcessIfNeeded();
}

void RemoteGraphicsContextGLProxy::initializeIPC(Ref<IPC::StreamClientConnection>&& streamConnectionMoveIn, RemoteRenderingBackendIdentifier renderingBackend, IPC::StreamServerConnection::Handle&& serverHandle, SerialFunctionDispatcher& dispatcher)
{
    const Ref streamConnection = WTF::move(streamConnectionMoveIn);
    m_streamConnection = streamConnection.ptr();
    streamConnection->open(*this, dispatcher);
    callOnMainRunLoopAndWait([&]() {
        Ref gpuProcessConnection = WebProcess::singleton().ensureGPUProcessConnection();
        gpuProcessConnection->createGraphicsContextGL(m_identifier, contextAttributes(), renderingBackend, WTF::move(serverHandle));
        m_gpuProcessConnection = gpuProcessConnection.get();
        lazyInitialize(m_sharedResourceCache, gpuProcessConnection->sharedResourceCache());
#if ENABLE(VIDEO)
        lazyInitialize(m_videoFrameObjectHeapProxy, Ref { gpuProcessConnection->videoFrameObjectHeapProxy() });
        lazyInitialize(m_gpuProcessIPCConnection, Ref { gpuProcessConnection->connection() });
#endif
    });

}

bool RemoteGraphicsContextGLProxy::supportsExtension(GCGLExtension extension)
{
    waitUntilInitialized();
    return GraphicsContextGL::supportsExtension(extension);
}

bool RemoteGraphicsContextGLProxy::enableExtension(GCGLExtension extension)
{
    if (m_knownActiveExtensions.contains(extension))
        return true;
    waitUntilInitialized();
    if (!m_requestableExtensions.contains(extension))
        return false;
    m_knownActiveExtensions.add(extension);
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::EnsureExtensionEnabled(extension));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
    return true;
}

void RemoteGraphicsContextGLProxy::initialize(const RemoteGraphicsContextGLInitializationState& initializationState)
{
    setContextAttributes(initializationState.attributes);
    m_knownActiveExtensions = EnumSet<GCGLExtension>::fromRaw(initializationState.knownActiveExtensions);
    m_requestableExtensions = EnumSet<GCGLExtension>::fromRaw(initializationState.requestableExtensions);
    m_maxCombinedTextureImageUnits = initializationState.maxCombinedTextureImageUnits;
    m_maxVertexAttribs = initializationState.maxVertexAttribs;
    m_maxTextureSize = initializationState.maxTextureSize;
    m_maxCubeMapTextureSize = initializationState.maxCubeMapTextureSize;
    m_maxRenderbufferSize = initializationState.maxRenderbufferSize;
    m_maxViewportDims = initializationState.maxViewportDims;
    m_maxDrawingBufferSize = initializationState.maxDrawingBufferSize;
    m_maxSamples = initializationState.maxSamples;
    m_maxTransformFeedbackSeparateAttribs = initializationState.maxTransformFeedbackSeparateAttribs;
    m_maxUniformBufferBindings = initializationState.maxUniformBufferBindings;
    m_uniformBufferOffsetAlignment = initializationState.uniformBufferOffsetAlignment;
    m_max3DTextureSize = initializationState.max3DTextureSize;
    m_maxArrayTextureLayers = initializationState.maxArrayTextureLayers;
    m_estimatedMemoryCost = estimatedMemoryCostFromIPC(initializationState.estimatedMemoryCost);
}

void RemoteGraphicsContextGLProxy::reshape(int width, int height)
{
    if (isContextLost())
        return;
    if (m_currentWidth == width && m_currentHeight == height)
        return;
    m_hasPreparedForDisplay = false;
    m_currentWidth = width;
    m_currentHeight = height;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::Reshape(width, height));
    if (sendResult != IPC::Error::NoError)
        markContextLost();
}

RefPtr<NativeImage> RemoteGraphicsContextGLProxy::copyNativeImage(SurfaceBuffer buffer)
{
    if (isContextLost()) [[unlikely]]
        return nullptr;
    RefPtr renderingBackend = m_renderingBackend.get();
    if (!renderingBackend) [[unlikely]]
        return nullptr;
    RefPtr sharedResourceCache = m_sharedResourceCache;
    if (!sharedResourceCache) [[unlikely]]
        return nullptr;
    auto size = getInternalFramebufferSize();
    if (size.isEmpty()) [[unlikely]]
        return nullptr;
    if (buffer == SurfaceBuffer::DisplayBuffer && !m_hasPreparedForDisplay) [[unlikely]]
        return nullptr;
    auto attributes = contextAttributes();
    // The image contents will be published in the shared resource cache by the GPU process. Adopt it
    // into this backend's cache right away, so that drawing it needs no further set up.
    Ref nativeImage = RemoteNativeImageProxy::create(size, m_drawingBufferColorSpace.platformColorSpace(), attributes.alpha, sharedResourceCache.releaseNonNull());
    renderingBackend->cacheNativeImageFromSharedNativeImage(nativeImage);
    auto sendResult = send(Messages::RemoteGraphicsContextGL::CopyNativeImage(buffer, nativeImage->reference()));
    if (sendResult != IPC::Error::NoError) [[unlikely]] {
        markContextLost();
        return nullptr;
    }
    m_hasUnhandledCopyNativeImage = true;
    return RefPtr<NativeImage> { WTF::move(nativeImage) };
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
RefPtr<WebCore::VideoFrame> RemoteGraphicsContextGLProxy::surfaceBufferToVideoFrame(SurfaceBuffer buffer)
{
    ASSERT(isMainRunLoop());
    if (isContextLost())
        return nullptr;
#if USE(GSTREAMER)
    // FIXME: Create the video frame in the GPU process when GStreamer ports run media there.
    RefPtr nativeImage = copyNativeImage(buffer);
    if (!nativeImage)
        return nullptr;
    auto size = nativeImage->size();
    RefPtr imageBuffer = ImageBuffer::create(size, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, ColorSpace::SRGB(), ImageBufferFormat { PixelFormat::BGRA8 });
    if (!imageBuffer)
        return nullptr;
    imageBuffer->context().drawNativeImage(*nativeImage, FloatRect { { }, size }, { CompositeOperator::Copy });
    RefPtr pixelBuffer = imageBuffer->getPixelBuffer({ AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, ColorSpace::SRGB() }, { { }, size });
    if (!pixelBuffer)
        return nullptr;
    return VideoFrame::createFromPixelBuffer(pixelBuffer.releaseNonNull(), { });
#else
    auto reference = RemoteVideoFrameReference::generateForAdd();
    auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::SurfaceBufferToVideoFrame(buffer, reference));
    if (!sendResult.succeeded()) {
        markContextLost();
        return nullptr;
    }
    auto [result] = sendResult.takeReply();
    if (!result)
        return nullptr;
    return RemoteVideoFrameProxy::create(*m_gpuProcessIPCConnection, *m_videoFrameObjectHeapProxy, reference, WTF::move(*result));
#endif
}
#endif

#if ENABLE(VIDEO)
bool RemoteGraphicsContextGLProxy::copyTextureFromVideoFrame(WebCore::VideoFrame& videoFrame, PlatformGLObject texture, GCGLenum target, GCGLint level, GCGLenum internalFormat, GCGLenum type, bool unpackFlipY, bool unpackPremultiplyAlpha)
{
#if PLATFORM(COCOA)
    recordVideoUploadForTesting(VideoUploadOutcome::NotTransferable, videoFrame.pixelFormat());
    m_lastVideoUploadWasSentForTesting = false;
    if (isContextLost()) {
        m_lastVideoUploadForTesting.outcome = VideoUploadOutcome::ContextLost;
        return false;
    }

    auto sharedVideoFrame = m_sharedVideoFrameWriter.write(videoFrame, *m_gpuProcessIPCConnection, [this, protectedThis = protect(*this)](auto& semaphore) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::SetSharedVideoFrameSemaphore { semaphore });
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }, [this, protectedThis = protect(*this)](SharedMemory::Handle&& handle) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::SetSharedVideoFrameMemory { WTF::move(handle) });
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    });
    if (!sharedVideoFrame || isContextLost()) {
        if (isContextLost())
            m_lastVideoUploadForTesting.outcome = VideoUploadOutcome::ContextLost;
        return false;
    }

    m_lastVideoUploadWasSentForTesting = true;
    ++m_videoUploadsSentForTesting;
    auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::CopyTextureFromVideoFrame(WTF::move(*sharedVideoFrame), texture, target, level, internalFormat, type, unpackFlipY, unpackPremultiplyAlpha));
    if (!sendResult.succeeded()) {
        markContextLost();
        return false;
    }

    auto [result] = sendResult.takeReply();
    return result;
#else
    recordVideoUploadForTesting(VideoUploadOutcome::Unsupported, 0);
    return false;
#endif
}

std::optional<GraphicsContextGL::VideoUploadRecord> RemoteGraphicsContextGLProxy::lastVideoUploadForTesting()
{
#if PLATFORM(COCOA)
    if (!m_lastVideoUploadWasSentForTesting)
        return m_lastVideoUploadForTesting;
    // The GPU process rejects the test-only messages, and the sender with them, unless AllowTestOnlyIPC is set.
    if (isContextLost() || !WebProcess::singleton().sharedPreferencesForWebProcessValue().allowTestOnlyIPC)
        return std::nullopt;
    auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::GetLastVideoUploadForTesting());
    if (!sendResult.succeeded()) {
        markContextLost();
        return std::nullopt;
    }
    auto [record] = sendResult.takeReply();
    // The stream is ordered, so the GPU process has handled every call sent so far.
    if (record.sequence != m_videoUploadsSentForTesting)
        return std::nullopt;
    record.sequence = m_lastVideoUploadForTesting.sequence;
    return record;
#else
    return GraphicsContextGL::lastVideoUploadForTesting();
#endif
}

RefPtr<NativeImage> RemoteGraphicsContextGLProxy::videoFrameToNativeImage(WebCore::VideoFrame& frame)
{
    if (isContextLost())
        return { };

#if PLATFORM(COCOA)
    RefPtr<NativeImage> nativeImage;
    callOnMainRunLoopAndWait([&] {
        // FIXME: WebGL uploads the native image as is, so the rotation has to be applied in GPU process. Apply the rotation when drawing instead.
        nativeImage = m_videoFrameObjectHeapProxy->getNativeImage(frame, ShouldApplyRotation::Yes);
    });
    return nativeImage;
#else
    return GraphicsContextGL::videoFrameToNativeImage(frame);
#endif
}
#endif

GCGLErrorCodeSet RemoteGraphicsContextGLProxy::getErrors()
{
    if (!isContextLost()) {
        auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::GetErrors());
        if (!sendResult.succeeded())
            markContextLost();
        auto [returnValue] = sendResult.takeReplyOr(GCGLErrorCodeSet { });
        return returnValue;
    }
    return { };
}

std::optional<size_t> RemoteGraphicsContextGLProxy::estimatedMemoryCost()
{
    if (isContextLost())
        return std::nullopt;
    return m_estimatedMemoryCost;
}

void RemoteGraphicsContextGLProxy::simulateEventForTesting(SimulatedEventForTesting event)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::SimulateEventForTesting(event));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::getBufferSubData(GCGLenum target, GCGLintptr offset, std::span<uint8_t> data)
{
    if (isContextLost())
        return;

    if (data.empty())
        return;

    static constexpr size_t getBufferSubDataInlineSizeLimit = 64 * KB; // NOTE: when changing, change the value in RemoteGraphicsContextGL too.
    static constexpr size_t getBufferSubDataSharedMemorySizeLimit = 100 * MB;

    if (data.size() > getBufferSubDataInlineSizeLimit) {
        RefPtr<SharedMemory> replyBuffer = SharedMemory::allocate(std::min(data.size(), getBufferSubDataSharedMemorySizeLimit));
        if (!replyBuffer)
            goto inlineCase;
        while (!data.empty()) {
            auto handle = replyBuffer->createHandle(SharedMemory::Protection::ReadWrite);
            if (!handle)
                goto inlineCase;
            auto transferSize = std::min(data.size(), getBufferSubDataSharedMemorySizeLimit);
            auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::GetBufferSubDataSharedMemory(target, offset, transferSize, WTF::move(*handle)));
            if (!sendResult.succeeded()) {
                markContextLost();
                return;
            }
            auto [valid] = sendResult.takeReply();
            if (!valid)
                return;
            std::ranges::copy(replyBuffer->span().subspan(0, transferSize), data.begin());
            skip(data, transferSize);
            offset += transferSize;
        }
        return;
    }
inlineCase:
    while (data.size()) {
        auto transferSize = std::min(data.size(), getBufferSubDataInlineSizeLimit);
        auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::GetBufferSubDataInline(target, offset, transferSize));
        if (!sendResult.succeeded()) {
            markContextLost();
            return;
        }
        auto [inlineBuffer] = sendResult.takeReply();
        if (inlineBuffer.empty())
            return;
        RELEASE_ASSERT(transferSize == inlineBuffer.size());
        std::ranges::copy(inlineBuffer, data.begin());
        skip(data, transferSize);
        offset += transferSize;
    }
}

void RemoteGraphicsContextGLProxy::readPixels(IntRect rect, GCGLenum format, GCGLenum type, std::span<uint8_t> dataStore, GCGLint alignment, GCGLint rowLength, GCGLboolean packReverseRowOrder)
{
    if (isContextLost())
        return;
    // The structure of `dataStore` is defined by rect, format, type, alignment, rowLength.
    // We know that `rect.position() < { 0, 0 }` is out of bounds, and thus should not be touched.
    // ANGLE will return which of the pixels > 0 are out of bounds, and thus should not be touched.
    // Alignment, rowLength - width should not be touched.
    // Each `dataStore` row is [oob1*][image][oob2*][remaining rowLength*][alignment*] == dataStoreRowBytes.
    // GPUP reply row is [image][oob2*].
    // The calculations here are all non-overflowing, as the caller has validated that.

    unsigned bytesPerGroup = computeBytesPerGroup(format, type);
    unsigned dataStoreWidth = rowLength > 0 ? rowLength : rect.width();
    unsigned dataStoreRowBytes = roundUpToMultipleOf(alignment, dataStoreWidth * bytesPerGroup);

    IntSize bottomLeftOutOfBounds;
    if (rect.x() < 0) {
        bottomLeftOutOfBounds.setWidth(-rect.x());
        rect.shiftXEdgeTo(0);
    }
    if (rect.y() < 0) {
        bottomLeftOutOfBounds.setHeight(-rect.y());
        rect.shiftYEdgeTo(0);
    }

    unsigned replyRowBytes = rect.width() * bytesPerGroup;
    unsigned replyImageBytes = rect.height() * replyRowBytes;

    if (!rect.isEmpty() && !bottomLeftOutOfBounds.isZero()) {
        // Will not overflow, because rect.size() * { dataStoreRowBytes, bytesPerGroup } is validated and it will fit to the uint32_t.
        // bottomLeftOutOfBounds must be smaller than rect.size() in case adjusted rect is non-empty.
        unsigned skipRowBytes = bottomLeftOutOfBounds.width() * bytesPerGroup;
        skip(dataStore, dataStoreRowBytes * bottomLeftOutOfBounds.height() + skipRowBytes);
    }

    static constexpr size_t readPixelsInlineSizeLimit = 64 * KB; // NOTE: when changing, change the value in RemoteGraphicsContextGL too.

    auto copyToData = [&](std::span<const uint8_t> replyData, IntSize readArea) {
        if (readArea.isEmpty())
            return;
        unsigned copyRowBytes = readArea.width() * bytesPerGroup;
        copyRows(replyRowBytes, replyData, dataStoreRowBytes, dataStore, readArea.height(), copyRowBytes);
    };

    if (replyImageBytes > readPixelsInlineSizeLimit) {
        RefPtr<SharedMemory> replyBuffer = SharedMemory::allocate(replyImageBytes);
        if (!replyBuffer)
            goto inlineCase;
        auto handle = replyBuffer->createHandle(SharedMemory::Protection::ReadWrite);
        if (!handle)
            goto inlineCase;
        auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::ReadPixelsSharedMemory(rect, format, type, packReverseRowOrder, WTF::move(*handle)));
        if (!sendResult.succeeded()) {
            markContextLost();
            return;
        }
        auto [readArea] = sendResult.takeReply();
        if (!readArea)
            return;
        copyToData(replyBuffer->span(), *readArea);
        return;
    }
inlineCase:
    auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::ReadPixelsInline(rect, format, type, packReverseRowOrder));
    if (!sendResult.succeeded()) {
        markContextLost();
        return;
    }
    auto [readArea, inlineReply] = sendResult.takeReply();
    if (!readArea)
        return;
    copyToData(inlineReply, *readArea);
}

void RemoteGraphicsContextGLProxy::multiDrawArraysANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLint, const GCGLsizei> firstsAndCounts)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawArraysANGLE(mode, toArrayReferenceTuple<int32_t, int32_t>(firstsAndCounts)));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::multiDrawArraysInstancedANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLint, const GCGLsizei, const GCGLsizei> firstsCountsAndInstanceCounts)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawArraysInstancedANGLE(mode, toArrayReferenceTuple<int32_t, int32_t, int32_t>(firstsCountsAndInstanceCounts)));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::multiDrawElementsANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLsizei, const GCGLsizei> countsAndOffsets, GCGLenum type)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawElementsANGLE(mode, toArrayReferenceTuple<int32_t, int32_t>(countsAndOffsets), type));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::multiDrawElementsInstancedANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLsizei, const GCGLsizei, const GCGLsizei> countsOffsetsAndInstanceCounts, GCGLenum type)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawElementsInstancedANGLE(mode, toArrayReferenceTuple<int32_t, int32_t, int32_t>(countsOffsetsAndInstanceCounts), type));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::multiDrawArraysInstancedBaseInstanceANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLint, const GCGLsizei, const GCGLsizei, const GCGLuint> firstsCountsInstanceCountsAndBaseInstances)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawArraysInstancedBaseInstanceANGLE(mode, toArrayReferenceTuple<int32_t, int32_t, int32_t, uint32_t>(firstsCountsInstanceCountsAndBaseInstances)));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::multiDrawElementsInstancedBaseVertexBaseInstanceANGLE(GCGLenum mode, GCGLSpanTuple<const GCGLsizei, const GCGLsizei, const GCGLsizei, const GCGLint, const GCGLuint> countsOffsetsInstanceCountsBaseVerticesAndBaseInstances, GCGLenum type)
{
    if (!isContextLost()) {
        auto sendResult = send(Messages::RemoteGraphicsContextGL::MultiDrawElementsInstancedBaseVertexBaseInstanceANGLE(mode, toArrayReferenceTuple<int32_t, int32_t, int32_t, int32_t, uint32_t>(countsOffsetsInstanceCountsBaseVerticesAndBaseInstances), type));
        if (sendResult != IPC::Error::NoError)
            markContextLost();
    }
}

void RemoteGraphicsContextGLProxy::drawBuffers(std::span<const GCGLenum> bufs)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::DrawBuffers(bufs));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
}

void RemoteGraphicsContextGLProxy::drawBuffersEXT(std::span<const GCGLenum> bufs)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::DrawBuffersEXT(bufs));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
}

void RemoteGraphicsContextGLProxy::invalidateFramebuffer(GCGLenum target, std::span<const GCGLenum> attachments)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::InvalidateFramebuffer(target, attachments));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
}

void RemoteGraphicsContextGLProxy::invalidateSubFramebuffer(GCGLenum target, std::span<const GCGLenum> attachments, GCGLint x, GCGLint y, GCGLsizei width, GCGLsizei height)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::InvalidateSubFramebuffer(target, attachments, x, y, width, height));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
}

#if ENABLE(WEBXR)
void RemoteGraphicsContextGLProxy::framebufferDiscard(GCGLenum target, std::span<const GCGLenum> attachments)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::FramebufferDiscard(target, attachments));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
}
#endif

void RemoteGraphicsContextGLProxy::setDrawingBufferColorSpace(const WebCore::ColorSpace& colorSpace)
{
    if (isContextLost())
        return;
    auto sendResult = send(Messages::RemoteGraphicsContextGL::SetDrawingBufferColorSpace(colorSpace));
    if (sendResult != IPC::Error::NoError) {
        markContextLost();
        return;
    }
    m_drawingBufferColorSpace = colorSpace;
}

void RemoteGraphicsContextGLProxy::wasCreated(std::optional<RemoteGraphicsContextGLInitializationState>&& initializationState)
{
    if (isContextLost())
        return;
    if (!initializationState) {
        markContextLost();
        return;
    }
    ASSERT(!m_didInitialize);
    m_didInitialize = true;
    initialize(initializationState.value());
}

void RemoteGraphicsContextGLProxy::wasLost()
{
    if (isContextLost())
        return;
    waitUntilCopyNativeImageHandled();
    markContextLost();
}

void RemoteGraphicsContextGLProxy::addDebugMessage(GCGLenum type, GCGLenum id, GCGLenum severity, std::span<const char8_t> message)
{
    if (isContextLost())
        return;
    if (m_client)
        m_client->addDebugMessage(type, id, severity, message);
}

void RemoteGraphicsContextGLProxy::memoryCostChanged(std::optional<uint64_t> memoryCost)
{
    if (isContextLost())
        return;

    auto estimatedMemoryCost = estimatedMemoryCostFromIPC(memoryCost);
    if (estimatedMemoryCost == m_estimatedMemoryCost)
        return;

    m_estimatedMemoryCost = estimatedMemoryCost;
    didChangeMemoryCost();
}

void RemoteGraphicsContextGLProxy::markContextLost()
{
    disconnectGpuProcessIfNeeded();
    forceContextLost();
}

bool RemoteGraphicsContextGLProxy::handleMessageToRemovedDestination(IPC::Connection&, IPC::Decoder& decoder)
{
    // Skip messages intended for already removed messageReceiverMap() destinations.
    // These are business as usual. These can happen for example by:
    //  - The object is created and immediately destroyed, before WasCreated was handled.
    //  - A send to GPU process times out, we remove the object. If the GPU process delivers the message at the same
    //    time, it might be in the message delivery callback.
    // When adding new messages to RemoteGraphicsContextGLProxy, add them to this list.
    ASSERT(decoder.messageName() == Messages::RemoteGraphicsContextGLProxy::WasCreated::name()
        || decoder.messageName() == Messages::RemoteGraphicsContextGLProxy::WasLost::name()
        || decoder.messageName() == Messages::RemoteGraphicsContextGLProxy::MemoryCostChanged::name());
    return true;
}

void RemoteGraphicsContextGLProxy::waitUntilInitialized()
{
    if (isContextLost())
        return;
    if (m_didInitialize)
        return;
    if (protect(m_streamConnection)->waitForAndDispatchImmediately<Messages::RemoteGraphicsContextGLProxy::WasCreated>(m_identifier) == IPC::Error::NoError)
        return;
    markContextLost();
}

void RemoteGraphicsContextGLProxy::didClose(IPC::Connection&)
{
    ASSERT(!isContextLost());
    abandonGpuProcess();
    markContextLost();
}

void RemoteGraphicsContextGLProxy::abandonGpuProcess()
{
    if (!m_streamConnection)
        return;
    protect(m_streamConnection)->invalidate();
    m_streamConnection = nullptr;
    m_gpuProcessConnection = nullptr;
}

void RemoteGraphicsContextGLProxy::disconnectGpuProcessIfNeeded()
{
#if PLATFORM(COCOA)
    m_sharedVideoFrameWriter.disable();
#endif
    if (!m_streamConnection)
        return;
    protect(m_streamConnection)->invalidate();
    m_streamConnection = nullptr;
    ensureOnMainRunLoop([identifier = m_identifier, weakGPUProcessConnection = WTF::move(m_gpuProcessConnection)]() {
        RefPtr gpuProcessConnection = weakGPUProcessConnection.get();
        if (!gpuProcessConnection)
            return;
        gpuProcessConnection->releaseGraphicsContextGL(identifier);
    });
    ASSERT(isContextLost());
}

void RemoteGraphicsContextGLProxy::waitUntilCopyNativeImageHandled()
{
    if (!m_hasUnhandledCopyNativeImage || isContextLost())
        return;
    auto sendResult = sendSync(Messages::RemoteGraphicsContextGL::GetErrors());
    UNUSED_VARIABLE(sendResult);
}

uint32_t RemoteGraphicsContextGLProxy::createObjectName()
{
    return ++m_nextObjectName;
}

} // namespace WebKit

#endif
