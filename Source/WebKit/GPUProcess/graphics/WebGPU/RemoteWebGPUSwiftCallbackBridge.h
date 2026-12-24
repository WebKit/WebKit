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

#pragma once

#include <wtf/Platform.h>

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)

#include <cstdint>
#include <wtf/Lock.h>
#include <wtf/Ref.h>
#include <wtf/RetainPtr.h>
#include <wtf/SwiftBridging.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

#if HAVE(IOSURFACE)
#ifdef __OBJC__
#import <IOSurface/IOSurfaceObjC.h>
#endif
#include <IOSurface/IOSurfaceRef.h>
#endif

namespace WebKit {

class RemoteWebGPUSwiftDispatcher;

using SwiftWebGPUByteVector = Vector<uint8_t>;
using SwiftWebGPUUInt32Vector = Vector<uint32_t>;
using SwiftWebGPUUInt64Vector = Vector<uint64_t>;
using SwiftWebGPUInt32Vector = Vector<int32_t>;

struct SwiftWebGPULimitsData {
    uint32_t maxTextureDimension1D { 8192 };
    uint32_t maxTextureDimension2D { 8192 };
    uint32_t maxTextureDimension3D { 2048 };
    uint32_t maxTextureArrayLayers { 256 };
    uint32_t maxBindGroups { 4 };
    uint32_t maxBindGroupsPlusVertexBuffers { 24 };
    uint32_t maxBindingsPerBindGroup { 1000 };
    uint32_t maxDynamicUniformBuffersPerPipelineLayout { 8 };
    uint32_t maxDynamicStorageBuffersPerPipelineLayout { 4 };
    uint32_t maxSampledTexturesPerShaderStage { 16 };
    uint32_t maxSamplersPerShaderStage { 16 };
    uint32_t maxStorageBuffersPerShaderStage { 8 };
    uint32_t maxStorageTexturesPerShaderStage { 4 };
    uint32_t maxUniformBuffersPerShaderStage { 12 };
    uint64_t maxUniformBufferBindingSize { 65536 };
    uint64_t maxStorageBufferBindingSize { 134217728 };
    uint32_t minUniformBufferOffsetAlignment { 256 };
    uint32_t minStorageBufferOffsetAlignment { 256 };
    uint32_t maxVertexBuffers { 8 };
    uint64_t maxBufferSize { 268435456 };
    uint32_t maxVertexAttributes { 16 };
    uint32_t maxVertexBufferArrayStride { 2048 };
    uint32_t maxInterStageShaderVariables { 16 };
    uint32_t maxColorAttachments { 8 };
    uint32_t maxColorAttachmentBytesPerSample { 32 };
    uint32_t maxComputeWorkgroupStorageSize { 16384 };
    uint32_t maxComputeInvocationsPerWorkgroup { 256 };
    uint32_t maxComputeWorkgroupSizeX { 256 };
    uint32_t maxComputeWorkgroupSizeY { 256 };
    uint32_t maxComputeWorkgroupSizeZ { 64 };
    uint32_t maxComputeWorkgroupsPerDimension { 65535 };
    uint32_t maxStorageBuffersInFragmentStage { 8 };
    uint32_t maxStorageTexturesInFragmentStage { 4 };
    uint32_t maxStorageBuffersInVertexStage { 8 };
    uint32_t maxStorageTexturesInVertexStage { 4 };
    uint32_t maxImmediateSize { 64 };
};

struct SwiftWebGPUCompilationMessageData {
    String message;
    uint8_t typeRaw { 0 };
    uint64_t lineNum { 0 };
    uint64_t linePos { 0 };
    uint64_t offset { 0 };
    uint64_t length { 0 };
};

using SwiftWebGPUCompilationMessageVector = Vector<SwiftWebGPUCompilationMessageData>;

struct SwiftWebGPUExistsAndValidData {
    bool exists { false };
    bool valid { false };
};

struct SwiftWebGPUMappedRangeResultData {
    bool ok { false };
    SwiftWebGPUByteVector bytes;
};

struct SwiftWebGPUShaderHintInput {
    String entryPoint;
    uint64_t pipelineLayoutIdentifier { 0 };
};
using SwiftWebGPUShaderHintVector = Vector<SwiftWebGPUShaderHintInput>;

struct SwiftWebGPUBindGroupLayoutEntryInput {
    uint32_t binding { 0 };
    uint8_t visibilityRaw { 0 };
    uint8_t bindingKind { 255 };
    uint8_t bufferTypeRaw { 0 };
    bool hasDynamicOffset { false };
    uint64_t minBindingSize { 0 };
    uint8_t samplerTypeRaw { 0 };
    uint8_t textureSampleTypeRaw { 0 };
    uint8_t viewDimensionRaw { 0 };
    bool multisampled { false };
    uint8_t storageAccessRaw { 0 };
    uint8_t storageFormatRaw { 0 };
};
using SwiftWebGPUBindGroupLayoutEntryVector = Vector<SwiftWebGPUBindGroupLayoutEntryInput>;

struct SwiftWebGPUBindGroupEntryInput {
    uint32_t binding { 0 };
    uint8_t resourceKind { 0 };
    uint64_t resourceIdentifier { 0 };
    uint64_t bufferOffset { 0 };
    bool hasBufferSize { false };
    uint64_t bufferSize { 0 };
};
using SwiftWebGPUBindGroupEntryVector = Vector<SwiftWebGPUBindGroupEntryInput>;

struct SwiftWebGPUConstantEntryInput {
    String key;
    double value { 0 };
};
using SwiftWebGPUConstantEntryVector = Vector<SwiftWebGPUConstantEntryInput>;

struct SwiftWebGPUVertexAttributeInput {
    uint8_t formatRaw { 0 };
    uint64_t offset { 0 };
    uint32_t shaderLocation { 0 };
};
using SwiftWebGPUVertexAttributeVector = Vector<SwiftWebGPUVertexAttributeInput>;

struct SwiftWebGPUVertexBufferLayoutInput {
    bool present { false };
    uint64_t arrayStride { 0 };
    uint8_t stepModeRaw { 0 };
    SwiftWebGPUVertexAttributeVector attributes;
};
using SwiftWebGPUVertexBufferLayoutVector = Vector<SwiftWebGPUVertexBufferLayoutInput>;

struct SwiftWebGPUColorTargetInput {
    bool present { false };
    uint8_t formatRaw { 0 };
    uint8_t writeMaskRaw { 0 };
    bool hasBlend { false };
    uint8_t colorOpRaw { 0 };
    uint8_t colorSrcRaw { 0 };
    uint8_t colorDstRaw { 0 };
    uint8_t alphaOpRaw { 0 };
    uint8_t alphaSrcRaw { 0 };
    uint8_t alphaDstRaw { 0 };
};
using SwiftWebGPUColorTargetVector = Vector<SwiftWebGPUColorTargetInput>;

struct SwiftWebGPUDepthStencilInput {
    bool present { false };
    uint8_t formatRaw { 0 };
    bool hasDepthWriteEnabled { false };
    bool depthWriteEnabled { false };
    bool hasDepthCompare { false };
    uint8_t depthCompareRaw { 0 };
    uint8_t stencilFrontCompareRaw { 0 };
    uint8_t stencilFrontFailOpRaw { 0 };
    uint8_t stencilFrontDepthFailOpRaw { 0 };
    uint8_t stencilFrontPassOpRaw { 0 };
    uint8_t stencilBackCompareRaw { 0 };
    uint8_t stencilBackFailOpRaw { 0 };
    uint8_t stencilBackDepthFailOpRaw { 0 };
    uint8_t stencilBackPassOpRaw { 0 };
    uint32_t stencilReadMask { 0xFFFFFFFFu };
    uint32_t stencilWriteMask { 0xFFFFFFFFu };
    int32_t depthBias { 0 };
    float depthBiasSlopeScale { 0 };
    float depthBiasClamp { 0 };
};

struct SwiftWebGPURenderPassColorAttachmentInput {
    bool present { false };
    bool viewIsTexture { false };
    uint64_t viewIdentifier { 0 };
    bool hasDepthSlice { false };
    uint32_t depthSlice { 0 };
    bool hasResolveTarget { false };
    bool resolveIsTexture { false };
    uint64_t resolveIdentifier { 0 };
    double clearR { 0 };
    double clearG { 0 };
    double clearB { 0 };
    double clearA { 0 };
    uint8_t loadOpRaw { 0 };
    uint8_t storeOpRaw { 0 };
};
using SwiftWebGPURenderPassColorAttachmentVector = Vector<SwiftWebGPURenderPassColorAttachmentInput>;

struct SwiftWebGPURenderPassDepthStencilAttachmentInput {
    bool present { false };
    bool viewIsTexture { false };
    uint64_t viewIdentifier { 0 };
    float depthClearValue { 0 };
    bool hasDepthLoadOp { false };
    uint8_t depthLoadOpRaw { 0 };
    bool hasDepthStoreOp { false };
    uint8_t depthStoreOpRaw { 0 };
    bool depthReadOnly { false };
    uint32_t stencilClearValue { 0 };
    bool hasStencilLoadOp { false };
    uint8_t stencilLoadOpRaw { 0 };
    bool hasStencilStoreOp { false };
    uint8_t stencilStoreOpRaw { 0 };
    bool stencilReadOnly { false };
};

struct SwiftWebGPURenderPipelineInput {
    String label;
    bool hasLayout { false };
    uint64_t layoutIdentifier { 0 };
    uint64_t vertexModuleIdentifier { 0 };
    bool hasVertexEntryPoint { false };
    String vertexEntryPoint;
    SwiftWebGPUConstantEntryVector vertexConstants;
    SwiftWebGPUVertexBufferLayoutVector vertexBuffers;
    uint8_t topologyRaw { 0 };
    bool hasStripIndexFormat { false };
    uint8_t stripIndexFormatRaw { 0 };
    uint8_t frontFaceRaw { 0 };
    uint8_t cullModeRaw { 0 };
    bool unclippedDepth { false };
    SwiftWebGPUDepthStencilInput depthStencil;
    uint32_t sampleCount { 1 };
    uint32_t sampleMask { 0xFFFFFFFFu };
    bool alphaToCoverageEnabled { false };
    bool hasFragment { false };
    uint64_t fragmentModuleIdentifier { 0 };
    bool hasFragmentEntryPoint { false };
    String fragmentEntryPoint;
    SwiftWebGPUConstantEntryVector fragmentConstants;
    SwiftWebGPUColorTargetVector colorTargets;
};

struct SwiftWebGPUComputePipelineInput {
    String label;
    bool hasLayout { false };
    uint64_t layoutIdentifier { 0 };
    uint64_t moduleIdentifier { 0 };
    bool hasEntryPoint { false };
    String entryPoint;
    SwiftWebGPUConstantEntryVector constants;
};

struct SwiftWebGPUTextureInput {
    String label;
    uint8_t usageRaw { 0 };
    uint8_t dimensionRaw { 0 };
    uint32_t width { 0 };
    uint32_t height { 0 };
    uint32_t depthOrArrayLayers { 1 };
    uint8_t formatRaw { 0 };
    uint32_t mipLevelCount { 1 };
    uint32_t sampleCount { 1 };
    SwiftWebGPUByteVector viewFormatRaws;
};

struct SwiftWebGPUTextureViewInput {
    bool hasDescriptor { false };
    String label;
    bool hasFormat { false };
    uint8_t formatRaw { 0 };
    bool hasDimension { false };
    uint8_t dimensionRaw { 0 };
    uint32_t baseMipLevel { 0 };
    bool hasMipLevelCount { false };
    uint32_t mipLevelCount { 0 };
    uint32_t baseArrayLayer { 0 };
    bool hasArrayLayerCount { false };
    uint32_t arrayLayerCount { 0 };
    uint8_t aspectRaw { 0 };
    uint8_t usageRaw { 0 };
    uint8_t swizzleR { 2 };
    uint8_t swizzleG { 3 };
    uint8_t swizzleB { 4 };
    uint8_t swizzleA { 5 };
};

struct SwiftWebGPUSamplerInput {
    String label;
    uint8_t addressModeURaw { 0 };
    uint8_t addressModeVRaw { 0 };
    uint8_t addressModeWRaw { 0 };
    uint8_t magFilterRaw { 0 };
    uint8_t minFilterRaw { 0 };
    uint8_t mipmapFilterRaw { 0 };
    float lodMinClamp { 0 };
    float lodMaxClamp { 32 };
    bool hasCompare { false };
    uint8_t compareRaw { 0 };
    uint16_t maxAnisotropy { 1 };
};

struct SwiftWebGPURenderPassInput {
    String label;
    SwiftWebGPURenderPassColorAttachmentVector colorAttachments;
    SwiftWebGPURenderPassDepthStencilAttachmentInput depthStencilAttachment;
    bool hasOcclusionQuerySet { false };
    uint64_t occlusionQuerySetIdentifier { 0 };
    bool hasTimestampWrites { false };
    uint64_t timestampQuerySetIdentifier { 0 };
    bool hasBeginningTimestampIndex { false };
    uint32_t beginningTimestampIndex { 0 };
    bool hasEndTimestampIndex { false };
    uint32_t endTimestampIndex { 0 };
    uint64_t maxDrawCount { 50000000 };
};

struct SwiftWebGPUImageCopyBufferInput {
    uint64_t bufferIdentifier { 0 };
    uint64_t offset { 0 };
    bool hasBytesPerRow { false };
    uint32_t bytesPerRow { 0 };
    bool hasRowsPerImage { false };
    uint32_t rowsPerImage { 0 };
};

struct SwiftWebGPUImageCopyTextureInput {
    uint64_t textureIdentifier { 0 };
    uint32_t mipLevel { 0 };
    uint32_t originX { 0 };
    uint32_t originY { 0 };
    uint32_t originZ { 0 };
    uint8_t aspectRaw { 0 };
};

#if HAVE(IOSURFACE)
class SwiftWebGPUIOSurfaceHandle final : public ThreadSafeRefCounted<SwiftWebGPUIOSurfaceHandle> {
public:
    static Ref<SwiftWebGPUIOSurfaceHandle> create(RetainPtr<IOSurfaceRef>&& surface)
    {
        return adoptRef(*new SwiftWebGPUIOSurfaceHandle(WTF::move(surface)));
    }

#ifdef __OBJC__
    ::IOSurface * _Nullable objcSurface() const { return (__bridge ::IOSurface *)m_surface.get(); }
#endif

private:
    explicit SwiftWebGPUIOSurfaceHandle(RetainPtr<IOSurfaceRef>&& surface)
        : m_surface(WTF::move(surface))
    {
    }

    RetainPtr<IOSurfaceRef> m_surface;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(.swiftRef, .deref);
#endif

class RemoteWebGPUSwiftCallbackBridge final : public ThreadSafeRefCounted<RemoteWebGPUSwiftCallbackBridge> {
public:
    static Ref<RemoteWebGPUSwiftCallbackBridge> create(RemoteWebGPUSwiftDispatcher&);
    ~RemoteWebGPUSwiftCallbackBridge();

    void detach();

    void scheduleWork(uint64_t workItemID) const;
    void completeRequestAdapter(uint64_t callbackID, bool found, const String& name, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData&, bool isFallback, uint32_t subgroupMinSize, uint32_t subgroupMaxSize, bool hasUnifiedMemory) const;
    void completeRequestDevice(uint64_t callbackID, bool success, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData&, const String& error) const;
    void completeMapAsync(uint64_t callbackID, bool success, bool hasInlineData, const SwiftWebGPUByteVector& inlineData) const;
    void completePopErrorScope(uint64_t callbackID, bool success, bool hasError, uint8_t errorTypeRaw, const String& message) const;
    void didGenerateUncapturedError(uint64_t deviceIdentifier, uint8_t errorTypeRaw, const String& message) const;
    void completeDeviceLost(uint64_t callbackID, uint8_t reasonRaw, bool isLost) const;
    void completeSubmittedWorkDone(uint64_t callbackID, bool success) const;
    void completeCompilationInfo(uint64_t callbackID, const SwiftWebGPUCompilationMessageVector&) const;
    void completeCreatePipelineAsync(uint64_t callbackID, bool success, const String& error) const;
    void completeWaitForSubmittedWork(uint64_t callbackID) const;

private:
    explicit RemoteWebGPUSwiftCallbackBridge(RemoteWebGPUSwiftDispatcher&);

    mutable Lock m_lock;
    RemoteWebGPUSwiftDispatcher* m_dispatcher WTF_GUARDED_BY_LOCK(m_lock) { nullptr };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(.swiftRef, .deref);

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)
