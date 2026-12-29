/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "RemoteWebGPUSwiftDispatcher.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)

#include "ArgumentCoders.h"
#include "Decoder.h"
#include "GPUConnectionToWebProcess.h"
#include "HandleMessage.h"
#include "Logging.h"
#include "RemoteAdapterMessages.h"
#include "RemoteBindGroupLayoutMessages.h"
#include "RemoteBindGroupMessages.h"
#include "RemoteBufferMessages.h"
#include "RemoteBufferProxy.h"
#include "RemoteCommandBufferMessages.h"
#include "RemoteCommandEncoderMessages.h"
#include "RemoteCompositorIntegrationMessages.h"
#include "RemoteComputePassEncoderMessages.h"
#include "RemoteComputePipelineMessages.h"
#include "RemoteDeviceMessages.h"
#include "RemoteExternalTextureMessages.h"
#include "RemoteGPU.h"
#include "RemoteGPUProxyMessages.h"
#include "RemotePipelineLayoutMessages.h"
#include "RemotePresentationContextMessages.h"
#include "RemoteQuerySetMessages.h"
#include "RemoteQueueMessages.h"
#include "RemoteRenderBundleEncoderMessages.h"
#include "RemoteRenderBundleMessages.h"
#include "RemoteRenderPassEncoderMessages.h"
#include "RemoteRenderPipelineMessages.h"
#include "RemoteSamplerMessages.h"
#include "RemoteShaderModuleMessages.h"
#include "RemoteSharedResourceCache.h"
#include "RemoteTextureMessages.h"
#include "RemoteTextureViewMessages.h"
#include "RemoteXRBindingMessages.h"
#include "RemoteXRProjectionLayerMessages.h"
#include "RemoteXRSubImageMessages.h"
#include "RemoteXRViewMessages.h"
#include "StreamServerConnection.h"
#include "WebGPUBindGroupDescriptor.h"
#include "WebGPUBindGroupEntry.h"
#include "WebGPUBindGroupLayoutDescriptor.h"
#include "WebGPUCanvasConfiguration.h"
#include "WebGPUComputePassDescriptor.h"
#include "WebGPUComputePipelineDescriptor.h"
#include "WebGPUDeviceDescriptor.h"
#include "WebGPUExternalTextureDescriptor.h"
#include "WebGPUImageCopyBuffer.h"
#include "WebGPUImageCopyExternalImage.h"
#include "WebGPUImageCopyTexture.h"
#include "WebGPUImageCopyTextureTagged.h"
#include "WebGPUPipelineLayoutDescriptor.h"
#include "WebGPUPresentationContextDescriptor.h"
#include "WebGPURenderBundleEncoderDescriptor.h"
#include "WebGPURenderPassDescriptor.h"
#include "WebGPURenderPipelineDescriptor.h"
#include "WebGPUShaderModuleDescriptor.h"
#include "WebGPUTextureDescriptor.h"
#include "WebKit-Swift.h"
#include <CoreGraphics/CoreGraphics.h>
#include <CoreVideo/CVPixelBuffer.h>
#include <WebCore/CMUtilities.h>
#include <WebCore/CVUtilities.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/NativeImage.h>
#include <WebCore/SharedMemory.h>
#include <WebCore/VideoFrame.h>
#include <WebCore/VideoFrameCV.h>
#include <WebCore/WebGPUCompositorIntegration.h>
#include <WebCore/WebGPUImageCopyExternalImage.h>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/spi/cocoa/IOSurfaceSPI.h>

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
#include "RemoteVideoFrameObjectHeap.h"
#endif

#if PLATFORM(COCOA) && ENABLE(VIDEO)
#include <WebCore/MediaPlayer.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_streamConnection)
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, m_streamConnection, completion)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteWebGPUSwiftDispatcher);

static constexpr unsigned maxUncapturedErrorsPerSecond = 1000;
static constexpr size_t maxSpareRenderBuffers = 8;

// MARK: - RemoteWebGPUSwiftCallbackBridge

Ref<RemoteWebGPUSwiftCallbackBridge> RemoteWebGPUSwiftCallbackBridge::create(RemoteWebGPUSwiftDispatcher& dispatcher)
{
    return adoptRef(*new RemoteWebGPUSwiftCallbackBridge(dispatcher));
}

RemoteWebGPUSwiftCallbackBridge::RemoteWebGPUSwiftCallbackBridge(RemoteWebGPUSwiftDispatcher& dispatcher)
    : m_dispatcher(&dispatcher)
{
}

RemoteWebGPUSwiftCallbackBridge::~RemoteWebGPUSwiftCallbackBridge() = default;

void RemoteWebGPUSwiftCallbackBridge::detach()
{
    Locker locker { m_lock };
    m_dispatcher = nullptr;
}

void RemoteWebGPUSwiftCallbackBridge::scheduleWork(uint64_t workItemID) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->scheduleWorkFromSwift(workItemID);
}

void RemoteWebGPUSwiftCallbackBridge::completeRequestAdapter(uint64_t callbackID, bool found, const String& name, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData& limits, bool isFallback, uint32_t subgroupMinSize, uint32_t subgroupMaxSize, bool hasUnifiedMemory) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeRequestAdapter(callbackID, found, name, featureRaws, limits, isFallback, subgroupMinSize, subgroupMaxSize, hasUnifiedMemory);
}

void RemoteWebGPUSwiftCallbackBridge::completeRequestDevice(uint64_t callbackID, bool success, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData& limits, const String& error) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeRequestDevice(callbackID, success, featureRaws, limits, error);
}

void RemoteWebGPUSwiftCallbackBridge::completeMapAsync(uint64_t callbackID, bool success, bool hasInlineData, const SwiftWebGPUByteVector& inlineData) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeMapAsync(callbackID, success, hasInlineData, inlineData);
}

void RemoteWebGPUSwiftCallbackBridge::completePopErrorScope(uint64_t callbackID, bool success, bool hasError, uint8_t errorTypeRaw, const String& message) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completePopErrorScope(callbackID, success, hasError, errorTypeRaw, message);
}

void RemoteWebGPUSwiftCallbackBridge::didGenerateUncapturedError(uint64_t deviceIdentifier, uint8_t errorTypeRaw, const String& message) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->didGenerateUncapturedError(deviceIdentifier, errorTypeRaw, message);
}

void RemoteWebGPUSwiftCallbackBridge::completeDeviceLost(uint64_t callbackID, uint8_t reasonRaw, bool isLost) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeDeviceLost(callbackID, reasonRaw, isLost);
}

void RemoteWebGPUSwiftCallbackBridge::completeSubmittedWorkDone(uint64_t callbackID, bool success) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeSubmittedWorkDone(callbackID, success);
}

void RemoteWebGPUSwiftCallbackBridge::completeCompilationInfo(uint64_t callbackID, const SwiftWebGPUCompilationMessageVector& messages) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeCompilationInfo(callbackID, messages);
}

void RemoteWebGPUSwiftCallbackBridge::completeCreatePipelineAsync(uint64_t callbackID, bool success, const String& error) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeCreatePipelineAsync(callbackID, success, error);
}

void RemoteWebGPUSwiftCallbackBridge::completeWaitForSubmittedWork(uint64_t callbackID) const
{
    RefPtr<RemoteWebGPUSwiftDispatcher> dispatcher;
    {
        Locker locker { m_lock };
        dispatcher = m_dispatcher;
    }
    if (dispatcher)
        dispatcher->completeWaitForSubmittedWork(callbackID);
}

// MARK: - SessionHolder & CompositorIntegrationState

struct RemoteWebGPUSwiftDispatcher::SessionHolder {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(SessionHolder);
    explicit SessionHolder(RemoteWebGPUSwiftCallbackBridge& bridge)
        : session(RemoteWebGPUSwiftSession::init(&bridge))
    {
    }

    RemoteWebGPUSwiftSession session;
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(RemoteWebGPUSwiftDispatcher::SessionHolder);

struct RemoteWebGPUSwiftDispatcher::CompositorIntegrationState {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(CompositorIntegrationState);
    struct SpareBuffer {
        UniqueRef<WebCore::IOSurface> surface;
        bool isVolatile { false };
    };

    uint64_t presentationContextIdentifier { 0 };
    uint64_t deviceIdentifier { 0 };
    Vector<UniqueRef<WebCore::IOSurface>> renderBuffers;
    Vector<SpareBuffer> spareRenderBuffers;
    WebCore::IntSize renderBufferSize;
    WebCore::ColorSpace renderBufferColorSpace { WebCore::ColorSpace::SRGB() };
    WebCore::IOSurface::Format renderBufferFormat { WebCore::IOSurface::Format::BGRA };
    WebCore::AlphaPremultiplication alphaMode { WebCore::AlphaPremultiplication::Premultiplied };
#if HAVE(SUPPORT_HDR_DISPLAY)
    std::optional<float> contentsHeadroom;
#endif

    std::optional<size_t> availableSpareIndex(WebCore::IOSurface::Format format, const WebCore::ColorSpace& colorSpace)
    {
        auto index = spareRenderBuffers.findIf([&](auto& spare) {
            return spare.surface->pixelFormat() == format && spare.surface->colorSpace() == colorSpace && !spare.surface->isInUse();
        });
        if (index == notFound)
            return std::nullopt;
        Borrow spares = spareRenderBuffers;
        auto& spare = spares[index];
        if (spare.isVolatile) {
            spare.surface->setVolatile(false);
            spare.isVolatile = false;
        }
        return index;
    }

    std::unique_ptr<WebCore::IOSurface> takeSpare()
    {
        auto index = availableSpareIndex(renderBufferFormat, renderBufferColorSpace);
        if (!index)
            return nullptr;
        auto spare = WTF::move(spareRenderBuffers[*index]);
        spareRenderBuffers.removeAt(*index);
        return spare.surface.moveToUniquePtr();
    }

    void addSpare(UniqueRef<WebCore::IOSurface>&& surface)
    {
        spareRenderBuffers.append({ WTF::move(surface) });
        if (spareRenderBuffers.size() <= maxSpareRenderBuffers)
            return;
        auto index = spareRenderBuffers.findIf([](auto& spare) {
            return !spare.surface->isInUse();
        });
        if (index == notFound || index == spareRenderBuffers.size() - 1)
            index = 0;
        spareRenderBuffers.removeAt(index);
    }

    void updateSpares()
    {
        for (auto& spare : borrow(spareRenderBuffers)) {
            if (spare.isVolatile || spare.surface->isInUse())
                continue;
            spare.surface->setVolatile(true);
            spare.isVolatile = true;
        }
    }

    WebCore::IOSurface::Format copyFormat() const
    {
        switch (renderBufferFormat) {
        case WebCore::IOSurface::Format::RGBA:
            return WebCore::IOSurface::Format::BGRA;
        case WebCore::IOSurface::Format::RGBX:
            return WebCore::IOSurface::Format::BGRX;
        default:
            return renderBufferFormat;
        }
    }

    CGImageAlphaInfo copyAlphaInfo() const
    {
        bool isOpaque = alphaMode != WebCore::AlphaPremultiplication::Premultiplied;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        if (copyFormat() == WebCore::IOSurface::Format::RGBA16F)
            return isOpaque ? kCGImageAlphaNoneSkipLast : kCGImageAlphaPremultipliedLast;
#endif
        return isOpaque ? kCGImageAlphaNoneSkipFirst : kCGImageAlphaPremultipliedFirst;
    }

    WebCore::IOSurface* copyDestination(WebCore::IOSurface::Format format, const WebCore::ColorSpace& colorSpace)
    {
        if (auto index = availableSpareIndex(format, colorSpace))
            return spareRenderBuffers[*index].surface.ptr();
        auto surface = WebCore::IOSurface::create(nullptr, renderBufferSize, colorSpace, WebCore::IOSurface::Name::WebGPU, format);
        if (!surface)
            return nullptr;
        auto* destination = surface.get();
        addSpare(makeUniqueRefFromNonNullUniquePtr(WTF::move(surface)));
        return destination;
    }

    RetainPtr<CVPixelBufferRef> copyToPixelBuffer(RemoteWebGPUSwiftSession& session, uint32_t bufferIndex, WebCore::IOSurface::Format format, ::WebGPU::RenderBufferCopyColorSpace copyColorSpace)
    {
        bool isSRGBCopy = copyColorSpace == ::WebGPU::RenderBufferCopyColorSpace::SRGB;
        auto* copy = copyDestination(format, isSRGBCopy ? WebCore::ColorSpace::SRGB() : renderBufferColorSpace);
        if (!copy)
            return nullptr;
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (contentsHeadroom && !isSRGBCopy)
            copy->setContentEDRHeadroom(*contentsHeadroom);
        else if (copy->contentEDRHeadroom())
            copy->setContentEDRHeadroom(WebCore::Headroom::None);
#endif
        RetainPtr surface = copy->surface();
        bool didCopy = false;
        if (bufferIndex < renderBuffers.size() && presentationContextIdentifier && session.hasDevice(deviceIdentifier)) {
            auto handle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface.get() });
            didCopy = session.presentationContextCopyRenderBuffer(presentationContextIdentifier, bufferIndex, handle.ptr());
        }
        if (!didCopy) {
            RetainPtr context = copy->createPlatformContext();
            if (!context)
                return nullptr;
            CGContextClearRect(context.get(), CGRectMake(0, 0, renderBufferSize.width(), renderBufferSize.height()));
            CGContextFlush(context.get());
        }
        auto pixelBuffer = WebCore::createCVPixelBuffer(surface.get());
        if (!pixelBuffer)
            return nullptr;
        return WTF::move(*pixelBuffer);
    }
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(RemoteWebGPUSwiftDispatcher::CompositorIntegrationState);

// MARK: - Conversion Helpers

static ::WebGPU::Limits fromSwiftLimits(const SwiftWebGPULimitsData& d)
{
    return {
        .maxTextureDimension1D = d.maxTextureDimension1D,
        .maxTextureDimension2D = d.maxTextureDimension2D,
        .maxTextureDimension3D = d.maxTextureDimension3D,
        .maxTextureArrayLayers = d.maxTextureArrayLayers,
        .maxBindGroups = d.maxBindGroups,
        .maxBindGroupsPlusVertexBuffers = d.maxBindGroupsPlusVertexBuffers,
        .maxBindingsPerBindGroup = d.maxBindingsPerBindGroup,
        .maxDynamicUniformBuffersPerPipelineLayout = d.maxDynamicUniformBuffersPerPipelineLayout,
        .maxDynamicStorageBuffersPerPipelineLayout = d.maxDynamicStorageBuffersPerPipelineLayout,
        .maxSampledTexturesPerShaderStage = d.maxSampledTexturesPerShaderStage,
        .maxSamplersPerShaderStage = d.maxSamplersPerShaderStage,
        .maxStorageBuffersPerShaderStage = d.maxStorageBuffersPerShaderStage,
        .maxStorageTexturesPerShaderStage = d.maxStorageTexturesPerShaderStage,
        .maxUniformBuffersPerShaderStage = d.maxUniformBuffersPerShaderStage,
        .maxUniformBufferBindingSize = d.maxUniformBufferBindingSize,
        .maxStorageBufferBindingSize = d.maxStorageBufferBindingSize,
        .minUniformBufferOffsetAlignment = d.minUniformBufferOffsetAlignment,
        .minStorageBufferOffsetAlignment = d.minStorageBufferOffsetAlignment,
        .maxVertexBuffers = d.maxVertexBuffers,
        .maxBufferSize = d.maxBufferSize,
        .maxVertexAttributes = d.maxVertexAttributes,
        .maxVertexBufferArrayStride = d.maxVertexBufferArrayStride,
        .maxInterStageShaderVariables = d.maxInterStageShaderVariables,
        .maxColorAttachments = d.maxColorAttachments,
        .maxColorAttachmentBytesPerSample = d.maxColorAttachmentBytesPerSample,
        .maxComputeWorkgroupStorageSize = d.maxComputeWorkgroupStorageSize,
        .maxComputeInvocationsPerWorkgroup = d.maxComputeInvocationsPerWorkgroup,
        .maxComputeWorkgroupSizeX = d.maxComputeWorkgroupSizeX,
        .maxComputeWorkgroupSizeY = d.maxComputeWorkgroupSizeY,
        .maxComputeWorkgroupSizeZ = d.maxComputeWorkgroupSizeZ,
        .maxComputeWorkgroupsPerDimension = d.maxComputeWorkgroupsPerDimension,
        .maxStorageBuffersInFragmentStage = d.maxStorageBuffersInFragmentStage,
        .maxStorageTexturesInFragmentStage = d.maxStorageTexturesInFragmentStage,
        .maxStorageBuffersInVertexStage = d.maxStorageBuffersInVertexStage,
        .maxStorageTexturesInVertexStage = d.maxStorageTexturesInVertexStage,
        .maxImmediateSize = d.maxImmediateSize,
    };
}

static SwiftWebGPULimitsData toSwiftLimitsData(const ::WebGPU::Limits& l)
{
    return {
        .maxTextureDimension1D = l.maxTextureDimension1D,
        .maxTextureDimension2D = l.maxTextureDimension2D,
        .maxTextureDimension3D = l.maxTextureDimension3D,
        .maxTextureArrayLayers = l.maxTextureArrayLayers,
        .maxBindGroups = l.maxBindGroups,
        .maxBindGroupsPlusVertexBuffers = l.maxBindGroupsPlusVertexBuffers,
        .maxBindingsPerBindGroup = l.maxBindingsPerBindGroup,
        .maxDynamicUniformBuffersPerPipelineLayout = l.maxDynamicUniformBuffersPerPipelineLayout,
        .maxDynamicStorageBuffersPerPipelineLayout = l.maxDynamicStorageBuffersPerPipelineLayout,
        .maxSampledTexturesPerShaderStage = l.maxSampledTexturesPerShaderStage,
        .maxSamplersPerShaderStage = l.maxSamplersPerShaderStage,
        .maxStorageBuffersPerShaderStage = l.maxStorageBuffersPerShaderStage,
        .maxStorageTexturesPerShaderStage = l.maxStorageTexturesPerShaderStage,
        .maxUniformBuffersPerShaderStage = l.maxUniformBuffersPerShaderStage,
        .maxUniformBufferBindingSize = l.maxUniformBufferBindingSize,
        .maxStorageBufferBindingSize = l.maxStorageBufferBindingSize,
        .minUniformBufferOffsetAlignment = l.minUniformBufferOffsetAlignment,
        .minStorageBufferOffsetAlignment = l.minStorageBufferOffsetAlignment,
        .maxVertexBuffers = l.maxVertexBuffers,
        .maxBufferSize = l.maxBufferSize,
        .maxVertexAttributes = l.maxVertexAttributes,
        .maxVertexBufferArrayStride = l.maxVertexBufferArrayStride,
        .maxInterStageShaderVariables = l.maxInterStageShaderVariables,
        .maxColorAttachments = l.maxColorAttachments,
        .maxColorAttachmentBytesPerSample = l.maxColorAttachmentBytesPerSample,
        .maxComputeWorkgroupStorageSize = l.maxComputeWorkgroupStorageSize,
        .maxComputeInvocationsPerWorkgroup = l.maxComputeInvocationsPerWorkgroup,
        .maxComputeWorkgroupSizeX = l.maxComputeWorkgroupSizeX,
        .maxComputeWorkgroupSizeY = l.maxComputeWorkgroupSizeY,
        .maxComputeWorkgroupSizeZ = l.maxComputeWorkgroupSizeZ,
        .maxComputeWorkgroupsPerDimension = l.maxComputeWorkgroupsPerDimension,
        .maxStorageBuffersInFragmentStage = l.maxStorageBuffersInFragmentStage,
        .maxStorageTexturesInFragmentStage = l.maxStorageTexturesInFragmentStage,
        .maxStorageBuffersInVertexStage = l.maxStorageBuffersInVertexStage,
        .maxStorageTexturesInVertexStage = l.maxStorageTexturesInVertexStage,
        .maxImmediateSize = l.maxImmediateSize,
    };
}

static Vector<::WebGPU::FeatureName> fromSwiftFeatures(const SwiftWebGPUByteVector& featureRaws)
{
    Vector<::WebGPU::FeatureName> features;
    features.reserveInitialCapacity(featureRaws.size());
    for (uint8_t raw : featureRaws)
        features.append(static_cast<::WebGPU::FeatureName>(raw));
    return features;
}

static SwiftWebGPUImageCopyBufferInput toSwiftImageCopyBuffer(const WebGPU::ImageCopyBuffer& info)
{
    return {
        .bufferIdentifier = info.buffer.toUInt64(),
        .offset = info.offset,
        .hasBytesPerRow = info.bytesPerRow.has_value(),
        .bytesPerRow = info.bytesPerRow.value_or(0),
        .hasRowsPerImage = info.rowsPerImage.has_value(),
        .rowsPerImage = info.rowsPerImage.value_or(0),
    };
}

static SwiftWebGPUImageCopyTextureInput toSwiftImageCopyTexture(const WebGPU::ImageCopyTexture& info)
{
    auto origin = info.origin.value_or(::WebGPU::Origin3D { });
    return {
        .textureIdentifier = info.texture.toUInt64(),
        .mipLevel = info.mipLevel,
        .originX = origin.x,
        .originY = origin.y,
        .originZ = origin.z,
        .aspectRaw = static_cast<uint8_t>(info.aspect),
    };
}

static SwiftWebGPUConstantEntryVector toSwiftConstants(const Vector<KeyValuePair<String, double>>& constants)
{
    SwiftWebGPUConstantEntryVector out;
    out.reserveInitialCapacity(constants.size());
    for (const auto& entry : constants)
        out.append({ .key = entry.key, .value = entry.value });
    return out;
}

static SwiftWebGPUComputePipelineInput toSwiftComputePipeline(const WebGPU::ComputePipelineDescriptor& desc)
{
    return {
        .label = desc.label,
        .hasLayout = static_cast<bool>(desc.layout),
        .layoutIdentifier = desc.layout ? desc.layout->toUInt64() : 0,
        .moduleIdentifier = desc.compute.module.toUInt64(),
        .hasEntryPoint = !desc.compute.entryPoint.isNull(),
        .entryPoint = desc.compute.entryPoint,
        .constants = toSwiftConstants(desc.compute.constants),
    };
}

static SwiftWebGPURenderPipelineInput toSwiftRenderPipeline(const WebGPU::RenderPipelineDescriptor& desc)
{
    SwiftWebGPURenderPipelineInput out;
    out.label = desc.label;
    out.hasLayout = static_cast<bool>(desc.layout);
    out.layoutIdentifier = desc.layout ? desc.layout->toUInt64() : 0;
    out.vertexModuleIdentifier = desc.vertex.module.toUInt64();
    out.hasVertexEntryPoint = !desc.vertex.entryPoint.isNull();
    out.vertexEntryPoint = desc.vertex.entryPoint;
    out.vertexConstants = toSwiftConstants(desc.vertex.constants);

    out.vertexBuffers.reserveInitialCapacity(desc.vertex.buffers.size());
    for (const auto& optVB : desc.vertex.buffers) {
        if (!optVB) {
            out.vertexBuffers.append({ .present = false });
            continue;
        }
        SwiftWebGPUVertexBufferLayoutInput vb;
        vb.present = true;
        vb.arrayStride = optVB->arrayStride;
        vb.stepModeRaw = static_cast<uint8_t>(optVB->stepMode);
        vb.attributes.reserveInitialCapacity(optVB->attributes.size());
        for (const auto& attr : optVB->attributes)
            vb.attributes.append({ .formatRaw = static_cast<uint8_t>(attr.format), .offset = attr.offset, .shaderLocation = attr.shaderLocation });
        out.vertexBuffers.append(WTF::move(vb));
    }

    auto primitive = desc.primitive.value_or(::WebGPU::PrimitiveState { });
    out.topologyRaw = static_cast<uint8_t>(primitive.topology);
    out.hasStripIndexFormat = primitive.stripIndexFormat.has_value();
    out.stripIndexFormatRaw = primitive.stripIndexFormat ? static_cast<uint8_t>(*primitive.stripIndexFormat) : uint8_t { 0 };
    out.frontFaceRaw = static_cast<uint8_t>(primitive.frontFace);
    out.cullModeRaw = static_cast<uint8_t>(primitive.cullMode);
    out.unclippedDepth = primitive.unclippedDepth;

    if (desc.depthStencil) {
        const auto& ds = *desc.depthStencil;
        out.depthStencil = {
            .present = true,
            .formatRaw = static_cast<uint8_t>(ds.format),
            .hasDepthWriteEnabled = ds.depthWriteEnabled.has_value(),
            .depthWriteEnabled = ds.depthWriteEnabled.value_or(false),
            .hasDepthCompare = ds.depthCompare.has_value(),
            .depthCompareRaw = ds.depthCompare ? static_cast<uint8_t>(*ds.depthCompare) : uint8_t { 0 },
            .stencilFrontCompareRaw = static_cast<uint8_t>(ds.stencilFront.compare),
            .stencilFrontFailOpRaw = static_cast<uint8_t>(ds.stencilFront.failOp),
            .stencilFrontDepthFailOpRaw = static_cast<uint8_t>(ds.stencilFront.depthFailOp),
            .stencilFrontPassOpRaw = static_cast<uint8_t>(ds.stencilFront.passOp),
            .stencilBackCompareRaw = static_cast<uint8_t>(ds.stencilBack.compare),
            .stencilBackFailOpRaw = static_cast<uint8_t>(ds.stencilBack.failOp),
            .stencilBackDepthFailOpRaw = static_cast<uint8_t>(ds.stencilBack.depthFailOp),
            .stencilBackPassOpRaw = static_cast<uint8_t>(ds.stencilBack.passOp),
            .stencilReadMask = ds.stencilReadMask,
            .stencilWriteMask = ds.stencilWriteMask,
            .depthBias = ds.depthBias,
            .depthBiasSlopeScale = ds.depthBiasSlopeScale,
            .depthBiasClamp = ds.depthBiasClamp,
        };
    }

    auto multisample = desc.multisample.value_or(::WebGPU::MultisampleState { });
    out.sampleCount = multisample.count;
    out.sampleMask = multisample.mask;
    out.alphaToCoverageEnabled = multisample.alphaToCoverageEnabled;

    if (desc.fragment) {
        out.hasFragment = true;
        out.fragmentModuleIdentifier = desc.fragment->module.toUInt64();
        out.hasFragmentEntryPoint = !desc.fragment->entryPoint.isNull();
        out.fragmentEntryPoint = desc.fragment->entryPoint;
        out.fragmentConstants = toSwiftConstants(desc.fragment->constants);
        out.colorTargets.reserveInitialCapacity(desc.fragment->targets.size());
        for (const auto& optTarget : desc.fragment->targets) {
            if (!optTarget) {
                out.colorTargets.append({ .present = false });
                continue;
            }
            const auto& ct = *optTarget;
            out.colorTargets.append({
                .present = true,
                .formatRaw = static_cast<uint8_t>(ct.format),
                .writeMaskRaw = ct.writeMask.toRaw(),
                .hasBlend = ct.blend.has_value(),
                .colorOpRaw = ct.blend ? static_cast<uint8_t>(ct.blend->color.operation) : uint8_t { 0 },
                .colorSrcRaw = ct.blend ? static_cast<uint8_t>(ct.blend->color.srcFactor) : uint8_t { 0 },
                .colorDstRaw = ct.blend ? static_cast<uint8_t>(ct.blend->color.dstFactor) : uint8_t { 0 },
                .alphaOpRaw = ct.blend ? static_cast<uint8_t>(ct.blend->alpha.operation) : uint8_t { 0 },
                .alphaSrcRaw = ct.blend ? static_cast<uint8_t>(ct.blend->alpha.srcFactor) : uint8_t { 0 },
                .alphaDstRaw = ct.blend ? static_cast<uint8_t>(ct.blend->alpha.dstFactor) : uint8_t { 0 },
            });
        }
    }
    return out;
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

// MARK: - Lifecycle

Ref<RemoteWebGPUSwiftDispatcher> RemoteWebGPUSwiftDispatcher::create(RemoteGPU& gpu, Ref<IPC::StreamServerConnection>&& streamConnection)
{
    return adoptRef(*new RemoteWebGPUSwiftDispatcher(gpu, WTF::move(streamConnection)));
}

RemoteWebGPUSwiftDispatcher::RemoteWebGPUSwiftDispatcher(RemoteGPU& gpu, Ref<IPC::StreamServerConnection>&& streamConnection)
    : m_gpu(gpu)
    , m_streamConnection(WTF::move(streamConnection))
    , m_callbackBridge(RemoteWebGPUSwiftCallbackBridge::create(*this))
    , m_sessionHolder(makeUnique<SessionHolder>(m_callbackBridge.get()))
{
}

RemoteWebGPUSwiftDispatcher::~RemoteWebGPUSwiftDispatcher()
{
    m_callbackBridge->detach();
}

void RemoteWebGPUSwiftDispatcher::uninitialize()
{
    if (RefPtr connection = std::exchange(m_streamConnection, nullptr)) {
        for (const auto& entry : m_registeredReceivers)
            connection->stopReceivingMessages(static_cast<IPC::ReceiverName>(entry.first), entry.second);
    }
    m_registeredReceivers.clear();
    m_compositorIntegrations.clear();
    m_uncapturedErrorRates.clear();
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    m_deviceVideoFrameReaders.clear();
    m_queueVideoFrameReaders.clear();
#endif

    if (m_sessionHolder)
        m_sessionHolder->session.destroyAndClear();
    m_callbackBridge->detach();

    for (auto& entry : std::exchange(m_pendingRequestAdapters, { }).values())
        entry.second(std::nullopt);
    for (auto& entry : std::exchange(m_pendingRequestDevices, { }).values())
        std::get<2>(entry)({ }, { }, "GPU process shut down"_s);
    for (auto& cb : std::exchange(m_pendingMapAsyncs, { }).values())
        cb(false, std::nullopt);
    for (auto& cb : std::exchange(m_pendingPopErrorScopes, { }).values())
        cb(false, std::nullopt);
    for (auto& cb : std::exchange(m_pendingDeviceLosts, { }).values())
        cb(::WebGPU::DeviceLostReason::Destroyed, true);
    for (auto& cb : std::exchange(m_pendingSubmittedWorkDones, { }).values())
        cb(false);
    for (auto& cb : std::exchange(m_pendingCompilationInfos, { }).values())
        cb({ });
    for (auto& entry : std::exchange(m_pendingPipelineAsyncs, { }).values())
        std::get<2>(entry)(false, ""_s);
    for (auto& entry : std::exchange(m_pendingPipelineWithLayoutAsyncs, { }).values())
        std::get<2>(entry)(false);
    for (auto& cb : std::exchange(m_pendingWaitForWork, { }).values())
        cb();

    m_sessionHolder = nullptr;
}

void RemoteWebGPUSwiftDispatcher::registerReceiver(IPC::ReceiverName receiverName, uint64_t identifier)
{
    if (!m_streamConnection)
        return;
    auto key = std::make_pair(static_cast<uint8_t>(receiverName), identifier);
    if (m_registeredReceivers.add(key).isNewEntry)
        protect(*m_streamConnection)->startReceivingMessages(*this, receiverName, identifier);
}

void RemoteWebGPUSwiftDispatcher::unregisterReceiver(IPC::ReceiverName receiverName, uint64_t identifier)
{
    auto key = std::make_pair(static_cast<uint8_t>(receiverName), identifier);
    if (m_registeredReceivers.remove(key) && m_streamConnection)
        protect(*m_streamConnection)->stopReceivingMessages(receiverName, identifier);
}

// MARK: - Swift -> C++ Callbacks

void RemoteWebGPUSwiftDispatcher::scheduleWorkFromSwift(uint64_t workItemID)
{
    Ref protectedThis = *this;
    protect(m_gpu.get())->workQueue().dispatch([protectedThis = WTF::move(protectedThis), workItemID] mutable {
        if (protectedThis->m_sessionHolder)
            protectedThis->m_sessionHolder->session.runWorkItem(workItemID);
    });
}

void RemoteWebGPUSwiftDispatcher::completeRequestAdapter(uint64_t callbackID, bool found, const String& name, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData& limits, bool isFallback, uint32_t subgroupMinSize, uint32_t subgroupMaxSize, bool hasUnifiedMemory)
{
    auto entry = m_pendingRequestAdapters.take(callbackID);
    if (!entry.second)
        return;
    if (!found) {
        entry.second(std::nullopt);
        return;
    }
    registerReceiver(Messages::RemoteAdapter::messageReceiverName(), entry.first);
    entry.second(RemoteGPURequestAdapterResponse { name, fromSwiftFeatures(featureRaws), fromSwiftLimits(limits), isFallback, subgroupMinSize, subgroupMaxSize, hasUnifiedMemory });
}

void RemoteWebGPUSwiftDispatcher::completeRequestDevice(uint64_t callbackID, bool success, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData& limits, const String& error)
{
    auto entry = m_pendingRequestDevices.take(callbackID);
    auto& callback = std::get<2>(entry);
    if (!callback)
        return;
    if (!success) {
        callback({ }, { }, String { error });
        return;
    }
    uint64_t deviceID = std::get<0>(entry);
    uint64_t queueID = std::get<1>(entry);
    registerReceiver(Messages::RemoteDevice::messageReceiverName(), deviceID);
    registerReceiver(Messages::RemoteQueue::messageReceiverName(), queueID);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    if (RefPtr connection = protect(m_gpu.get())->gpuConnectionToWebProcess()) {
        m_deviceVideoFrameReaders.set(deviceID, makeUnique<SharedVideoFrameReader>(&connection->videoFrameObjectHeap(), connection->webProcessIdentity()));
        m_queueVideoFrameReaders.set(queueID, makeUnique<SharedVideoFrameReader>(&connection->videoFrameObjectHeap(), connection->webProcessIdentity()));
    }
#endif
    callback(fromSwiftFeatures(featureRaws), fromSwiftLimits(limits), { });
}

void RemoteWebGPUSwiftDispatcher::completeMapAsync(uint64_t callbackID, bool success, bool hasInlineData, const SwiftWebGPUByteVector& inlineData)
{
    auto callback = m_pendingMapAsyncs.take(callbackID);
    if (!callback)
        return;
    if (!success) {
        callback(false, std::nullopt);
        return;
    }
    if (hasInlineData) {
        Vector<uint8_t> copy { inlineData };
        callback(true, WTF::move(copy));
    } else
        callback(true, std::nullopt);
}

void RemoteWebGPUSwiftDispatcher::completePopErrorScope(uint64_t callbackID, bool success, bool hasError, uint8_t errorTypeRaw, const String& message)
{
    auto callback = m_pendingPopErrorScopes.take(callbackID);
    if (!callback)
        return;
    if (!hasError) {
        callback(success, std::nullopt);
        return;
    }
    callback(success, ::WebGPU::Error { static_cast<::WebGPU::ErrorType>(errorTypeRaw), message });
}

void RemoteWebGPUSwiftDispatcher::didGenerateUncapturedError(uint64_t deviceIdentifier, uint8_t errorTypeRaw, const String& message)
{
    if (!m_streamConnection)
        return;
    auto& rate = m_uncapturedErrorRates.ensure(deviceIdentifier, [] {
        return UncapturedErrorRateState { };
    }).iterator->value;
    auto now = MonotonicTime::now();
    if (now - rate.windowStart >= 1_s) {
        rate.windowStart = now;
        rate.countInWindow = 0;
    }
    if (rate.countInWindow >= maxUncapturedErrorsPerSecond) {
        if (!rate.didLogDropped) {
            RELEASE_LOG_ERROR(IPC, "RemoteWebGPUSwiftDispatcher: Dropping uncaptured errors, device generates more than %u per second", maxUncapturedErrorsPerSecond);
            rate.didLogDropped = true;
        }
        return;
    }
    ++rate.countInWindow;
    auto sendResult = protect(*m_streamConnection)->send(
        Messages::RemoteGPUProxy::DidGenerateUncapturedError(WebGPUDeviceIdentifier(deviceIdentifier), ::WebGPU::Error { static_cast<::WebGPU::ErrorType>(errorTypeRaw), message }),
        protect(m_gpu.get())->identifier()
    );
    UNUSED_VARIABLE(sendResult);
}

void RemoteWebGPUSwiftDispatcher::completeDeviceLost(uint64_t callbackID, uint8_t reasonRaw, bool isLost)
{
    if (auto callback = m_pendingDeviceLosts.take(callbackID))
        callback(static_cast<::WebGPU::DeviceLostReason>(reasonRaw), isLost);
}

void RemoteWebGPUSwiftDispatcher::completeSubmittedWorkDone(uint64_t callbackID, bool success)
{
    if (auto callback = m_pendingSubmittedWorkDones.take(callbackID))
        callback(success);
}

void RemoteWebGPUSwiftDispatcher::completeCompilationInfo(uint64_t callbackID, const SwiftWebGPUCompilationMessageVector& messages)
{
    auto callback = m_pendingCompilationInfos.take(callbackID);
    if (!callback)
        return;
    Vector<::WebGPU::CompilationMessage> out;
    out.reserveInitialCapacity(messages.size());
    for (const auto& msg : messages) {
        out.append({
            .message = msg.message,
            .type = static_cast<::WebGPU::CompilationMessageType>(msg.typeRaw),
            .lineNum = msg.lineNum,
            .linePos = msg.linePos,
            .offset = msg.offset,
            .length = msg.length,
        });
    }
    callback(WTF::move(out));
}

void RemoteWebGPUSwiftDispatcher::completeCreatePipelineAsync(uint64_t callbackID, bool success, const String& error)
{
    if (auto it = m_pendingPipelineAsyncs.find(callbackID); it != m_pendingPipelineAsyncs.end()) {
        auto entry = m_pendingPipelineAsyncs.take(it);
        if (success)
            registerReceiver(std::get<0>(entry), std::get<1>(entry));
        std::get<2>(entry)(success, success ? String { } : String { error });
        return;
    }
    if (auto it = m_pendingPipelineWithLayoutAsyncs.find(callbackID); it != m_pendingPipelineWithLayoutAsyncs.end()) {
        auto entry = m_pendingPipelineWithLayoutAsyncs.take(it);
        if (success)
            registerReceiver(std::get<0>(entry), std::get<1>(entry));
        std::get<2>(entry)(success);
    }
}

void RemoteWebGPUSwiftDispatcher::completeWaitForSubmittedWork(uint64_t callbackID)
{
    if (auto callback = m_pendingWaitForWork.take(callbackID))
        callback();
}

// MARK: - RemoteGPU Entry Points

void RemoteWebGPUSwiftDispatcher::requestAdapter(const WebGPU::RequestAdapterOptions& options, WebGPUAdapterIdentifier identifier, CompletionHandler<void(std::optional<RemoteGPURequestAdapterResponse>&&)>&& callback)
{
    if (!m_sessionHolder) {
        callback(std::nullopt);
        return;
    }
    auto powerPref = options.powerPreference;
#if CPU(X86_64)
    powerPref = ::WebGPU::PowerPreference::HighPerformance;
#endif
    uint64_t cbID = nextCallbackID();
    m_pendingRequestAdapters.set(cbID, std::make_pair(identifier.toUInt64(), WTF::move(callback)));
    m_sessionHolder->session.requestAdapter(
        powerPref.has_value(),
        powerPref ? static_cast<uint8_t>(*powerPref) : 0,
        options.forceFallbackAdapter,
        options.xrCompatible,
        identifier.toUInt64(),
        cbID
    );
}

void RemoteWebGPUSwiftDispatcher::createPresentationContext(const WebGPU::PresentationContextDescriptor& descriptor, WebGPUPresentationContextIdentifier identifier)
{
    auto* compositor = m_compositorIntegrations.get(descriptor.compositorIntegration.toUInt64());
    MESSAGE_CHECK(compositor);
    m_sessionHolder->session.createPresentationContext(identifier.toUInt64());
    compositor->presentationContextIdentifier = identifier.toUInt64();
    registerReceiver(Messages::RemotePresentationContext::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::createCompositorIntegration(WebGPUCompositorIntegrationIdentifier identifier)
{
    m_compositorIntegrations.set(identifier.toUInt64(), makeUnique<CompositorIntegrationState>());
    registerReceiver(Messages::RemoteCompositorIntegration::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::isValid(WebGPUIdentifier identifier, CompletionHandler<void(bool, bool)>&& completionHandler)
{
    if (!m_sessionHolder) {
        completionHandler(false, false);
        return;
    }
    auto res = m_sessionHolder->session.objectExistsAndValid(identifier.toUInt64());
    if (m_compositorIntegrations.contains(identifier.toUInt64())) {
        if (!res.exists) {
            res.exists = true;
            res.valid = true;
        }
    }
    completionHandler(res.valid, res.exists);
}

// MARK: - Adapter Handlers

void RemoteWebGPUSwiftDispatcher::adapterRequestDevice(const WebGPU::DeviceDescriptor& descriptor, WebGPUDeviceIdentifier identifier, WebGPUQueueIdentifier queueIdentifier, CompletionHandler<void(Vector<::WebGPU::FeatureName>&&, WebGPU::SupportedLimits&&, String&&)>&& callback)
{
    SwiftWebGPUByteVector featureRaws;
    featureRaws.reserveInitialCapacity(descriptor.requiredFeatures.size());
    for (auto f : descriptor.requiredFeatures)
        featureRaws.append(static_cast<uint8_t>(f));
    uint64_t cbID = nextCallbackID();
    m_pendingRequestDevices.set(cbID, std::make_tuple(identifier.toUInt64(), queueIdentifier.toUInt64(), WTF::move(callback)));
    m_sessionHolder->session.adapterRequestDevice(
        m_currentDestinationID,
        descriptor.label,
        featureRaws,
        descriptor.requiredLimits.has_value(),
        descriptor.requiredLimits ? toSwiftLimitsData(*descriptor.requiredLimits) : SwiftWebGPULimitsData { },
        identifier.toUInt64(),
        queueIdentifier.toUInt64(),
        cbID
    );
}

void RemoteWebGPUSwiftDispatcher::adapterDestruct()
{
    unregisterReceiver(Messages::RemoteAdapter::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeAdapter(m_currentDestinationID);
}

// MARK: - Device Handlers

void RemoteWebGPUSwiftDispatcher::deviceDestroy()
{
    m_sessionHolder->session.deviceDestroy(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::deviceDestruct()
{
    unregisterReceiver(Messages::RemoteDevice::messageReceiverName(), m_currentDestinationID);
    m_uncapturedErrorRates.remove(m_currentDestinationID);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    m_deviceVideoFrameReaders.remove(m_currentDestinationID);
#endif
    m_sessionHolder->session.removeDevice(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::deviceCreateXRBinding(WebGPUXRBindingIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateXRBinding(m_currentDestinationID, identifier.toUInt64()));
    registerReceiver(Messages::RemoteXRBinding::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateBuffer(const ::WebGPU::BufferDescriptor& descriptor, WebGPUBufferIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateBuffer(m_currentDestinationID, descriptor.label, descriptor.usage.toRaw(), descriptor.size, descriptor.mappedAtCreation, identifier.toUInt64()));
    registerReceiver(Messages::RemoteBuffer::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateTexture(const WebGPU::TextureDescriptor& descriptor, WebGPUTextureIdentifier identifier)
{
    SwiftWebGPUTextureInput input;
    input.label = descriptor.label;
    input.usageRaw = descriptor.usage.toRaw();
    input.dimensionRaw = static_cast<uint8_t>(descriptor.dimension);
    input.width = descriptor.size.width;
    input.height = descriptor.size.height;
    input.depthOrArrayLayers = descriptor.size.depthOrArrayLayers;
    input.formatRaw = static_cast<uint8_t>(descriptor.format);
    input.mipLevelCount = descriptor.mipLevelCount;
    input.sampleCount = descriptor.sampleCount;
    input.viewFormatRaws.reserveInitialCapacity(descriptor.viewFormats.size());
    for (auto vf : descriptor.viewFormats)
        input.viewFormatRaws.append(static_cast<uint8_t>(vf));
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateTexture(m_currentDestinationID, input, identifier.toUInt64()));
    registerReceiver(Messages::RemoteTexture::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateSampler(const ::WebGPU::SamplerDescriptor& descriptor, WebGPUSamplerIdentifier identifier)
{
    SwiftWebGPUSamplerInput input {
        .label = descriptor.label,
        .addressModeURaw = static_cast<uint8_t>(descriptor.addressModeU),
        .addressModeVRaw = static_cast<uint8_t>(descriptor.addressModeV),
        .addressModeWRaw = static_cast<uint8_t>(descriptor.addressModeW),
        .magFilterRaw = static_cast<uint8_t>(descriptor.magFilter),
        .minFilterRaw = static_cast<uint8_t>(descriptor.minFilter),
        .mipmapFilterRaw = static_cast<uint8_t>(descriptor.mipmapFilter),
        .lodMinClamp = descriptor.lodMinClamp,
        .lodMaxClamp = descriptor.lodMaxClamp,
        .hasCompare = descriptor.compare.has_value(),
        .compareRaw = descriptor.compare ? static_cast<uint8_t>(*descriptor.compare) : uint8_t { 0 },
        .maxAnisotropy = descriptor.maxAnisotropy,
    };
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateSampler(m_currentDestinationID, input, identifier.toUInt64()));
    registerReceiver(Messages::RemoteSampler::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateBindGroupLayout(const WebGPU::BindGroupLayoutDescriptor& descriptor, WebGPUBindGroupLayoutIdentifier identifier)
{
    SwiftWebGPUBindGroupLayoutEntryVector entries;
    entries.reserveInitialCapacity(descriptor.entries.size());
    for (const auto& e : descriptor.entries) {
        SwiftWebGPUBindGroupLayoutEntryInput item;
        item.binding = e.binding;
        item.visibilityRaw = e.visibility.toRaw();
        unsigned kindCount = (e.buffer ? 1 : 0) + (e.sampler ? 1 : 0) + (e.texture ? 1 : 0) + (e.storageTexture ? 1 : 0) + (e.externalTexture ? 1 : 0);
        if (kindCount == 1) {
            if (e.buffer) {
                item.bindingKind = 0;
                item.bufferTypeRaw = static_cast<uint8_t>(e.buffer->type);
                item.hasDynamicOffset = e.buffer->hasDynamicOffset;
                item.minBindingSize = e.buffer->minBindingSize;
            } else if (e.sampler) {
                item.bindingKind = 1;
                item.samplerTypeRaw = static_cast<uint8_t>(e.sampler->type);
            } else if (e.texture) {
                item.bindingKind = 2;
                item.textureSampleTypeRaw = static_cast<uint8_t>(e.texture->sampleType);
                item.viewDimensionRaw = static_cast<uint8_t>(e.texture->viewDimension);
                item.multisampled = e.texture->multisampled;
            } else if (e.storageTexture) {
                item.bindingKind = 3;
                item.storageAccessRaw = static_cast<uint8_t>(e.storageTexture->access);
                item.storageFormatRaw = static_cast<uint8_t>(e.storageTexture->format);
                item.viewDimensionRaw = static_cast<uint8_t>(e.storageTexture->viewDimension);
            } else if (e.externalTexture)
                item.bindingKind = 4;
        }
        entries.append(WTF::move(item));
    }
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateBindGroupLayout(m_currentDestinationID, descriptor.label, entries, identifier.toUInt64()));
    registerReceiver(Messages::RemoteBindGroupLayout::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreatePipelineLayout(const WebGPU::PipelineLayoutDescriptor& descriptor, WebGPUPipelineLayoutIdentifier identifier)
{
    SwiftWebGPUUInt64Vector bglIDs;
    bglIDs.reserveInitialCapacity(descriptor.bindGroupLayouts.size());
    for (auto bglID : descriptor.bindGroupLayouts)
        bglIDs.append(bglID.toUInt64());
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreatePipelineLayout(m_currentDestinationID, descriptor.label, bglIDs, descriptor.isAutogenerated, descriptor.isAutoImmediateSize, descriptor.immediateSize, identifier.toUInt64()));
    registerReceiver(Messages::RemotePipelineLayout::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateBindGroup(const WebGPU::BindGroupDescriptor& descriptor, WebGPUBindGroupIdentifier identifier)
{
    SwiftWebGPUBindGroupEntryVector entries;
    entries.reserveInitialCapacity(descriptor.entries.size());
    for (const auto& e : descriptor.entries) {
        SwiftWebGPUBindGroupEntryInput item;
        item.binding = e.binding;
        WTF::switchOn(e.resource, [&](WebGPUSamplerIdentifier id) {
            item.resourceKind = 1;
            item.resourceIdentifier = id.toUInt64();
        }, [&](WebGPUTextureIdentifier id) {
            item.resourceKind = 3;
            item.resourceIdentifier = id.toUInt64();
        }, [&](WebGPUTextureViewIdentifier id) {
            item.resourceKind = 2;
            item.resourceIdentifier = id.toUInt64();
        }, [&](const WebGPU::BufferBinding& bb) {
            item.resourceKind = 0;
            item.resourceIdentifier = bb.buffer.toUInt64();
            item.bufferOffset = bb.offset;
            item.hasBufferSize = bb.size.has_value();
            item.bufferSize = bb.size.value_or(0);
        }, [&](WebGPUExternalTextureIdentifier id) {
            item.resourceKind = 4;
            item.resourceIdentifier = id.toUInt64();
        });
        entries.append(WTF::move(item));
    }
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateBindGroup(m_currentDestinationID, descriptor.label, descriptor.bindGroupLayout.toUInt64(), entries, identifier.toUInt64()));
    registerReceiver(Messages::RemoteBindGroup::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateShaderModule(const WebGPU::ShaderModuleDescriptor& descriptor, WebGPUShaderModuleIdentifier identifier)
{
    SwiftWebGPUShaderHintVector hints;
    hints.reserveInitialCapacity(descriptor.hints.size());
    for (const auto& hint : descriptor.hints)
        hints.append({ .entryPoint = hint.key, .pipelineLayoutIdentifier = hint.value.pipelineLayout.toUInt64() });
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateShaderModule(m_currentDestinationID, descriptor.label, descriptor.code, hints, identifier.toUInt64()));
    registerReceiver(Messages::RemoteShaderModule::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateComputePipeline(const WebGPU::ComputePipelineDescriptor& descriptor, WebGPUComputePipelineIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateComputePipeline(m_currentDestinationID, toSwiftComputePipeline(descriptor), identifier.toUInt64()));
    registerReceiver(Messages::RemoteComputePipeline::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateComputePipelineWithPipelineLayoutFromPipeline(const WebGPU::ComputePipelineDescriptor& descriptor, WebGPUComputePipelineIdentifier identifier, WebGPUComputePipelineIdentifier pipelineToReplaceIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
    uint64_t cbID = nextCallbackID();
    m_pendingPipelineWithLayoutAsyncs.set(cbID, std::make_tuple(Messages::RemoteComputePipeline::messageReceiverName(), identifier.toUInt64(), WTF::move(completionHandler)));
    if (!m_sessionHolder->session.deviceCreateComputePipelineAsync(m_currentDestinationID, toSwiftComputePipeline(descriptor), true, true, pipelineToReplaceIdentifier.toUInt64(), identifier.toUInt64(), cbID)) {
        auto entry = m_pendingPipelineWithLayoutAsyncs.take(cbID);
        MESSAGE_CHECK_COMPLETION(false, std::get<2>(entry)(false));
    }
}

void RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipeline(const WebGPU::RenderPipelineDescriptor& descriptor, WebGPURenderPipelineIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateRenderPipeline(m_currentDestinationID, toSwiftRenderPipeline(descriptor), identifier.toUInt64()));
    registerReceiver(Messages::RemoteRenderPipeline::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipelineWithPipelineLayoutFromPipeline(const WebGPU::RenderPipelineDescriptor& descriptor, WebGPURenderPipelineIdentifier identifier, WebGPURenderPipelineIdentifier pipelineToReplaceIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
    uint64_t cbID = nextCallbackID();
    m_pendingPipelineWithLayoutAsyncs.set(cbID, std::make_tuple(Messages::RemoteRenderPipeline::messageReceiverName(), identifier.toUInt64(), WTF::move(completionHandler)));
    if (!m_sessionHolder->session.deviceCreateRenderPipelineAsync(m_currentDestinationID, toSwiftRenderPipeline(descriptor), true, true, pipelineToReplaceIdentifier.toUInt64(), identifier.toUInt64(), cbID)) {
        auto entry = m_pendingPipelineWithLayoutAsyncs.take(cbID);
        MESSAGE_CHECK_COMPLETION(false, std::get<2>(entry)(false));
    }
}

void RemoteWebGPUSwiftDispatcher::deviceCreateComputePipelineAsync(const WebGPU::ComputePipelineDescriptor& descriptor, WebGPUComputePipelineIdentifier identifier, CompletionHandler<void(bool, String&&)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingPipelineAsyncs.set(cbID, std::make_tuple(Messages::RemoteComputePipeline::messageReceiverName(), identifier.toUInt64(), WTF::move(callback)));
    if (!m_sessionHolder->session.deviceCreateComputePipelineAsync(m_currentDestinationID, toSwiftComputePipeline(descriptor), false, false, 0, identifier.toUInt64(), cbID)) {
        auto entry = m_pendingPipelineAsyncs.take(cbID);
        std::get<2>(entry)(false, ""_s);
    }
}

void RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipelineAsync(const WebGPU::RenderPipelineDescriptor& descriptor, WebGPURenderPipelineIdentifier identifier, CompletionHandler<void(bool, String&&)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingPipelineAsyncs.set(cbID, std::make_tuple(Messages::RemoteRenderPipeline::messageReceiverName(), identifier.toUInt64(), WTF::move(callback)));
    if (!m_sessionHolder->session.deviceCreateRenderPipelineAsync(m_currentDestinationID, toSwiftRenderPipeline(descriptor), false, false, 0, identifier.toUInt64(), cbID)) {
        auto entry = m_pendingPipelineAsyncs.take(cbID);
        std::get<2>(entry)(false, ""_s);
    }
}

void RemoteWebGPUSwiftDispatcher::deviceCreateCommandEncoder(const std::optional<::WebGPU::CommandEncoderDescriptor>& descriptor, WebGPUCommandEncoderIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateCommandEncoder(m_currentDestinationID, descriptor ? descriptor->label : String { }, identifier.toUInt64()));
    registerReceiver(Messages::RemoteCommandEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateRenderBundleEncoder(const WebGPU::RenderBundleEncoderDescriptor& descriptor, WebGPURenderBundleEncoderIdentifier identifier)
{
    SwiftWebGPUInt32Vector colorFormats;
    colorFormats.reserveInitialCapacity(descriptor.colorFormats.size());
    for (const auto& optFmt : descriptor.colorFormats)
        colorFormats.append(optFmt ? static_cast<int32_t>(static_cast<uint8_t>(*optFmt)) : -1);
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateRenderBundleEncoder(
        m_currentDestinationID,
        descriptor.label,
        colorFormats,
        descriptor.depthStencilFormat.has_value(),
        descriptor.depthStencilFormat ? static_cast<uint8_t>(*descriptor.depthStencilFormat) : 0,
        descriptor.sampleCount,
        descriptor.depthReadOnly,
        descriptor.stencilReadOnly,
        identifier.toUInt64()
    ));
    registerReceiver(Messages::RemoteRenderBundleEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceCreateQuerySet(const ::WebGPU::QuerySetDescriptor& descriptor, WebGPUQuerySetIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateQuerySet(m_currentDestinationID, descriptor.label, static_cast<uint8_t>(descriptor.type), descriptor.count, identifier.toUInt64()));
    registerReceiver(Messages::RemoteQuerySet::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::devicePushErrorScope(::WebGPU::ErrorFilter errorFilter)
{
    m_sessionHolder->session.devicePushErrorScope(m_currentDestinationID, static_cast<uint8_t>(errorFilter));
}

void RemoteWebGPUSwiftDispatcher::devicePopErrorScope(CompletionHandler<void(bool, std::optional<::WebGPU::Error>&&)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingPopErrorScopes.set(cbID, WTF::move(callback));
    m_sessionHolder->session.devicePopErrorScope(m_currentDestinationID, cbID);
}

void RemoteWebGPUSwiftDispatcher::deviceSetListensForUncapturedErrors(bool listens)
{
    m_sessionHolder->session.deviceSetListensForUncapturedErrors(m_currentDestinationID, listens);
}

void RemoteWebGPUSwiftDispatcher::deviceResolveDeviceLostPromise(CompletionHandler<void(::WebGPU::DeviceLostReason, bool)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingDeviceLosts.set(cbID, WTF::move(callback));
    m_sessionHolder->session.deviceResolveDeviceLostPromise(m_currentDestinationID, cbID);
}

void RemoteWebGPUSwiftDispatcher::deviceSetLabel(String&& label) { m_sessionHolder->session.deviceSetLabel(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::devicePauseAllErrorReporting(bool pause) { m_sessionHolder->session.devicePauseAllErrorReporting(m_currentDestinationID, pause); }
void RemoteWebGPUSwiftDispatcher::deviceGenerateAValidationError(String&& message) { m_sessionHolder->session.deviceGenerateValidationError(m_currentDestinationID, message); }

void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBindGroup(WebGPUBindGroupIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidBindGroup(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteBindGroup::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBindGroupLayout(WebGPUBindGroupLayoutIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidBindGroupLayout(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteBindGroupLayout::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBuffer(WebGPUBufferIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidBuffer(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteBuffer::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidCommandBuffer(WebGPUCommandBufferIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidCommandBuffer(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteCommandBuffer::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidCommandEncoder(WebGPUCommandEncoderIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidCommandEncoder(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteCommandEncoder::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidComputePipeline(WebGPUComputePipelineIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidComputePipeline(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteComputePipeline::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidPipelineLayout(WebGPUPipelineLayoutIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidPipelineLayout(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemotePipelineLayout::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidQuerySet(WebGPUQuerySetIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidQuerySet(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteQuerySet::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidRenderBundleEncoder(String&& error, WebGPURenderBundleEncoderIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidRenderBundleEncoder(m_currentDestinationID, error, id.toUInt64()));
    registerReceiver(Messages::RemoteRenderBundleEncoder::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidRenderPipeline(WebGPURenderPipelineIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidRenderPipeline(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteRenderPipeline::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidSampler(WebGPUSamplerIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidSampler(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteSampler::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidShaderModule(WebGPUShaderModuleIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidShaderModule(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteShaderModule::messageReceiverName(), id.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::deviceCreateInvalidTexture(WebGPUTextureIdentifier id)
{
    MESSAGE_CHECK(m_sessionHolder->session.deviceCreateInvalidTexture(m_currentDestinationID, id.toUInt64()));
    registerReceiver(Messages::RemoteTexture::messageReceiverName(), id.toUInt64());
}

#if PLATFORM(COCOA) && ENABLE(VIDEO)
void RemoteWebGPUSwiftDispatcher::deviceSetSharedVideoFrameSemaphore(IPC::Semaphore&& semaphore)
{
    if (auto* reader = m_deviceVideoFrameReaders.get(m_currentDestinationID))
        reader->setSemaphore(WTF::move(semaphore));
}

void RemoteWebGPUSwiftDispatcher::deviceSetSharedVideoFrameMemory(WebCore::SharedMemoryHandle&& handle)
{
    if (auto* reader = m_deviceVideoFrameReaders.get(m_currentDestinationID))
        reader->setSharedMemory(WTF::move(handle));
}

void RemoteWebGPUSwiftDispatcher::deviceImportExternalTextureFromVideoFrame(const WebGPU::ExternalTextureDescriptor& descriptor, WebGPUExternalTextureIdentifier identifier)
{
    RetainPtr<CVPixelBufferRef> pixelBuffer;
    if (descriptor.sharedFrame) {
        if (auto* reader = m_deviceVideoFrameReaders.get(m_currentDestinationID)) {
            auto sharedFrame = *descriptor.sharedFrame;
            if (auto videoFrame = reader->read(WTF::move(sharedFrame)))
                pixelBuffer = videoFrame->pixelBuffer();
        }
    } else if (descriptor.mediaIdentifier) {
        if (RefPtr connection = protect(m_gpu.get())->gpuConnectionToWebProcess()) {
            connection->performWithMediaPlayerOnMainThread(*descriptor.mediaIdentifier, [&](auto& player) mutable {
                auto videoFrame = player.videoFrameForCurrentTime();
                pixelBuffer = videoFrame ? videoFrame->pixelBuffer() : nullptr;
            });
        }
    }
    RefPtr<SwiftWebGPUIOSurfaceHandle> surfaceHandle;
    if (pixelBuffer) {
        if (IOSurfaceRef surface = CVPixelBufferGetIOSurface(pixelBuffer.get()))
            surfaceHandle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface });
    }
    MESSAGE_CHECK(m_sessionHolder->session.deviceImportExternalTexture(
        m_currentDestinationID,
        descriptor.label,
        surfaceHandle.get(),
        static_cast<uint8_t>(WebCore::convertToWebGPU(descriptor.colorSpace)),
        static_cast<uint32_t>(std::max(0, descriptor.visibleSize.width())),
        static_cast<uint32_t>(std::max(0, descriptor.visibleSize.height())),
        descriptor.linearHDRHeadroom,
        identifier.toUInt64()
    ));
    registerReceiver(Messages::RemoteExternalTexture::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::deviceUpdateExternalTexture(WebGPUExternalTextureIdentifier externalTextureIdentifier, const WebCore::MediaPlayerIdentifier& mediaPlayerIdentifier)
{
    RetainPtr<CVPixelBufferRef> pixelBuffer;
    if (RefPtr connection = protect(m_gpu.get())->gpuConnectionToWebProcess()) {
        connection->performWithMediaPlayerOnMainThread(mediaPlayerIdentifier, [&](auto& player) mutable {
            auto videoFrame = player.videoFrameForCurrentTime();
            pixelBuffer = videoFrame ? videoFrame->pixelBuffer() : nullptr;
        });
    }
    RefPtr<SwiftWebGPUIOSurfaceHandle> surfaceHandle;
    if (pixelBuffer) {
        if (IOSurfaceRef surface = CVPixelBufferGetIOSurface(pixelBuffer.get()))
            surfaceHandle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface });
    }
    m_sessionHolder->session.deviceUpdateExternalTexture(externalTextureIdentifier.toUInt64(), surfaceHandle.get());
}
#endif

// MARK: - Queue Handlers

void RemoteWebGPUSwiftDispatcher::queueDestruct()
{
    unregisterReceiver(Messages::RemoteQueue::messageReceiverName(), m_currentDestinationID);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    m_queueVideoFrameReaders.remove(m_currentDestinationID);
#endif
    m_sessionHolder->session.removeQueue(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::queueSubmit(Vector<WebGPUCommandBufferIdentifier>&& commandBuffers)
{
    SwiftWebGPUUInt64Vector ids;
    ids.reserveInitialCapacity(commandBuffers.size());
    for (auto id : commandBuffers)
        ids.append(id.toUInt64());
    m_sessionHolder->session.queueSubmit(m_currentDestinationID, ids);
}

void RemoteWebGPUSwiftDispatcher::queueOnSubmittedWorkDone(CompletionHandler<void(bool)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingSubmittedWorkDones.set(cbID, WTF::move(callback));
    m_sessionHolder->session.queueOnSubmittedWorkDone(m_currentDestinationID, cbID);
}

void RemoteWebGPUSwiftDispatcher::queueWriteBufferWithCopy(WebGPUBufferIdentifier buffer, uint64_t bufferOffset, Vector<uint8_t>&& data)
{
    MESSAGE_CHECK(data.size() <= WebGPU::maxCrossProcessResourceCopySize);
    m_sessionHolder->session.queueWriteBuffer(m_currentDestinationID, buffer.toUInt64(), bufferOffset, data);
}

void RemoteWebGPUSwiftDispatcher::queueWriteBuffer(WebGPUBufferIdentifier buffer, uint64_t bufferOffset, std::optional<WebCore::SharedMemoryHandle>&& dataHandle, CompletionHandler<void(bool)>&& completionHandler)
{
    auto data = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    if (!data || data->size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }
    SwiftWebGPUByteVector bytes { data->span() };
    completionHandler(m_sessionHolder->session.queueWriteBuffer(m_currentDestinationID, buffer.toUInt64(), bufferOffset, bytes));
}

void RemoteWebGPUSwiftDispatcher::queueWriteTexture(const WebGPU::ImageCopyTexture& destination, std::optional<WebCore::SharedMemoryHandle>&& dataHandle, const ::WebGPU::TexelCopyBufferLayout& dataLayout, const ::WebGPU::Extent3D& size, CompletionHandler<void(bool)>&& completionHandler)
{
    auto data = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    if (!data || data->size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }
    SwiftWebGPUByteVector bytes { data->span() };
    completionHandler(m_sessionHolder->session.queueWriteTexture(
        m_currentDestinationID,
        toSwiftImageCopyTexture(destination),
        bytes,
        dataLayout.offset,
        dataLayout.bytesPerRow.has_value(),
        dataLayout.bytesPerRow.value_or(0),
        dataLayout.rowsPerImage.has_value(),
        dataLayout.rowsPerImage.value_or(0),
        size.width,
        size.height,
        size.depthOrArrayLayers
    ));
}

void RemoteWebGPUSwiftDispatcher::queueWriteTextureWithCopy(const WebGPU::ImageCopyTexture& destination, Vector<uint8_t>&& data, const ::WebGPU::TexelCopyBufferLayout& dataLayout, const ::WebGPU::Extent3D& size)
{
    MESSAGE_CHECK(data.size() <= WebGPU::maxCrossProcessResourceCopySize);
    m_sessionHolder->session.queueWriteTexture(
        m_currentDestinationID,
        toSwiftImageCopyTexture(destination),
        data,
        dataLayout.offset,
        dataLayout.bytesPerRow.has_value(),
        dataLayout.bytesPerRow.value_or(0),
        dataLayout.rowsPerImage.has_value(),
        dataLayout.rowsPerImage.value_or(0),
        size.width,
        size.height,
        size.depthOrArrayLayers
    );
}

void RemoteWebGPUSwiftDispatcher::queueCopyExternalImageToTexture(const WebGPU::ImageCopyExternalImage& source, const WebGPU::ImageCopyTextureTagged& destination, const ::WebGPU::Extent3D& copySize, CompletionHandler<void()>&& completionHandler)
{
    CompletionHandlerCallingScope callCompletionHandler(WTF::move(completionHandler));
    if (!source.imageBufferIdentifier)
        return;
    RefPtr sourceImageBuffer = protect(m_gpu.get())->imageBuffer(*source.imageBufferIdentifier);
    if (!sourceImageBuffer)
        return;
    auto* surface = sourceImageBuffer->surface();
    if (!surface)
        return;
    auto surfaceHandle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface->surface() });
    auto origin = source.origin.value_or(::WebGPU::Origin2D { });
    m_sessionHolder->session.queueCopyExternalImageToTexture(
        m_currentDestinationID,
        surfaceHandle.ptr(),
        false,
        SwiftWebGPUByteVector { },
        0,
        origin.x,
        origin.y,
        source.flipY,
        toSwiftImageCopyTexture(destination),
        copySize.width,
        copySize.height,
        copySize.depthOrArrayLayers
    );
}

void RemoteWebGPUSwiftDispatcher::queueCopyExternalImageDataToTexture(const WebGPU::ImageCopyExternalImageData& source, Vector<uint32_t>&& data, const WebGPU::ImageCopyTextureTagged& destination, const ::WebGPU::Extent3D& copySize)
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

    SwiftWebGPUByteVector pixelBytes { byteSpan };
    auto origin = source.origin.value_or(::WebGPU::Origin2D { });
    m_sessionHolder->session.queueCopyExternalImageToTexture(
        m_currentDestinationID,
        nullptr,
        true,
        pixelBytes,
        source.bytesPerRow,
        origin.x,
        origin.y,
        source.flipY,
        toSwiftImageCopyTexture(destination),
        copySize.width,
        copySize.height,
        copySize.depthOrArrayLayers
    );
}

#if PLATFORM(COCOA) && ENABLE(VIDEO)
void RemoteWebGPUSwiftDispatcher::queueSetSharedVideoFrameSemaphore(IPC::Semaphore&& semaphore)
{
    if (auto* reader = m_queueVideoFrameReaders.get(m_currentDestinationID))
        reader->setSemaphore(WTF::move(semaphore));
}

void RemoteWebGPUSwiftDispatcher::queueSetSharedVideoFrameMemory(WebCore::SharedMemoryHandle&& handle)
{
    if (auto* reader = m_queueVideoFrameReaders.get(m_currentDestinationID))
        reader->setSharedMemory(WTF::move(handle));
}

void RemoteWebGPUSwiftDispatcher::queueCopyExternalImageFromVideoFrameToTexture(WebGPU::ImageCopyExternalImageVideoSource&& source, const WebGPU::ImageCopyTextureTagged& destination, const ::WebGPU::Extent3D& copySize)
{
    MESSAGE_CHECK(source.sourceSize.width() >= 0 && source.sourceSize.height() >= 0);
    RetainPtr<CVPixelBufferRef> pixelBuffer;
    if (source.sharedFrame) {
        if (auto* reader = m_queueVideoFrameReaders.get(m_currentDestinationID)) {
            if (auto videoFrame = reader->read(WTF::move(*source.sharedFrame)))
                pixelBuffer = videoFrame->pixelBuffer();
        }
    } else if (source.mediaIdentifier) {
        if (RefPtr connection = protect(m_gpu.get())->gpuConnectionToWebProcess()) {
            connection->performWithMediaPlayerOnMainThread(*source.mediaIdentifier, [&](auto& player) mutable {
                if (auto videoFrame = player.videoFrameForCurrentTime())
                    pixelBuffer = videoFrame->pixelBuffer();
            });
        }
    }
    if (!pixelBuffer)
        return;
    IOSurfaceRef surface = CVPixelBufferGetIOSurface(pixelBuffer.get());
    if (!surface)
        return;
    auto surfaceHandle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface });
    auto origin = source.origin.value_or(::WebGPU::Origin2D { });
    m_sessionHolder->session.queueCopyExternalImageToTexture(
        m_currentDestinationID,
        surfaceHandle.ptr(),
        false,
        SwiftWebGPUByteVector { },
        0,
        origin.x,
        origin.y,
        source.flipY,
        toSwiftImageCopyTexture(destination),
        copySize.width,
        copySize.height,
        copySize.depthOrArrayLayers
    );
}
#endif

void RemoteWebGPUSwiftDispatcher::queueSetLabel(String&& label) { m_sessionHolder->session.queueSetLabel(m_currentDestinationID, label); }

// MARK: - Buffer Handlers

void RemoteWebGPUSwiftDispatcher::bufferGetMappedRange(uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& callback)
{
    auto res = m_sessionHolder->session.bufferGetMappedRange(m_currentDestinationID, offset, size.has_value(), size.value_or(0));
    MESSAGE_CHECK_COMPLETION(res.ok, callback(std::nullopt));
    callback(WTF::move(res.bytes));
}

void RemoteWebGPUSwiftDispatcher::bufferMapAsync(OptionSet<::WebGPU::MapMode> mapModeFlags, uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(bool, std::optional<Vector<uint8_t>>&&)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingMapAsyncs.set(cbID, WTF::move(callback));
    m_sessionHolder->session.bufferMapAsync(m_currentDestinationID, mapModeFlags.toRaw(), offset, size.has_value(), size.value_or(0), WebGPU::maxCrossProcessResourceCopySize, cbID);
}

void RemoteWebGPUSwiftDispatcher::bufferCopy(std::optional<WebCore::SharedMemoryHandle>&& dataHandle, uint64_t offset, CompletionHandler<void(bool)>&& completionHandler)
{
    auto sharedData = dataHandle ? WebCore::SharedMemory::map(WTF::move(*dataHandle), WebCore::SharedMemory::Protection::ReadOnly) : nullptr;
    if (!sharedData || sharedData->size() <= WebGPU::maxCrossProcessResourceCopySize) {
        completionHandler(false);
        return;
    }
    SwiftWebGPUByteVector bytes { sharedData->span() };
    completionHandler(m_sessionHolder->session.bufferCopyBytes(m_currentDestinationID, bytes, offset));
}

void RemoteWebGPUSwiftDispatcher::bufferCopyWithCopy(Vector<uint8_t>&& data, uint64_t offset)
{
    m_sessionHolder->session.bufferCopyBytes(m_currentDestinationID, data, offset);
}

void RemoteWebGPUSwiftDispatcher::bufferUnmap() { m_sessionHolder->session.bufferUnmap(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::bufferDestroy() { m_sessionHolder->session.bufferDestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::bufferDestruct()
{
    unregisterReceiver(Messages::RemoteBuffer::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeBuffer(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::bufferSetLabel(String&& label) { m_sessionHolder->session.bufferSetLabel(m_currentDestinationID, label); }

// MARK: - Texture / TextureView / ExternalTexture

void RemoteWebGPUSwiftDispatcher::textureCreateView(const std::optional<::WebGPU::TextureViewDescriptor>& descriptor, WebGPUTextureViewIdentifier identifier)
{
    SwiftWebGPUTextureViewInput input;
    if (descriptor) {
        input.hasDescriptor = true;
        input.label = descriptor->label;
        input.hasFormat = descriptor->format.has_value();
        input.formatRaw = descriptor->format ? static_cast<uint8_t>(*descriptor->format) : 0;
        input.hasDimension = descriptor->dimension.has_value();
        input.dimensionRaw = descriptor->dimension ? static_cast<uint8_t>(*descriptor->dimension) : 0;
        input.baseMipLevel = descriptor->baseMipLevel;
        input.hasMipLevelCount = descriptor->mipLevelCount.has_value();
        input.mipLevelCount = descriptor->mipLevelCount.value_or(0);
        input.baseArrayLayer = descriptor->baseArrayLayer;
        input.hasArrayLayerCount = descriptor->arrayLayerCount.has_value();
        input.arrayLayerCount = descriptor->arrayLayerCount.value_or(0);
        input.aspectRaw = static_cast<uint8_t>(descriptor->aspect);
        input.usageRaw = descriptor->usage.toRaw();
        input.swizzleR = static_cast<uint8_t>(descriptor->swizzle.r);
        input.swizzleG = static_cast<uint8_t>(descriptor->swizzle.g);
        input.swizzleB = static_cast<uint8_t>(descriptor->swizzle.b);
        input.swizzleA = static_cast<uint8_t>(descriptor->swizzle.a);
    }
    MESSAGE_CHECK(m_sessionHolder->session.textureCreateView(m_currentDestinationID, input, identifier.toUInt64()));
    registerReceiver(Messages::RemoteTextureView::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::textureCreateInvalidView(WebGPUTextureViewIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.textureCreateInvalidView(m_currentDestinationID, identifier.toUInt64()));
    registerReceiver(Messages::RemoteTextureView::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::textureDestroy() { m_sessionHolder->session.textureDestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::textureUndestroy() { m_sessionHolder->session.textureUndestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::textureDestruct()
{
    unregisterReceiver(Messages::RemoteTexture::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeTexture(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::textureSetLabel(String&& label) { m_sessionHolder->session.textureSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::textureViewDestruct()
{
    unregisterReceiver(Messages::RemoteTextureView::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeTextureView(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::textureViewSetLabel(String&& label) { m_sessionHolder->session.textureViewSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::externalTextureDestroy() { m_sessionHolder->session.externalTextureDestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::externalTextureUndestroy() { m_sessionHolder->session.externalTextureUndestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::externalTextureDestruct()
{
    unregisterReceiver(Messages::RemoteExternalTexture::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeExternalTexture(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::externalTextureSetLabel(String&& label) { m_sessionHolder->session.externalTextureSetLabel(m_currentDestinationID, label); }

// MARK: - Sampler / QuerySet / BindGroupLayout / PipelineLayout / BindGroup / ShaderModule / Pipelines

void RemoteWebGPUSwiftDispatcher::samplerDestruct()
{
    unregisterReceiver(Messages::RemoteSampler::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeSampler(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::samplerSetLabel(String&& label) { m_sessionHolder->session.samplerSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::querySetDestroy() { m_sessionHolder->session.querySetDestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::querySetDestruct()
{
    unregisterReceiver(Messages::RemoteQuerySet::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeQuerySet(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::querySetSetLabel(String&& label) { m_sessionHolder->session.querySetSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::bindGroupLayoutDestruct()
{
    unregisterReceiver(Messages::RemoteBindGroupLayout::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeBindGroupLayout(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::bindGroupLayoutSetLabel(String&& label) { m_sessionHolder->session.bindGroupLayoutSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::pipelineLayoutDestruct()
{
    unregisterReceiver(Messages::RemotePipelineLayout::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removePipelineLayout(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::pipelineLayoutSetLabel(String&& label) { m_sessionHolder->session.pipelineLayoutSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::bindGroupDestruct()
{
    unregisterReceiver(Messages::RemoteBindGroup::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeBindGroup(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::bindGroupUpdateExternalTextures(WebGPUExternalTextureIdentifier extID, CompletionHandler<void(bool)>&& completion)
{
    completion(m_sessionHolder->session.bindGroupUpdateExternalTextures(m_currentDestinationID, extID.toUInt64()));
}
void RemoteWebGPUSwiftDispatcher::bindGroupSetLabel(String&& label) { m_sessionHolder->session.bindGroupSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::shaderModuleCompilationInfo(CompletionHandler<void(Vector<::WebGPU::CompilationMessage>&&)>&& callback)
{
    uint64_t cbID = nextCallbackID();
    m_pendingCompilationInfos.set(cbID, WTF::move(callback));
    m_sessionHolder->session.shaderModuleCompilationInfo(m_currentDestinationID, cbID);
}
void RemoteWebGPUSwiftDispatcher::shaderModuleDestruct()
{
    unregisterReceiver(Messages::RemoteShaderModule::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeShaderModule(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::shaderModuleSetLabel(String&& label) { m_sessionHolder->session.shaderModuleSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::computePipelineGetBindGroupLayout(uint32_t index, WebGPUBindGroupLayoutIdentifier identifier)
{
    if (m_sessionHolder->session.computePipelineGetBindGroupLayout(m_currentDestinationID, index, identifier.toUInt64()))
        registerReceiver(Messages::RemoteBindGroupLayout::messageReceiverName(), identifier.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::computePipelineDestruct()
{
    unregisterReceiver(Messages::RemoteComputePipeline::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeComputePipeline(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::computePipelineSetLabel(String&& label) { m_sessionHolder->session.computePipelineSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::renderPipelineGetBindGroupLayout(uint32_t index, WebGPUBindGroupLayoutIdentifier identifier)
{
    if (m_sessionHolder->session.renderPipelineGetBindGroupLayout(m_currentDestinationID, index, identifier.toUInt64()))
        registerReceiver(Messages::RemoteBindGroupLayout::messageReceiverName(), identifier.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::renderPipelineDestruct()
{
    unregisterReceiver(Messages::RemoteRenderPipeline::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeRenderPipeline(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::renderPipelineSetLabel(String&& label) { m_sessionHolder->session.renderPipelineSetLabel(m_currentDestinationID, label); }

// MARK: - CommandEncoder / CommandBuffer

void RemoteWebGPUSwiftDispatcher::commandEncoderBeginRenderPass(const WebGPU::RenderPassDescriptor& descriptor, WebGPURenderPassEncoderIdentifier identifier)
{
    SwiftWebGPURenderPassInput input;
    input.label = descriptor.label;
    input.colorAttachments.reserveInitialCapacity(descriptor.colorAttachments.size());
    for (const auto& optCA : descriptor.colorAttachments) {
        if (!optCA) {
            input.colorAttachments.append({ .present = false });
            continue;
        }
        SwiftWebGPURenderPassColorAttachmentInput ca;
        ca.present = true;
        WTF::switchOn(optCA->view, [&](WebGPUTextureViewIdentifier id) {
            ca.viewIsTexture = false;
            ca.viewIdentifier = id.toUInt64();
        }, [&](WebGPUTextureIdentifier id) {
            ca.viewIsTexture = true;
            ca.viewIdentifier = id.toUInt64();
        });
        ca.hasDepthSlice = optCA->depthSlice.has_value();
        ca.depthSlice = optCA->depthSlice.value_or(0);
        if (optCA->resolveTarget) {
            ca.hasResolveTarget = true;
            WTF::switchOn(*optCA->resolveTarget, [&](WebGPUTextureViewIdentifier id) {
                ca.resolveIsTexture = false;
                ca.resolveIdentifier = id.toUInt64();
            }, [&](WebGPUTextureIdentifier id) {
                ca.resolveIsTexture = true;
                ca.resolveIdentifier = id.toUInt64();
            });
        }
        auto clear = optCA->clearValue.value_or(::WebGPU::Color { });
        ca.clearR = clear.r;
        ca.clearG = clear.g;
        ca.clearB = clear.b;
        ca.clearA = clear.a;
        ca.loadOpRaw = static_cast<uint8_t>(optCA->loadOp);
        ca.storeOpRaw = static_cast<uint8_t>(optCA->storeOp);
        input.colorAttachments.append(WTF::move(ca));
    }

    if (descriptor.depthStencilAttachment) {
        const auto& ds = *descriptor.depthStencilAttachment;
        input.depthStencilAttachment.present = true;
        WTF::switchOn(ds.view, [&](WebGPUTextureViewIdentifier id) {
            input.depthStencilAttachment.viewIsTexture = false;
            input.depthStencilAttachment.viewIdentifier = id.toUInt64();
        }, [&](WebGPUTextureIdentifier id) {
            input.depthStencilAttachment.viewIsTexture = true;
            input.depthStencilAttachment.viewIdentifier = id.toUInt64();
        });
        input.depthStencilAttachment.depthClearValue = ds.depthClearValue;
        input.depthStencilAttachment.hasDepthLoadOp = ds.depthLoadOp.has_value();
        input.depthStencilAttachment.depthLoadOpRaw = ds.depthLoadOp ? static_cast<uint8_t>(*ds.depthLoadOp) : 0;
        input.depthStencilAttachment.hasDepthStoreOp = ds.depthStoreOp.has_value();
        input.depthStencilAttachment.depthStoreOpRaw = ds.depthStoreOp ? static_cast<uint8_t>(*ds.depthStoreOp) : 0;
        input.depthStencilAttachment.depthReadOnly = ds.depthReadOnly;
        input.depthStencilAttachment.stencilClearValue = ds.stencilClearValue;
        input.depthStencilAttachment.hasStencilLoadOp = ds.stencilLoadOp.has_value();
        input.depthStencilAttachment.stencilLoadOpRaw = ds.stencilLoadOp ? static_cast<uint8_t>(*ds.stencilLoadOp) : 0;
        input.depthStencilAttachment.hasStencilStoreOp = ds.stencilStoreOp.has_value();
        input.depthStencilAttachment.stencilStoreOpRaw = ds.stencilStoreOp ? static_cast<uint8_t>(*ds.stencilStoreOp) : 0;
        input.depthStencilAttachment.stencilReadOnly = ds.stencilReadOnly;
    }

    input.hasOcclusionQuerySet = descriptor.occlusionQuerySet.has_value();
    input.occlusionQuerySetIdentifier = descriptor.occlusionQuerySet ? descriptor.occlusionQuerySet->toUInt64() : 0;
    if (descriptor.timestampWrites) {
        input.hasTimestampWrites = true;
        input.timestampQuerySetIdentifier = descriptor.timestampWrites->querySet.toUInt64();
        input.hasBeginningTimestampIndex = descriptor.timestampWrites->beginningOfPassWriteIndex.has_value();
        input.beginningTimestampIndex = descriptor.timestampWrites->beginningOfPassWriteIndex.value_or(0);
        input.hasEndTimestampIndex = descriptor.timestampWrites->endOfPassWriteIndex.has_value();
        input.endTimestampIndex = descriptor.timestampWrites->endOfPassWriteIndex.value_or(0);
    }
    input.maxDrawCount = descriptor.maxDrawCount.value_or(50000000);

    MESSAGE_CHECK(m_sessionHolder->session.commandEncoderBeginRenderPass(m_currentDestinationID, input, identifier.toUInt64()));
    registerReceiver(Messages::RemoteRenderPassEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::commandEncoderBeginComputePass(const std::optional<WebGPU::ComputePassDescriptor>& descriptor, WebGPUComputePassEncoderIdentifier identifier)
{
    String label = descriptor ? descriptor->label : String { };
    bool hasTS = descriptor && descriptor->timestampWrites.has_value();
    uint64_t tsQSID = hasTS ? descriptor->timestampWrites->querySet.toUInt64() : 0;
    bool hasBegin = hasTS && descriptor->timestampWrites->beginningOfPassWriteIndex.has_value();
    uint32_t beginIdx = hasBegin ? *descriptor->timestampWrites->beginningOfPassWriteIndex : 0;
    bool hasEnd = hasTS && descriptor->timestampWrites->endOfPassWriteIndex.has_value();
    uint32_t endIdx = hasEnd ? *descriptor->timestampWrites->endOfPassWriteIndex : 0;
    MESSAGE_CHECK(m_sessionHolder->session.commandEncoderBeginComputePass(m_currentDestinationID, label, hasTS, tsQSID, hasBegin, beginIdx, hasEnd, endIdx, identifier.toUInt64()));
    registerReceiver(Messages::RemoteComputePassEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::commandEncoderBeginInvalidRenderPass(String&& error, WebGPURenderPassEncoderIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.commandEncoderBeginInvalidRenderPass(m_currentDestinationID, error, identifier.toUInt64()));
    registerReceiver(Messages::RemoteRenderPassEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::commandEncoderBeginInvalidComputePass(String&& error, WebGPUComputePassEncoderIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.commandEncoderBeginInvalidComputePass(m_currentDestinationID, error, identifier.toUInt64()));
    registerReceiver(Messages::RemoteComputePassEncoder::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::commandEncoderCopyBufferToBuffer(WebGPUBufferIdentifier source, uint64_t sourceOffset, WebGPUBufferIdentifier destination, uint64_t destinationOffset, uint64_t size)
{
    m_sessionHolder->session.commandEncoderCopyBufferToBuffer(m_currentDestinationID, source.toUInt64(), sourceOffset, destination.toUInt64(), destinationOffset, size);
}

void RemoteWebGPUSwiftDispatcher::commandEncoderCopyBufferToTexture(const WebGPU::ImageCopyBuffer& source, const WebGPU::ImageCopyTexture& destination, const ::WebGPU::Extent3D& copySize)
{
    m_sessionHolder->session.commandEncoderCopyBufferToTexture(m_currentDestinationID, toSwiftImageCopyBuffer(source), toSwiftImageCopyTexture(destination), copySize.width, copySize.height, copySize.depthOrArrayLayers);
}

void RemoteWebGPUSwiftDispatcher::commandEncoderCopyTextureToBuffer(const WebGPU::ImageCopyTexture& source, const WebGPU::ImageCopyBuffer& destination, const ::WebGPU::Extent3D& copySize)
{
    m_sessionHolder->session.commandEncoderCopyTextureToBuffer(m_currentDestinationID, toSwiftImageCopyTexture(source), toSwiftImageCopyBuffer(destination), copySize.width, copySize.height, copySize.depthOrArrayLayers);
}

void RemoteWebGPUSwiftDispatcher::commandEncoderCopyTextureToTexture(const WebGPU::ImageCopyTexture& source, const WebGPU::ImageCopyTexture& destination, const ::WebGPU::Extent3D& copySize)
{
    m_sessionHolder->session.commandEncoderCopyTextureToTexture(m_currentDestinationID, toSwiftImageCopyTexture(source), toSwiftImageCopyTexture(destination), copySize.width, copySize.height, copySize.depthOrArrayLayers);
}

void RemoteWebGPUSwiftDispatcher::commandEncoderClearBuffer(WebGPUBufferIdentifier buffer, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.commandEncoderClearBuffer(m_currentDestinationID, buffer.toUInt64(), offset, size.has_value(), size.value_or(0));
}

void RemoteWebGPUSwiftDispatcher::commandEncoderDestruct()
{
    unregisterReceiver(Messages::RemoteCommandEncoder::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeCommandEncoder(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::commandEncoderPushDebugGroup(String&& label) { m_sessionHolder->session.commandEncoderPushDebugGroup(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::commandEncoderPopDebugGroup() { m_sessionHolder->session.commandEncoderPopDebugGroup(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::commandEncoderInsertDebugMarker(String&& label) { m_sessionHolder->session.commandEncoderInsertDebugMarker(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::commandEncoderWriteTimestamp(WebGPUQuerySetIdentifier querySet, uint32_t queryIndex) { m_sessionHolder->session.commandEncoderWriteTimestamp(m_currentDestinationID, querySet.toUInt64(), queryIndex); }
void RemoteWebGPUSwiftDispatcher::commandEncoderResolveQuerySet(WebGPUQuerySetIdentifier querySet, uint32_t firstQuery, uint32_t queryCount, WebGPUBufferIdentifier destination, uint64_t destinationOffset)
{
    m_sessionHolder->session.commandEncoderResolveQuerySet(m_currentDestinationID, querySet.toUInt64(), firstQuery, queryCount, destination.toUInt64(), destinationOffset);
}
void RemoteWebGPUSwiftDispatcher::commandEncoderFinish(const ::WebGPU::CommandBufferDescriptor& descriptor, WebGPUCommandBufferIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.commandEncoderFinish(m_currentDestinationID, descriptor.label, identifier.toUInt64()));
    registerReceiver(Messages::RemoteCommandBuffer::messageReceiverName(), identifier.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::commandEncoderMakeInvalid(String&& error) { m_sessionHolder->session.commandEncoderMakeInvalid(m_currentDestinationID, error); }
void RemoteWebGPUSwiftDispatcher::commandEncoderSetLabel(String&& label) { m_sessionHolder->session.commandEncoderSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::commandBufferDestruct()
{
    unregisterReceiver(Messages::RemoteCommandBuffer::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeCommandBuffer(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::commandBufferSetLabel(String&& label) { m_sessionHolder->session.commandBufferSetLabel(m_currentDestinationID, label); }

// MARK: - ComputePassEncoder

void RemoteWebGPUSwiftDispatcher::computePassDestruct()
{
    unregisterReceiver(Messages::RemoteComputePassEncoder::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeComputePassEncoder(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::computePassSetPipeline(WebGPUComputePipelineIdentifier id) { m_sessionHolder->session.computePassSetPipeline(m_currentDestinationID, id.toUInt64()); }
void RemoteWebGPUSwiftDispatcher::computePassDispatch(uint32_t x, uint32_t y, uint32_t z) { m_sessionHolder->session.computePassDispatch(m_currentDestinationID, x, y, z); }
void RemoteWebGPUSwiftDispatcher::computePassDispatchIndirect(WebGPUBufferIdentifier buf, uint64_t offset) { m_sessionHolder->session.computePassDispatchIndirect(m_currentDestinationID, buf.toUInt64(), offset); }
void RemoteWebGPUSwiftDispatcher::computePassEnd() { m_sessionHolder->session.computePassEnd(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::computePassSetBindGroup(uint32_t index, std::optional<WebGPUBindGroupIdentifier> bg, std::optional<Vector<uint32_t>>&& offsets)
{
    m_sessionHolder->session.computePassSetBindGroup(m_currentDestinationID, index, bg.has_value(), bg ? bg->toUInt64() : 0, offsets ? *offsets : SwiftWebGPUUInt32Vector { });
}
void RemoteWebGPUSwiftDispatcher::computePassSetImmediates(uint32_t rangeOffset, Vector<uint32_t>&& data)
{
    SwiftWebGPUByteVector bytes { asByteSpan(borrow(data)->span()) };
    m_sessionHolder->session.computePassSetImmediates(m_currentDestinationID, rangeOffset, bytes);
}
void RemoteWebGPUSwiftDispatcher::computePassPushDebugGroup(String&& label) { m_sessionHolder->session.computePassPushDebugGroup(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::computePassPopDebugGroup() { m_sessionHolder->session.computePassPopDebugGroup(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::computePassInsertDebugMarker(String&& label) { m_sessionHolder->session.computePassInsertDebugMarker(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::computePassSetLabel(String&& label) { m_sessionHolder->session.computePassSetLabel(m_currentDestinationID, label); }

// MARK: - RenderPassEncoder

void RemoteWebGPUSwiftDispatcher::renderPassDestruct()
{
    unregisterReceiver(Messages::RemoteRenderPassEncoder::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeRenderPassEncoder(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::renderPassSetPipeline(WebGPURenderPipelineIdentifier id) { m_sessionHolder->session.renderPassSetPipeline(m_currentDestinationID, id.toUInt64()); }
void RemoteWebGPUSwiftDispatcher::renderPassSetIndexBuffer(WebGPUBufferIdentifier buf, ::WebGPU::IndexFormat fmt, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderPassSetIndexBuffer(m_currentDestinationID, buf.toUInt64(), static_cast<uint8_t>(fmt), offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderPassSetVertexBuffer(uint32_t slot, WebGPUBufferIdentifier buf, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderPassSetVertexBuffer(m_currentDestinationID, slot, true, buf.toUInt64(), offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderPassUnsetVertexBuffer(uint32_t slot, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderPassSetVertexBuffer(m_currentDestinationID, slot, false, 0, offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderPassDraw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) { m_sessionHolder->session.renderPassDraw(m_currentDestinationID, vc, ic, fv, fi); }
void RemoteWebGPUSwiftDispatcher::renderPassDrawIndexed(uint32_t ic, uint32_t inst, uint32_t fi, int32_t bv, uint32_t finst) { m_sessionHolder->session.renderPassDrawIndexed(m_currentDestinationID, ic, inst, fi, bv, finst); }
void RemoteWebGPUSwiftDispatcher::renderPassDrawIndirect(WebGPUBufferIdentifier buf, uint64_t offset) { m_sessionHolder->session.renderPassDrawIndirect(m_currentDestinationID, buf.toUInt64(), offset); }
void RemoteWebGPUSwiftDispatcher::renderPassDrawIndexedIndirect(WebGPUBufferIdentifier buf, uint64_t offset) { m_sessionHolder->session.renderPassDrawIndexedIndirect(m_currentDestinationID, buf.toUInt64(), offset); }
void RemoteWebGPUSwiftDispatcher::renderPassSetBindGroup(uint32_t index, std::optional<WebGPUBindGroupIdentifier> bg, std::optional<Vector<uint32_t>>&& offsets)
{
    m_sessionHolder->session.renderPassSetBindGroup(m_currentDestinationID, index, bg.has_value(), bg ? bg->toUInt64() : 0, offsets ? *offsets : SwiftWebGPUUInt32Vector { });
}
void RemoteWebGPUSwiftDispatcher::renderPassSetImmediates(uint32_t rangeOffset, Vector<uint32_t>&& data)
{
    SwiftWebGPUByteVector bytes { asByteSpan(borrow(data)->span()) };
    m_sessionHolder->session.renderPassSetImmediates(m_currentDestinationID, rangeOffset, bytes);
}
void RemoteWebGPUSwiftDispatcher::renderPassPushDebugGroup(String&& label) { m_sessionHolder->session.renderPassPushDebugGroup(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::renderPassPopDebugGroup() { m_sessionHolder->session.renderPassPopDebugGroup(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::renderPassInsertDebugMarker(String&& label) { m_sessionHolder->session.renderPassInsertDebugMarker(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::renderPassSetViewport(float x, float y, float w, float h, float minD, float maxD) { m_sessionHolder->session.renderPassSetViewport(m_currentDestinationID, x, y, w, h, minD, maxD); }
void RemoteWebGPUSwiftDispatcher::renderPassSetScissorRect(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { m_sessionHolder->session.renderPassSetScissorRect(m_currentDestinationID, x, y, w, h); }
void RemoteWebGPUSwiftDispatcher::renderPassSetBlendConstant(::WebGPU::Color c) { m_sessionHolder->session.renderPassSetBlendConstant(m_currentDestinationID, c.r, c.g, c.b, c.a); }
void RemoteWebGPUSwiftDispatcher::renderPassSetStencilReference(uint32_t ref) { m_sessionHolder->session.renderPassSetStencilReference(m_currentDestinationID, ref); }
void RemoteWebGPUSwiftDispatcher::renderPassBeginOcclusionQuery(uint32_t idx) { m_sessionHolder->session.renderPassBeginOcclusionQuery(m_currentDestinationID, idx); }
void RemoteWebGPUSwiftDispatcher::renderPassEndOcclusionQuery() { m_sessionHolder->session.renderPassEndOcclusionQuery(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::renderPassExecuteBundles(Vector<WebGPURenderBundleIdentifier>&& bundles)
{
    SwiftWebGPUUInt64Vector ids;
    ids.reserveInitialCapacity(bundles.size());
    for (auto id : bundles)
        ids.append(id.toUInt64());
    m_sessionHolder->session.renderPassExecuteBundles(m_currentDestinationID, ids);
}
void RemoteWebGPUSwiftDispatcher::renderPassEnd() { m_sessionHolder->session.renderPassEnd(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::renderPassMakeInvalid(String&& error) { m_sessionHolder->session.renderPassMakeInvalid(m_currentDestinationID, error); }
void RemoteWebGPUSwiftDispatcher::renderPassSetLabel(String&& label) { m_sessionHolder->session.renderPassSetLabel(m_currentDestinationID, label); }

// MARK: - RenderBundleEncoder / RenderBundle

void RemoteWebGPUSwiftDispatcher::renderBundleEncoderDestruct()
{
    unregisterReceiver(Messages::RemoteRenderBundleEncoder::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeRenderBundleEncoder(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetPipeline(WebGPURenderPipelineIdentifier id) { m_sessionHolder->session.renderBundleEncoderSetPipeline(m_currentDestinationID, id.toUInt64()); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetIndexBuffer(WebGPUBufferIdentifier buf, ::WebGPU::IndexFormat fmt, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderBundleEncoderSetIndexBuffer(m_currentDestinationID, buf.toUInt64(), static_cast<uint8_t>(fmt), offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetVertexBuffer(uint32_t slot, WebGPUBufferIdentifier buf, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderBundleEncoderSetVertexBuffer(m_currentDestinationID, slot, true, buf.toUInt64(), offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderUnsetVertexBuffer(uint32_t slot, uint64_t offset, std::optional<uint64_t> size)
{
    m_sessionHolder->session.renderBundleEncoderSetVertexBuffer(m_currentDestinationID, slot, false, 0, offset, size.has_value(), size.value_or(0));
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderDraw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) { m_sessionHolder->session.renderBundleEncoderDraw(m_currentDestinationID, vc, ic, fv, fi); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndexed(uint32_t ic, uint32_t inst, uint32_t fi, int32_t bv, uint32_t finst) { m_sessionHolder->session.renderBundleEncoderDrawIndexed(m_currentDestinationID, ic, inst, fi, bv, finst); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndirect(WebGPUBufferIdentifier buf, uint64_t offset) { m_sessionHolder->session.renderBundleEncoderDrawIndirect(m_currentDestinationID, buf.toUInt64(), offset); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndexedIndirect(WebGPUBufferIdentifier buf, uint64_t offset) { m_sessionHolder->session.renderBundleEncoderDrawIndexedIndirect(m_currentDestinationID, buf.toUInt64(), offset); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetBindGroup(uint32_t index, std::optional<WebGPUBindGroupIdentifier> bg, std::optional<Vector<uint32_t>>&& offsets)
{
    m_sessionHolder->session.renderBundleEncoderSetBindGroup(m_currentDestinationID, index, bg.has_value(), bg ? bg->toUInt64() : 0, offsets ? *offsets : SwiftWebGPUUInt32Vector { });
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetImmediates(uint32_t rangeOffset, Vector<uint32_t>&& data)
{
    SwiftWebGPUByteVector bytes { asByteSpan(borrow(data)->span()) };
    m_sessionHolder->session.renderBundleEncoderSetImmediates(m_currentDestinationID, rangeOffset, bytes);
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderPushDebugGroup(String&& label) { m_sessionHolder->session.renderBundleEncoderPushDebugGroup(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderPopDebugGroup() { m_sessionHolder->session.renderBundleEncoderPopDebugGroup(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderInsertDebugMarker(String&& label) { m_sessionHolder->session.renderBundleEncoderInsertDebugMarker(m_currentDestinationID, label); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderFinish(const ::WebGPU::RenderBundleDescriptor& descriptor, WebGPURenderBundleIdentifier identifier)
{
    MESSAGE_CHECK(m_sessionHolder->session.renderBundleEncoderFinish(m_currentDestinationID, descriptor.label, identifier.toUInt64()));
    registerReceiver(Messages::RemoteRenderBundle::messageReceiverName(), identifier.toUInt64());
}
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderMakeInvalid(String&& error) { m_sessionHolder->session.renderBundleEncoderMakeInvalid(m_currentDestinationID, error); }
void RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetLabel(String&& label) { m_sessionHolder->session.renderBundleEncoderSetLabel(m_currentDestinationID, label); }

void RemoteWebGPUSwiftDispatcher::renderBundleDestruct()
{
    unregisterReceiver(Messages::RemoteRenderBundle::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeRenderBundle(m_currentDestinationID);
}
void RemoteWebGPUSwiftDispatcher::renderBundleSetLabel(String&& label) { m_sessionHolder->session.renderBundleSetLabel(m_currentDestinationID, label); }

// MARK: - PresentationContext / CompositorIntegration

void RemoteWebGPUSwiftDispatcher::presentationContextConfigure(const WebGPU::CanvasConfiguration& cfg)
{
    m_sessionHolder->session.presentationContextConfigure(
        m_currentDestinationID,
        cfg.device.toUInt64(),
        static_cast<uint8_t>(cfg.format),
        cfg.usage.toRaw(),
        cfg.width,
        cfg.height,
        cfg.reportValidationErrors
    );
}

void RemoteWebGPUSwiftDispatcher::presentationContextUnconfigure()
{
    m_sessionHolder->session.presentationContextUnconfigure(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::presentationContextGetCurrentTexture(WebGPUTextureIdentifier identifier, uint32_t frameIndex)
{
    if (m_sessionHolder->session.presentationContextGetCurrentTexture(m_currentDestinationID, identifier.toUInt64(), frameIndex))
        registerReceiver(Messages::RemoteTexture::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::presentationContextDestruct()
{
    unregisterReceiver(Messages::RemotePresentationContext::messageReceiverName(), m_currentDestinationID);
    for (auto& comp : m_compositorIntegrations.values()) {
        if (comp->presentationContextIdentifier == m_currentDestinationID)
            comp->presentationContextIdentifier = 0;
    }
    m_sessionHolder->session.removePresentationContext(m_currentDestinationID);
}

#if PLATFORM(COCOA)
void RemoteWebGPUSwiftDispatcher::compositorRecreateRenderBuffers(int width, int height, WebCore::ColorSpace&& colorSpace, WebCore::AlphaPremultiplication alphaMode, ::WebGPU::TextureFormat textureFormat, WebGPUDeviceIdentifier deviceIdentifier, CompletionHandler<void(uint32_t)>&& callback)
{
    auto* comp = m_compositorIntegrations.get(m_currentDestinationID);
    MESSAGE_CHECK_COMPLETION(comp && m_sessionHolder->session.hasDevice(deviceIdentifier.toUInt64()), callback(0));

    comp->renderBuffers.clear();
    comp->spareRenderBuffers.clear();
#if HAVE(SUPPORT_HDR_DISPLAY)
    comp->contentsHeadroom = std::nullopt;
#endif
    comp->deviceIdentifier = deviceIdentifier.toUInt64();
    comp->alphaMode = alphaMode;
    if (comp->presentationContextIdentifier)
        m_sessionHolder->session.presentationContextUnconfigure(comp->presentationContextIdentifier);

    WebCore::IOSurface::Format colorFormat;
    switch (textureFormat) {
    case ::WebGPU::TextureFormat::Rgba8unorm:
    case ::WebGPU::TextureFormat::Rgba8unormSRGB:
        colorFormat = alphaMode == WebCore::AlphaPremultiplication::Unpremultiplied ? WebCore::IOSurface::Format::RGBX : WebCore::IOSurface::Format::RGBA;
        break;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case ::WebGPU::TextureFormat::Rgba16float:
        colorFormat = WebCore::IOSurface::Format::RGBA16F;
        break;
#endif
    default:
        colorFormat = alphaMode == WebCore::AlphaPremultiplication::Unpremultiplied ? WebCore::IOSurface::Format::BGRX : WebCore::IOSurface::Format::BGRA;
        break;
    }

    comp->renderBufferSize = WebCore::WebGPUCompositorIntegration::renderBufferSize(width, height);
    comp->renderBufferColorSpace = WTF::move(colorSpace);
    comp->renderBufferFormat = colorFormat;
    for (unsigned i = 0; i < 3; ++i) {
        if (auto buffer = WebCore::IOSurface::create(nullptr, comp->renderBufferSize, comp->renderBufferColorSpace, WebCore::IOSurface::Name::WebGPU, comp->renderBufferFormat))
            comp->renderBuffers.append(makeUniqueRefFromNonNullUniquePtr(WTF::move(buffer)));
    }

    if (comp->presentationContextIdentifier) {
        m_sessionHolder->session.presentationContextBeginUpdatingIOSurfaces(comp->presentationContextIdentifier, static_cast<uint32_t>(comp->renderBuffers.size()));
        for (auto& surface : borrow(comp->renderBuffers)) {
            auto handle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { surface->surface() });
            m_sessionHolder->session.presentationContextAppendIOSurface(comp->presentationContextIdentifier, handle.ptr());
        }
        m_sessionHolder->session.presentationContextFinishUpdatingIOSurfaces(comp->presentationContextIdentifier);
    }

    callback(static_cast<uint32_t>(comp->renderBuffers.size()));
}

void RemoteWebGPUSwiftDispatcher::compositorPrepareForDisplay(uint32_t frameIndex, CompletionHandler<void(Seconds, Seconds, MachSendRight&&, std::optional<uint32_t>)>&& completionHandler)
{
    auto* comp = m_compositorIntegrations.get(m_currentDestinationID);
    if (!comp) {
        completionHandler(0_s, 0_s, { }, std::nullopt);
        return;
    }

    uint64_t ctxID = comp->presentationContextIdentifier;
    if (ctxID)
        m_sessionHolder->session.presentationContextPresent(ctxID, frameIndex);

    MachSendRight displayBuffer;
    std::optional<uint32_t> replacedIndex;
    if (frameIndex < comp->renderBuffers.size()) {
        displayBuffer = borrow(comp->renderBuffers)[frameIndex]->createSendRight();
        uint32_t nextIdx = (frameIndex + 1) % comp->renderBuffers.size();
        if (nextIdx != frameIndex) {
            comp->updateSpares();
            if (borrow(comp->renderBuffers)[nextIdx]->isInUse()) {
                auto replacement = comp->takeSpare();
                if (!replacement)
                    replacement = WebCore::IOSurface::create(nullptr, comp->renderBufferSize, comp->renderBufferColorSpace, WebCore::IOSurface::Name::WebGPU, comp->renderBufferFormat);
                if (replacement) {
#if HAVE(SUPPORT_HDR_DISPLAY)
                    if (comp->contentsHeadroom)
                        replacement->setContentEDRHeadroom(*comp->contentsHeadroom);
#endif
                    comp->addSpare(std::exchange(borrow(comp->renderBuffers)[nextIdx], makeUniqueRefFromNonNullUniquePtr(WTF::move(replacement))));
                    if (ctxID) {
                        auto handle = SwiftWebGPUIOSurfaceHandle::create(RetainPtr { comp->renderBuffers[nextIdx]->surface() });
                        m_sessionHolder->session.presentationContextReplaceIOSurface(ctxID, nextIdx, handle.ptr());
                    }
                    replacedIndex = nextIdx;
                }
            }
        }
    }

    Seconds gpuCost = ctxID ? Seconds(m_sessionHolder->session.presentationContextLastFrameGPUCostSeconds(ctxID)) : 0_s;
    Seconds presentStall = ctxID ? Seconds(m_sessionHolder->session.presentationContextLastFramePresentStallSeconds(ctxID)) : 0_s;
    if (!ctxID) {
        completionHandler(gpuCost, presentStall, WTF::move(displayBuffer), replacedIndex);
        return;
    }
    uint64_t cbID = nextCallbackID();
    m_pendingWaitForWork.set(cbID, [completionHandler = WTF::move(completionHandler), gpuCost, presentStall, displayBuffer = WTF::move(displayBuffer), replacedIndex] mutable {
        completionHandler(gpuCost, presentStall, WTF::move(displayBuffer), replacedIndex);
    });
    m_sessionHolder->session.presentationContextWaitForSubmittedWork(ctxID, cbID);
}
#endif

void RemoteWebGPUSwiftDispatcher::compositorCopyNativeImage(uint32_t bufferIndex, RemoteNativeImageReference nativeImageReference)
{
    auto* comp = m_compositorIntegrations.get(m_currentDestinationID);
    MESSAGE_CHECK(comp);
    RetainPtr pixelBuffer = comp->copyToPixelBuffer(m_sessionHolder->session, bufferIndex, comp->copyFormat(), ::WebGPU::RenderBufferCopyColorSpace::RenderBuffer);
    auto contentHeadroom = WebCore::Headroom::None;
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (comp->contentsHeadroom)
        contentHeadroom = WebCore::Headroom { std::max<float>(*comp->contentsHeadroom, WebCore::Headroom::None) };
#endif
    RefPtr image = pixelBuffer ? WebCore::NativeImage::createTransient(WTF::move(pixelBuffer), comp->copyAlphaInfo(), comp->renderBufferColorSpace.platformColorSpace(), contentHeadroom) : nullptr;
    MESSAGE_CHECK(image);
    bool success = protect(m_gpu.get())->sharedResourceCache()->addNativeImage(nativeImageReference, image.releaseNonNull());
    MESSAGE_CHECK(success);
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
void RemoteWebGPUSwiftDispatcher::compositorCopyVideoFrame(uint32_t bufferIndex, RemoteVideoFrameReference reference, CompletionHandler<void(std::optional<RemoteVideoFrameProxyProperties>&&)>&& completionHandler)
{
    std::optional<RemoteVideoFrameProxyProperties> result;
    auto* comp = m_compositorIntegrations.get(m_currentDestinationID);
    if (comp) {
        if (RefPtr connection = protect(m_gpu.get())->gpuConnectionToWebProcess()) {
            auto copyColorSpace = ::WebGPU::RenderBufferCopyColorSpace::RenderBuffer;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
            if (comp->renderBufferFormat == WebCore::IOSurface::Format::RGBA16F)
                copyColorSpace = ::WebGPU::RenderBufferCopyColorSpace::SRGB;
#endif
            if (auto colorSpace = WebCore::videoColorSpaceForRGBContents(copyColorSpace == ::WebGPU::RenderBufferCopyColorSpace::SRGB ? WebCore::ColorSpace::SRGB() : comp->renderBufferColorSpace)) {
                bool isOpaque = comp->alphaMode != WebCore::AlphaPremultiplication::Premultiplied;
                if (RetainPtr pixelBuffer = comp->copyToPixelBuffer(m_sessionHolder->session, bufferIndex, isOpaque ? WebCore::IOSurface::Format::BGRX : WebCore::IOSurface::Format::BGRA, copyColorSpace)) {
                    WebCore::setAlphaInfoForCVPixelBuffer(pixelBuffer.get(), isOpaque ? kCGImageAlphaNoneSkipFirst : kCGImageAlphaPremultipliedFirst);
                    WebCore::attachColorSpaceToPixelBuffer(*colorSpace, pixelBuffer.get());
                    if (RefPtr videoFrame = WebCore::VideoFrameCV::create({ }, false, WebCore::VideoFrame::Rotation::None, WTF::move(pixelBuffer), WTF::move(*colorSpace), isOpaque ? WebCore::VideoFrameCV::ShouldIgnoreAlpha::Yes : WebCore::VideoFrameCV::ShouldIgnoreAlpha::No)) {
                        result = remoteVideoFrameProxyProperties(*videoFrame);
                        protect(connection->videoFrameObjectHeap())->add(reference, videoFrame.releaseNonNull());
                    }
                }
            }
        }
    }
    completionHandler(WTF::move(result));
}
#endif

void RemoteWebGPUSwiftDispatcher::compositorDestruct()
{
    unregisterReceiver(Messages::RemoteCompositorIntegration::messageReceiverName(), m_currentDestinationID);
    m_compositorIntegrations.remove(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::compositorUpdateContentsHeadroom(float headroom)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (auto* comp = m_compositorIntegrations.get(m_currentDestinationID)) {
        comp->contentsHeadroom = headroom;
        for (auto& surface : borrow(comp->renderBuffers))
            surface->setContentEDRHeadroom(headroom);
    }
#else
    UNUSED_PARAM(headroom);
#endif
}

// MARK: - XR Handlers

void RemoteWebGPUSwiftDispatcher::xrBindingDestruct()
{
    unregisterReceiver(Messages::RemoteXRBinding::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeXRBinding(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::xrBindingCreateProjectionLayer(::WebGPU::TextureFormat colorFormat, std::optional<::WebGPU::TextureFormat> depthStencilFormat, OptionSet<::WebGPU::TextureUsage> textureUsage, double, WebGPUXRProjectionLayerIdentifier identifier)
{
    if (m_sessionHolder->session.xrBindingCreateProjectionLayer(m_currentDestinationID, static_cast<uint8_t>(colorFormat), depthStencilFormat.has_value(), depthStencilFormat ? static_cast<uint8_t>(*depthStencilFormat) : 0, textureUsage.toRaw(), identifier.toUInt64()))
        registerReceiver(Messages::RemoteXRProjectionLayer::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::xrBindingGetViewSubImage(WebGPUXRProjectionLayerIdentifier projectionLayerIdentifier, WebGPUXRSubImageIdentifier identifier)
{
    if (m_sessionHolder->session.xrBindingGetViewSubImage(m_currentDestinationID, projectionLayerIdentifier.toUInt64(), identifier.toUInt64()))
        registerReceiver(Messages::RemoteXRSubImage::messageReceiverName(), identifier.toUInt64());
}

#if ENABLE(WEBXR) && HAVE(COMPOSITOR_SERVICES)
void RemoteWebGPUSwiftDispatcher::xrProjectionLayerStartFrame(uint64_t, MachSendRight&& colorBuffer, MachSendRight&& depthBuffer, MachSendRight&&, uint64_t, PlatformXR::RateMapDescription&&)
{
    RefPtr<SwiftWebGPUIOSurfaceHandle> colorHandle;
    if (colorBuffer) {
        if (RetainPtr surface = adoptCF(IOSurfaceLookupFromMachPort(colorBuffer.sendRight())))
            colorHandle = SwiftWebGPUIOSurfaceHandle::create(WTF::move(surface));
    }
    RefPtr<SwiftWebGPUIOSurfaceHandle> depthHandle;
    if (depthBuffer) {
        if (RetainPtr surface = adoptCF(IOSurfaceLookupFromMachPort(depthBuffer.sendRight())))
            depthHandle = SwiftWebGPUIOSurfaceHandle::create(WTF::move(surface));
    }
    m_sessionHolder->session.xrProjectionLayerStartFrame(m_currentDestinationID, colorHandle.get(), depthHandle.get());
}
#endif

void RemoteWebGPUSwiftDispatcher::xrProjectionLayerEndFrame() { m_sessionHolder->session.xrProjectionLayerEndFrame(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::xrProjectionLayerDestroy() { m_sessionHolder->session.xrProjectionLayerDestroy(m_currentDestinationID); }
void RemoteWebGPUSwiftDispatcher::xrProjectionLayerDestruct()
{
    unregisterReceiver(Messages::RemoteXRProjectionLayer::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeXRProjectionLayer(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::xrSubImageDestruct()
{
    unregisterReceiver(Messages::RemoteXRSubImage::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeXRSubImage(m_currentDestinationID);
}

void RemoteWebGPUSwiftDispatcher::xrSubImageGetColorTexture(WebGPUTextureIdentifier identifier)
{
    if (m_sessionHolder->session.xrSubImageGetColorTexture(m_currentDestinationID, identifier.toUInt64()))
        registerReceiver(Messages::RemoteTexture::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::xrSubImageGetDepthTexture(WebGPUTextureIdentifier identifier)
{
    if (m_sessionHolder->session.xrSubImageGetDepthTexture(m_currentDestinationID, identifier.toUInt64()))
        registerReceiver(Messages::RemoteTexture::messageReceiverName(), identifier.toUInt64());
}

void RemoteWebGPUSwiftDispatcher::xrViewDestruct()
{
    unregisterReceiver(Messages::RemoteXRView::messageReceiverName(), m_currentDestinationID);
    m_sessionHolder->session.removeXRView(m_currentDestinationID);
}

// MARK: - Unified Stream Message Dispatch

void RemoteWebGPUSwiftDispatcher::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)
{
    if (!m_sessionHolder) {
        decoder.markInvalid();
        return;
    }

    auto sharedPreferences = protect(m_gpu.get())->sharedPreferencesForWebProcess();
    auto receiverName = decoder.messageReceiverName();
    bool isXRReceiver = receiverName == Messages::RemoteXRBinding::messageReceiverName()
        || receiverName == Messages::RemoteXRProjectionLayer::messageReceiverName()
        || receiverName == Messages::RemoteXRSubImage::messageReceiverName()
        || receiverName == Messages::RemoteXRView::messageReceiverName();
    if (!sharedPreferences || (isXRReceiver ? !sharedPreferences->webXRWebGPUBindingsEnabled : !sharedPreferences->webGPUEnabled)) {
        RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled WebGPU Swift message receiver", IPC::description(decoder.messageName()));
        decoder.markInvalid();
        return;
    }

    SetForScope destinationScope(m_currentDestinationID, decoder.destinationID());
    auto messageName = decoder.messageName();

    switch (messageName) {
    // RemoteAdapter
    case Messages::RemoteAdapter::RequestDevice::name():
        IPC::handleMessageSynchronous<Messages::RemoteAdapter::RequestDevice>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::adapterRequestDevice);
        return;
    case Messages::RemoteAdapter::Destruct::name():
        IPC::handleMessage<Messages::RemoteAdapter::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::adapterDestruct);
        return;

    // RemoteDevice
    case Messages::RemoteDevice::Destroy::name():
        IPC::handleMessage<Messages::RemoteDevice::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceDestroy);
        return;
    case Messages::RemoteDevice::Destruct::name():
        IPC::handleMessage<Messages::RemoteDevice::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceDestruct);
        return;
    case Messages::RemoteDevice::CreateXRBinding::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateXRBinding>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateXRBinding);
        return;
    case Messages::RemoteDevice::CreateBuffer::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateBuffer);
        return;
    case Messages::RemoteDevice::CreateTexture::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateTexture);
        return;
    case Messages::RemoteDevice::CreateSampler::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateSampler>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateSampler);
        return;
    case Messages::RemoteDevice::CreateBindGroupLayout::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateBindGroupLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateBindGroupLayout);
        return;
    case Messages::RemoteDevice::CreatePipelineLayout::name():
        IPC::handleMessage<Messages::RemoteDevice::CreatePipelineLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreatePipelineLayout);
        return;
    case Messages::RemoteDevice::CreateBindGroup::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateBindGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateBindGroup);
        return;
    case Messages::RemoteDevice::CreateShaderModule::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateShaderModule>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateShaderModule);
        return;
    case Messages::RemoteDevice::CreateComputePipeline::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateComputePipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateComputePipeline);
        return;
    case Messages::RemoteDevice::CreateComputePipelineWithPipelineLayoutFromPipeline::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::CreateComputePipelineWithPipelineLayoutFromPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateComputePipelineWithPipelineLayoutFromPipeline);
        return;
    case Messages::RemoteDevice::CreateRenderPipeline::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateRenderPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipeline);
        return;
    case Messages::RemoteDevice::CreateRenderPipelineWithPipelineLayoutFromPipeline::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::CreateRenderPipelineWithPipelineLayoutFromPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipelineWithPipelineLayoutFromPipeline);
        return;
    case Messages::RemoteDevice::CreateComputePipelineAsync::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::CreateComputePipelineAsync>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateComputePipelineAsync);
        return;
    case Messages::RemoteDevice::CreateRenderPipelineAsync::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::CreateRenderPipelineAsync>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateRenderPipelineAsync);
        return;
    case Messages::RemoteDevice::CreateCommandEncoder::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateCommandEncoder>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateCommandEncoder);
        return;
    case Messages::RemoteDevice::CreateRenderBundleEncoder::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateRenderBundleEncoder>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateRenderBundleEncoder);
        return;
    case Messages::RemoteDevice::CreateQuerySet::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateQuerySet>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateQuerySet);
        return;
    case Messages::RemoteDevice::PushErrorScope::name():
        IPC::handleMessage<Messages::RemoteDevice::PushErrorScope>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::devicePushErrorScope);
        return;
    case Messages::RemoteDevice::PopErrorScope::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::PopErrorScope>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::devicePopErrorScope);
        return;
    case Messages::RemoteDevice::SetListensForUncapturedErrors::name():
        IPC::handleMessage<Messages::RemoteDevice::SetListensForUncapturedErrors>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceSetListensForUncapturedErrors);
        return;
    case Messages::RemoteDevice::ResolveDeviceLostPromise::name():
        IPC::handleMessageAsync<Messages::RemoteDevice::ResolveDeviceLostPromise>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceResolveDeviceLostPromise);
        return;
    case Messages::RemoteDevice::SetLabel::name():
        IPC::handleMessage<Messages::RemoteDevice::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceSetLabel);
        return;
    case Messages::RemoteDevice::PauseAllErrorReporting::name():
        IPC::handleMessage<Messages::RemoteDevice::PauseAllErrorReporting>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::devicePauseAllErrorReporting);
        return;
    case Messages::RemoteDevice::CreateInvalidBindGroup::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidBindGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBindGroup);
        return;
    case Messages::RemoteDevice::CreateInvalidBindGroupLayout::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidBindGroupLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBindGroupLayout);
        return;
    case Messages::RemoteDevice::CreateInvalidBuffer::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidBuffer);
        return;
    case Messages::RemoteDevice::CreateInvalidCommandBuffer::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidCommandBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidCommandBuffer);
        return;
    case Messages::RemoteDevice::CreateInvalidCommandEncoder::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidCommandEncoder>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidCommandEncoder);
        return;
    case Messages::RemoteDevice::CreateInvalidComputePipeline::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidComputePipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidComputePipeline);
        return;
    case Messages::RemoteDevice::CreateInvalidPipelineLayout::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidPipelineLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidPipelineLayout);
        return;
    case Messages::RemoteDevice::CreateInvalidQuerySet::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidQuerySet>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidQuerySet);
        return;
    case Messages::RemoteDevice::CreateInvalidRenderBundleEncoder::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidRenderBundleEncoder>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidRenderBundleEncoder);
        return;
    case Messages::RemoteDevice::CreateInvalidRenderPipeline::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidRenderPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidRenderPipeline);
        return;
    case Messages::RemoteDevice::CreateInvalidSampler::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidSampler>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidSampler);
        return;
    case Messages::RemoteDevice::CreateInvalidShaderModule::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidShaderModule>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidShaderModule);
        return;
    case Messages::RemoteDevice::CreateInvalidTexture::name():
        IPC::handleMessage<Messages::RemoteDevice::CreateInvalidTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceCreateInvalidTexture);
        return;
    case Messages::RemoteDevice::GenerateAValidationError::name():
        IPC::handleMessage<Messages::RemoteDevice::GenerateAValidationError>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceGenerateAValidationError);
        return;
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    case Messages::RemoteDevice::SetSharedVideoFrameSemaphore::name():
        IPC::handleMessage<Messages::RemoteDevice::SetSharedVideoFrameSemaphore>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceSetSharedVideoFrameSemaphore);
        return;
    case Messages::RemoteDevice::SetSharedVideoFrameMemory::name():
        IPC::handleMessage<Messages::RemoteDevice::SetSharedVideoFrameMemory>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceSetSharedVideoFrameMemory);
        return;
    case Messages::RemoteDevice::ImportExternalTextureFromVideoFrame::name():
        IPC::handleMessage<Messages::RemoteDevice::ImportExternalTextureFromVideoFrame>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceImportExternalTextureFromVideoFrame);
        return;
    case Messages::RemoteDevice::UpdateExternalTexture::name():
        IPC::handleMessage<Messages::RemoteDevice::UpdateExternalTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::deviceUpdateExternalTexture);
        return;
#endif

    // RemoteQueue
    case Messages::RemoteQueue::Destruct::name():
        IPC::handleMessage<Messages::RemoteQueue::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueDestruct);
        return;
    case Messages::RemoteQueue::Submit::name():
        IPC::handleMessage<Messages::RemoteQueue::Submit>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueSubmit);
        return;
    case Messages::RemoteQueue::OnSubmittedWorkDone::name():
        IPC::handleMessageAsync<Messages::RemoteQueue::OnSubmittedWorkDone>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueOnSubmittedWorkDone);
        return;
    case Messages::RemoteQueue::WriteBufferWithCopy::name():
        IPC::handleMessage<Messages::RemoteQueue::WriteBufferWithCopy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueWriteBufferWithCopy);
        return;
    case Messages::RemoteQueue::WriteBuffer::name():
        IPC::handleMessageAsync<Messages::RemoteQueue::WriteBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueWriteBuffer);
        return;
    case Messages::RemoteQueue::WriteTexture::name():
        IPC::handleMessageAsync<Messages::RemoteQueue::WriteTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueWriteTexture);
        return;
    case Messages::RemoteQueue::WriteTextureWithCopy::name():
        IPC::handleMessage<Messages::RemoteQueue::WriteTextureWithCopy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueWriteTextureWithCopy);
        return;
    case Messages::RemoteQueue::CopyExternalImageToTexture::name():
        IPC::handleMessageSynchronous<Messages::RemoteQueue::CopyExternalImageToTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueCopyExternalImageToTexture);
        return;
    case Messages::RemoteQueue::CopyExternalImageDataToTexture::name():
        IPC::handleMessage<Messages::RemoteQueue::CopyExternalImageDataToTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueCopyExternalImageDataToTexture);
        return;
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    case Messages::RemoteQueue::SetSharedVideoFrameSemaphore::name():
        IPC::handleMessage<Messages::RemoteQueue::SetSharedVideoFrameSemaphore>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueSetSharedVideoFrameSemaphore);
        return;
    case Messages::RemoteQueue::SetSharedVideoFrameMemory::name():
        IPC::handleMessage<Messages::RemoteQueue::SetSharedVideoFrameMemory>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueSetSharedVideoFrameMemory);
        return;
    case Messages::RemoteQueue::CopyExternalImageFromVideoFrameToTexture::name():
        IPC::handleMessage<Messages::RemoteQueue::CopyExternalImageFromVideoFrameToTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueCopyExternalImageFromVideoFrameToTexture);
        return;
#endif
    case Messages::RemoteQueue::SetLabel::name():
        IPC::handleMessage<Messages::RemoteQueue::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::queueSetLabel);
        return;

    // RemoteBuffer
    case Messages::RemoteBuffer::GetMappedRange::name():
        IPC::handleMessageSynchronous<Messages::RemoteBuffer::GetMappedRange>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferGetMappedRange);
        return;
    case Messages::RemoteBuffer::MapAsync::name():
        IPC::handleMessageAsync<Messages::RemoteBuffer::MapAsync>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferMapAsync);
        return;
    case Messages::RemoteBuffer::Copy::name():
        IPC::handleMessageAsync<Messages::RemoteBuffer::Copy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferCopy);
        return;
    case Messages::RemoteBuffer::CopyWithCopy::name():
        IPC::handleMessage<Messages::RemoteBuffer::CopyWithCopy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferCopyWithCopy);
        return;
    case Messages::RemoteBuffer::Unmap::name():
        IPC::handleMessage<Messages::RemoteBuffer::Unmap>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferUnmap);
        return;
    case Messages::RemoteBuffer::Destroy::name():
        IPC::handleMessage<Messages::RemoteBuffer::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferDestroy);
        return;
    case Messages::RemoteBuffer::Destruct::name():
        IPC::handleMessage<Messages::RemoteBuffer::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferDestruct);
        return;
    case Messages::RemoteBuffer::SetLabel::name():
        IPC::handleMessage<Messages::RemoteBuffer::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bufferSetLabel);
        return;

    // RemoteTexture / TextureView / ExternalTexture
    case Messages::RemoteTexture::CreateView::name():
        IPC::handleMessage<Messages::RemoteTexture::CreateView>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureCreateView);
        return;
    case Messages::RemoteTexture::CreateInvalidView::name():
        IPC::handleMessage<Messages::RemoteTexture::CreateInvalidView>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureCreateInvalidView);
        return;
    case Messages::RemoteTexture::Destroy::name():
        IPC::handleMessage<Messages::RemoteTexture::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureDestroy);
        return;
    case Messages::RemoteTexture::Undestroy::name():
        IPC::handleMessage<Messages::RemoteTexture::Undestroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureUndestroy);
        return;
    case Messages::RemoteTexture::Destruct::name():
        IPC::handleMessage<Messages::RemoteTexture::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureDestruct);
        return;
    case Messages::RemoteTexture::SetLabel::name():
        IPC::handleMessage<Messages::RemoteTexture::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureSetLabel);
        return;
    case Messages::RemoteTextureView::Destruct::name():
        IPC::handleMessage<Messages::RemoteTextureView::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureViewDestruct);
        return;
    case Messages::RemoteTextureView::SetLabel::name():
        IPC::handleMessage<Messages::RemoteTextureView::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::textureViewSetLabel);
        return;
    case Messages::RemoteExternalTexture::Destroy::name():
        IPC::handleMessage<Messages::RemoteExternalTexture::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::externalTextureDestroy);
        return;
    case Messages::RemoteExternalTexture::Undestroy::name():
        IPC::handleMessage<Messages::RemoteExternalTexture::Undestroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::externalTextureUndestroy);
        return;
    case Messages::RemoteExternalTexture::Destruct::name():
        IPC::handleMessage<Messages::RemoteExternalTexture::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::externalTextureDestruct);
        return;
    case Messages::RemoteExternalTexture::SetLabel::name():
        IPC::handleMessage<Messages::RemoteExternalTexture::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::externalTextureSetLabel);
        return;

    // RemoteSampler / QuerySet / BindGroupLayout / PipelineLayout / BindGroup / ShaderModule / Pipelines
    case Messages::RemoteSampler::Destruct::name():
        IPC::handleMessage<Messages::RemoteSampler::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::samplerDestruct);
        return;
    case Messages::RemoteSampler::SetLabel::name():
        IPC::handleMessage<Messages::RemoteSampler::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::samplerSetLabel);
        return;
    case Messages::RemoteQuerySet::Destroy::name():
        IPC::handleMessage<Messages::RemoteQuerySet::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::querySetDestroy);
        return;
    case Messages::RemoteQuerySet::Destruct::name():
        IPC::handleMessage<Messages::RemoteQuerySet::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::querySetDestruct);
        return;
    case Messages::RemoteQuerySet::SetLabel::name():
        IPC::handleMessage<Messages::RemoteQuerySet::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::querySetSetLabel);
        return;
    case Messages::RemoteBindGroupLayout::Destruct::name():
        IPC::handleMessage<Messages::RemoteBindGroupLayout::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bindGroupLayoutDestruct);
        return;
    case Messages::RemoteBindGroupLayout::SetLabel::name():
        IPC::handleMessage<Messages::RemoteBindGroupLayout::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bindGroupLayoutSetLabel);
        return;
    case Messages::RemotePipelineLayout::Destruct::name():
        IPC::handleMessage<Messages::RemotePipelineLayout::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::pipelineLayoutDestruct);
        return;
    case Messages::RemotePipelineLayout::SetLabel::name():
        IPC::handleMessage<Messages::RemotePipelineLayout::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::pipelineLayoutSetLabel);
        return;
    case Messages::RemoteBindGroup::Destruct::name():
        IPC::handleMessage<Messages::RemoteBindGroup::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bindGroupDestruct);
        return;
    case Messages::RemoteBindGroup::UpdateExternalTextures::name():
        IPC::handleMessageSynchronous<Messages::RemoteBindGroup::UpdateExternalTextures>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bindGroupUpdateExternalTextures);
        return;
    case Messages::RemoteBindGroup::SetLabel::name():
        IPC::handleMessage<Messages::RemoteBindGroup::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::bindGroupSetLabel);
        return;
    case Messages::RemoteShaderModule::CompilationInfo::name():
        IPC::handleMessageAsync<Messages::RemoteShaderModule::CompilationInfo>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::shaderModuleCompilationInfo);
        return;
    case Messages::RemoteShaderModule::Destruct::name():
        IPC::handleMessage<Messages::RemoteShaderModule::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::shaderModuleDestruct);
        return;
    case Messages::RemoteShaderModule::SetLabel::name():
        IPC::handleMessage<Messages::RemoteShaderModule::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::shaderModuleSetLabel);
        return;
    case Messages::RemoteComputePipeline::GetBindGroupLayout::name():
        IPC::handleMessage<Messages::RemoteComputePipeline::GetBindGroupLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePipelineGetBindGroupLayout);
        return;
    case Messages::RemoteComputePipeline::Destruct::name():
        IPC::handleMessage<Messages::RemoteComputePipeline::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePipelineDestruct);
        return;
    case Messages::RemoteComputePipeline::SetLabel::name():
        IPC::handleMessage<Messages::RemoteComputePipeline::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePipelineSetLabel);
        return;
    case Messages::RemoteRenderPipeline::GetBindGroupLayout::name():
        IPC::handleMessage<Messages::RemoteRenderPipeline::GetBindGroupLayout>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPipelineGetBindGroupLayout);
        return;
    case Messages::RemoteRenderPipeline::Destruct::name():
        IPC::handleMessage<Messages::RemoteRenderPipeline::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPipelineDestruct);
        return;
    case Messages::RemoteRenderPipeline::SetLabel::name():
        IPC::handleMessage<Messages::RemoteRenderPipeline::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPipelineSetLabel);
        return;

    // RemoteCommandEncoder / CommandBuffer
    case Messages::RemoteCommandEncoder::BeginRenderPass::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::BeginRenderPass>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderBeginRenderPass);
        return;
    case Messages::RemoteCommandEncoder::BeginComputePass::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::BeginComputePass>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderBeginComputePass);
        return;
    case Messages::RemoteCommandEncoder::BeginInvalidRenderPass::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::BeginInvalidRenderPass>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderBeginInvalidRenderPass);
        return;
    case Messages::RemoteCommandEncoder::BeginInvalidComputePass::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::BeginInvalidComputePass>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderBeginInvalidComputePass);
        return;
    case Messages::RemoteCommandEncoder::CopyBufferToBuffer::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::CopyBufferToBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderCopyBufferToBuffer);
        return;
    case Messages::RemoteCommandEncoder::CopyBufferToTexture::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::CopyBufferToTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderCopyBufferToTexture);
        return;
    case Messages::RemoteCommandEncoder::CopyTextureToBuffer::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::CopyTextureToBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderCopyTextureToBuffer);
        return;
    case Messages::RemoteCommandEncoder::CopyTextureToTexture::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::CopyTextureToTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderCopyTextureToTexture);
        return;
    case Messages::RemoteCommandEncoder::ClearBuffer::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::ClearBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderClearBuffer);
        return;
    case Messages::RemoteCommandEncoder::Destruct::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderDestruct);
        return;
    case Messages::RemoteCommandEncoder::PushDebugGroup::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::PushDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderPushDebugGroup);
        return;
    case Messages::RemoteCommandEncoder::PopDebugGroup::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::PopDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderPopDebugGroup);
        return;
    case Messages::RemoteCommandEncoder::InsertDebugMarker::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::InsertDebugMarker>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderInsertDebugMarker);
        return;
    case Messages::RemoteCommandEncoder::WriteTimestamp::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::WriteTimestamp>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderWriteTimestamp);
        return;
    case Messages::RemoteCommandEncoder::ResolveQuerySet::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::ResolveQuerySet>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderResolveQuerySet);
        return;
    case Messages::RemoteCommandEncoder::Finish::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::Finish>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderFinish);
        return;
    case Messages::RemoteCommandEncoder::MakeInvalid::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::MakeInvalid>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderMakeInvalid);
        return;
    case Messages::RemoteCommandEncoder::SetLabel::name():
        IPC::handleMessage<Messages::RemoteCommandEncoder::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandEncoderSetLabel);
        return;
    case Messages::RemoteCommandBuffer::Destruct::name():
        IPC::handleMessage<Messages::RemoteCommandBuffer::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandBufferDestruct);
        return;
    case Messages::RemoteCommandBuffer::SetLabel::name():
        IPC::handleMessage<Messages::RemoteCommandBuffer::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::commandBufferSetLabel);
        return;

    // RemoteComputePassEncoder
    case Messages::RemoteComputePassEncoder::Destruct::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassDestruct);
        return;
    case Messages::RemoteComputePassEncoder::SetPipeline::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::SetPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassSetPipeline);
        return;
    case Messages::RemoteComputePassEncoder::Dispatch::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::Dispatch>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassDispatch);
        return;
    case Messages::RemoteComputePassEncoder::DispatchIndirect::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::DispatchIndirect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassDispatchIndirect);
        return;
    case Messages::RemoteComputePassEncoder::End::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::End>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassEnd);
        return;
    case Messages::RemoteComputePassEncoder::SetBindGroup::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::SetBindGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassSetBindGroup);
        return;
    case Messages::RemoteComputePassEncoder::SetImmediates::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::SetImmediates>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassSetImmediates);
        return;
    case Messages::RemoteComputePassEncoder::PushDebugGroup::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::PushDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassPushDebugGroup);
        return;
    case Messages::RemoteComputePassEncoder::PopDebugGroup::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::PopDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassPopDebugGroup);
        return;
    case Messages::RemoteComputePassEncoder::InsertDebugMarker::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::InsertDebugMarker>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassInsertDebugMarker);
        return;
    case Messages::RemoteComputePassEncoder::SetLabel::name():
        IPC::handleMessage<Messages::RemoteComputePassEncoder::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::computePassSetLabel);
        return;

    // RemoteRenderPassEncoder
    case Messages::RemoteRenderPassEncoder::Destruct::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassDestruct);
        return;
    case Messages::RemoteRenderPassEncoder::SetPipeline::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetPipeline);
        return;
    case Messages::RemoteRenderPassEncoder::SetIndexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetIndexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetIndexBuffer);
        return;
    case Messages::RemoteRenderPassEncoder::SetVertexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetVertexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetVertexBuffer);
        return;
    case Messages::RemoteRenderPassEncoder::UnsetVertexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::UnsetVertexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassUnsetVertexBuffer);
        return;
    case Messages::RemoteRenderPassEncoder::Draw::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::Draw>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassDraw);
        return;
    case Messages::RemoteRenderPassEncoder::DrawIndexed::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::DrawIndexed>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassDrawIndexed);
        return;
    case Messages::RemoteRenderPassEncoder::DrawIndirect::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::DrawIndirect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassDrawIndirect);
        return;
    case Messages::RemoteRenderPassEncoder::DrawIndexedIndirect::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::DrawIndexedIndirect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassDrawIndexedIndirect);
        return;
    case Messages::RemoteRenderPassEncoder::SetBindGroup::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetBindGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetBindGroup);
        return;
    case Messages::RemoteRenderPassEncoder::SetImmediates::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetImmediates>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetImmediates);
        return;
    case Messages::RemoteRenderPassEncoder::PushDebugGroup::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::PushDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassPushDebugGroup);
        return;
    case Messages::RemoteRenderPassEncoder::PopDebugGroup::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::PopDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassPopDebugGroup);
        return;
    case Messages::RemoteRenderPassEncoder::InsertDebugMarker::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::InsertDebugMarker>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassInsertDebugMarker);
        return;
    case Messages::RemoteRenderPassEncoder::SetViewport::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetViewport>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetViewport);
        return;
    case Messages::RemoteRenderPassEncoder::SetScissorRect::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetScissorRect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetScissorRect);
        return;
    case Messages::RemoteRenderPassEncoder::SetBlendConstant::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetBlendConstant>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetBlendConstant);
        return;
    case Messages::RemoteRenderPassEncoder::SetStencilReference::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetStencilReference>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetStencilReference);
        return;
    case Messages::RemoteRenderPassEncoder::BeginOcclusionQuery::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::BeginOcclusionQuery>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassBeginOcclusionQuery);
        return;
    case Messages::RemoteRenderPassEncoder::EndOcclusionQuery::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::EndOcclusionQuery>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassEndOcclusionQuery);
        return;
    case Messages::RemoteRenderPassEncoder::ExecuteBundles::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::ExecuteBundles>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassExecuteBundles);
        return;
    case Messages::RemoteRenderPassEncoder::End::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::End>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassEnd);
        return;
    case Messages::RemoteRenderPassEncoder::MakeInvalid::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::MakeInvalid>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassMakeInvalid);
        return;
    case Messages::RemoteRenderPassEncoder::SetLabel::name():
        IPC::handleMessage<Messages::RemoteRenderPassEncoder::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderPassSetLabel);
        return;

    // RemoteRenderBundleEncoder / RenderBundle
    case Messages::RemoteRenderBundleEncoder::Destruct::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderDestruct);
        return;
    case Messages::RemoteRenderBundleEncoder::SetPipeline::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetPipeline>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetPipeline);
        return;
    case Messages::RemoteRenderBundleEncoder::SetIndexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetIndexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetIndexBuffer);
        return;
    case Messages::RemoteRenderBundleEncoder::SetVertexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetVertexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetVertexBuffer);
        return;
    case Messages::RemoteRenderBundleEncoder::UnsetVertexBuffer::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::UnsetVertexBuffer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderUnsetVertexBuffer);
        return;
    case Messages::RemoteRenderBundleEncoder::Draw::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::Draw>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderDraw);
        return;
    case Messages::RemoteRenderBundleEncoder::DrawIndexed::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::DrawIndexed>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndexed);
        return;
    case Messages::RemoteRenderBundleEncoder::DrawIndirect::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::DrawIndirect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndirect);
        return;
    case Messages::RemoteRenderBundleEncoder::DrawIndexedIndirect::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::DrawIndexedIndirect>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderDrawIndexedIndirect);
        return;
    case Messages::RemoteRenderBundleEncoder::SetBindGroup::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetBindGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetBindGroup);
        return;
    case Messages::RemoteRenderBundleEncoder::SetImmediates::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetImmediates>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetImmediates);
        return;
    case Messages::RemoteRenderBundleEncoder::PushDebugGroup::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::PushDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderPushDebugGroup);
        return;
    case Messages::RemoteRenderBundleEncoder::PopDebugGroup::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::PopDebugGroup>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderPopDebugGroup);
        return;
    case Messages::RemoteRenderBundleEncoder::InsertDebugMarker::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::InsertDebugMarker>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderInsertDebugMarker);
        return;
    case Messages::RemoteRenderBundleEncoder::Finish::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::Finish>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderFinish);
        return;
    case Messages::RemoteRenderBundleEncoder::MakeInvalid::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::MakeInvalid>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderMakeInvalid);
        return;
    case Messages::RemoteRenderBundleEncoder::SetLabel::name():
        IPC::handleMessage<Messages::RemoteRenderBundleEncoder::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleEncoderSetLabel);
        return;
    case Messages::RemoteRenderBundle::Destruct::name():
        IPC::handleMessage<Messages::RemoteRenderBundle::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleDestruct);
        return;
    case Messages::RemoteRenderBundle::SetLabel::name():
        IPC::handleMessage<Messages::RemoteRenderBundle::SetLabel>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::renderBundleSetLabel);
        return;

    // RemotePresentationContext / CompositorIntegration
    case Messages::RemotePresentationContext::Configure::name():
        IPC::handleMessage<Messages::RemotePresentationContext::Configure>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::presentationContextConfigure);
        return;
    case Messages::RemotePresentationContext::Unconfigure::name():
        IPC::handleMessage<Messages::RemotePresentationContext::Unconfigure>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::presentationContextUnconfigure);
        return;
    case Messages::RemotePresentationContext::GetCurrentTexture::name():
        IPC::handleMessage<Messages::RemotePresentationContext::GetCurrentTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::presentationContextGetCurrentTexture);
        return;
    case Messages::RemotePresentationContext::Destruct::name():
        IPC::handleMessage<Messages::RemotePresentationContext::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::presentationContextDestruct);
        return;
#if PLATFORM(COCOA)
    case Messages::RemoteCompositorIntegration::RecreateRenderBuffers::name():
        IPC::handleMessageSynchronous<Messages::RemoteCompositorIntegration::RecreateRenderBuffers>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorRecreateRenderBuffers);
        return;
    case Messages::RemoteCompositorIntegration::PrepareForDisplay::name():
        IPC::handleMessageSynchronous<Messages::RemoteCompositorIntegration::PrepareForDisplay>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorPrepareForDisplay);
        return;
#endif
    case Messages::RemoteCompositorIntegration::CopyNativeImage::name():
        IPC::handleMessage<Messages::RemoteCompositorIntegration::CopyNativeImage>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorCopyNativeImage);
        return;
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    case Messages::RemoteCompositorIntegration::CopyVideoFrame::name():
        IPC::handleMessageSynchronous<Messages::RemoteCompositorIntegration::CopyVideoFrame>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorCopyVideoFrame);
        return;
#endif
    case Messages::RemoteCompositorIntegration::Destruct::name():
        IPC::handleMessage<Messages::RemoteCompositorIntegration::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorDestruct);
        return;
    case Messages::RemoteCompositorIntegration::UpdateContentsHeadroom::name():
        IPC::handleMessage<Messages::RemoteCompositorIntegration::UpdateContentsHeadroom>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::compositorUpdateContentsHeadroom);
        return;

    // RemoteXR*
    case Messages::RemoteXRBinding::Destruct::name():
        IPC::handleMessage<Messages::RemoteXRBinding::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrBindingDestruct);
        return;
    case Messages::RemoteXRBinding::CreateProjectionLayer::name():
        IPC::handleMessage<Messages::RemoteXRBinding::CreateProjectionLayer>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrBindingCreateProjectionLayer);
        return;
    case Messages::RemoteXRBinding::GetViewSubImage::name():
        IPC::handleMessage<Messages::RemoteXRBinding::GetViewSubImage>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrBindingGetViewSubImage);
        return;
#if ENABLE(WEBXR) && HAVE(COMPOSITOR_SERVICES)
    case Messages::RemoteXRProjectionLayer::StartFrame::name():
        IPC::handleMessage<Messages::RemoteXRProjectionLayer::StartFrame>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrProjectionLayerStartFrame);
        return;
#endif
    case Messages::RemoteXRProjectionLayer::EndFrame::name():
        IPC::handleMessage<Messages::RemoteXRProjectionLayer::EndFrame>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrProjectionLayerEndFrame);
        return;
    case Messages::RemoteXRProjectionLayer::Destroy::name():
        IPC::handleMessage<Messages::RemoteXRProjectionLayer::Destroy>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrProjectionLayerDestroy);
        return;
    case Messages::RemoteXRProjectionLayer::Destruct::name():
        IPC::handleMessage<Messages::RemoteXRProjectionLayer::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrProjectionLayerDestruct);
        return;
    case Messages::RemoteXRSubImage::Destruct::name():
        IPC::handleMessage<Messages::RemoteXRSubImage::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrSubImageDestruct);
        return;
    case Messages::RemoteXRSubImage::GetColorTexture::name():
        IPC::handleMessage<Messages::RemoteXRSubImage::GetColorTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrSubImageGetColorTexture);
        return;
    case Messages::RemoteXRSubImage::GetDepthTexture::name():
        IPC::handleMessage<Messages::RemoteXRSubImage::GetDepthTexture>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrSubImageGetDepthTexture);
        return;
    case Messages::RemoteXRView::Destruct::name():
        IPC::handleMessage<Messages::RemoteXRView::Destruct>(connection, decoder, this, &RemoteWebGPUSwiftDispatcher::xrViewDestruct);
        return;

    default:
        RELEASE_LOG_ERROR(IPC, "Unhandled WebGPU Swift stream message %s (%u) to %" PRIu64, IPC::description(messageName), static_cast<unsigned>(messageName), decoder.destinationID());
        decoder.markInvalid();
        return;
    }
}

} // namespace WebKit

#undef MESSAGE_CHECK
#undef MESSAGE_CHECK_COMPLETION

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)
