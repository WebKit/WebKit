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

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)

#include "RemoteGPURequestAdapterResponse.h"
#include "RemoteNativeImageIdentifier.h"
#include "RemoteVideoFrameIdentifier.h"
#include "RemoteWebGPUSwiftCallbackBridge.h"
#include "SharedPreferencesForWebProcess.h"
#include "SharedVideoFrame.h"
#include "StreamMessageReceiver.h"
#include "WebGPUIdentifier.h"
#include "WebGPURequestAdapterOptions.h"
#include "WebGPUSupportedLimits.h"
#include <WebCore/AlphaPremultiplication.h>
#include <WebCore/ColorSpace.h>
#include <WebCore/IOSurface.h>
#include <WebCore/IntSize.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/PlatformXR.h>
#include <WebCore/WebGPUCppAPI.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/MachSendRight.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Ref.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/UniqueRef.h>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
#include "RemoteVideoFrameProxyProperties.h"
#endif

namespace IPC {
class Decoder;
class Semaphore;
class StreamServerConnection;
enum class ReceiverName : uint8_t;
}

namespace WebCore {
class SharedMemoryHandle;
}

namespace WebKit {

class GPUConnectionToWebProcess;
class RemoteGPU;
class RemoteWebGPUSwiftSession;

namespace WebGPU {
struct BindGroupDescriptor;
struct BindGroupLayoutDescriptor;
struct CanvasConfiguration;
struct ComputePassDescriptor;
struct ComputePipelineDescriptor;
struct DeviceDescriptor;
struct ExternalTextureDescriptor;
struct ImageCopyBuffer;
struct ImageCopyExternalImage;
struct ImageCopyExternalImageData;
struct ImageCopyExternalImageVideoSource;
struct ImageCopyTexture;
struct ImageCopyTextureTagged;
struct PipelineLayoutDescriptor;
struct PresentationContextDescriptor;
struct RenderBundleEncoderDescriptor;
struct RenderPassDescriptor;
struct RenderPipelineDescriptor;
struct ShaderModuleDescriptor;
struct TextureDescriptor;
}

class RemoteWebGPUSwiftDispatcher final : public IPC::StreamMessageReceiver {
    WTF_MAKE_TZONE_ALLOCATED(RemoteWebGPUSwiftDispatcher);
public:
    static Ref<RemoteWebGPUSwiftDispatcher> create(RemoteGPU&, Ref<IPC::StreamServerConnection>&&);
    ~RemoteWebGPUSwiftDispatcher();

    void uninitialize();

    void requestAdapter(const WebGPU::RequestAdapterOptions&, WebGPUAdapterIdentifier, CompletionHandler<void(std::optional<RemoteGPURequestAdapterResponse>&&)>&&);
    void createPresentationContext(const WebGPU::PresentationContextDescriptor&, WebGPUPresentationContextIdentifier);
    void createCompositorIntegration(WebGPUCompositorIntegrationIdentifier);
    void isValid(WebGPUIdentifier, CompletionHandler<void(bool, bool)>&&);

    // Invoked by RemoteWebGPUSwiftCallbackBridge.
    void scheduleWorkFromSwift(uint64_t workItemID);
    void completeRequestAdapter(uint64_t callbackID, bool found, const String& name, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData&, bool isFallback, uint32_t subgroupMinSize, uint32_t subgroupMaxSize, bool hasUnifiedMemory);
    void completeRequestDevice(uint64_t callbackID, bool success, const SwiftWebGPUByteVector& featureRaws, const SwiftWebGPULimitsData&, const String& error);
    void completeMapAsync(uint64_t callbackID, bool success, bool hasInlineData, const SwiftWebGPUByteVector& inlineData);
    void completePopErrorScope(uint64_t callbackID, bool success, bool hasError, uint8_t errorTypeRaw, const String& message);
    void didGenerateUncapturedError(uint64_t deviceIdentifier, uint8_t errorTypeRaw, const String& message);
    void completeDeviceLost(uint64_t callbackID, uint8_t reasonRaw, bool isLost);
    void completeSubmittedWorkDone(uint64_t callbackID, bool success);
    void completeCompilationInfo(uint64_t callbackID, const SwiftWebGPUCompilationMessageVector&);
    void completeCreatePipelineAsync(uint64_t callbackID, bool success, const String& error);
    void completeWaitForSubmittedWork(uint64_t callbackID);

private:
    struct CompositorIntegrationState;
    struct UncapturedErrorRateState {
        MonotonicTime windowStart { MonotonicTime::now() };
        unsigned countInWindow { 0 };
        bool didLogDropped { false };
    };

    RemoteWebGPUSwiftDispatcher(RemoteGPU&, Ref<IPC::StreamServerConnection>&&);

    void didReceiveStreamMessage(IPC::StreamServerConnection&, IPC::Decoder&) final;

    void registerReceiver(IPC::ReceiverName, uint64_t identifier);
    void unregisterReceiver(IPC::ReceiverName, uint64_t identifier);
    uint64_t nextCallbackID() { return ++m_nextCallbackID; }

    // Adapter
    void adapterRequestDevice(const WebGPU::DeviceDescriptor&, WebGPUDeviceIdentifier, WebGPUQueueIdentifier, CompletionHandler<void(Vector<::WebGPU::FeatureName>&&, WebGPU::SupportedLimits&&, String&&)>&&);
    void adapterDestruct();

    // Device
    void deviceDestroy();
    void deviceDestruct();
    void deviceCreateXRBinding(WebGPUXRBindingIdentifier);
    void deviceCreateBuffer(const ::WebGPU::BufferDescriptor&, WebGPUBufferIdentifier);
    void deviceCreateTexture(const WebGPU::TextureDescriptor&, WebGPUTextureIdentifier);
    void deviceCreateSampler(const ::WebGPU::SamplerDescriptor&, WebGPUSamplerIdentifier);
    void deviceCreateBindGroupLayout(const WebGPU::BindGroupLayoutDescriptor&, WebGPUBindGroupLayoutIdentifier);
    void deviceCreatePipelineLayout(const WebGPU::PipelineLayoutDescriptor&, WebGPUPipelineLayoutIdentifier);
    void deviceCreateBindGroup(const WebGPU::BindGroupDescriptor&, WebGPUBindGroupIdentifier);
    void deviceCreateShaderModule(const WebGPU::ShaderModuleDescriptor&, WebGPUShaderModuleIdentifier);
    void deviceCreateComputePipeline(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier);
    void deviceCreateComputePipelineWithPipelineLayoutFromPipeline(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier, WebGPUComputePipelineIdentifier, CompletionHandler<void(bool)>&&);
    void deviceCreateRenderPipeline(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier);
    void deviceCreateRenderPipelineWithPipelineLayoutFromPipeline(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier, WebGPURenderPipelineIdentifier, CompletionHandler<void(bool)>&&);
    void deviceCreateComputePipelineAsync(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier, CompletionHandler<void(bool, String&&)>&&);
    void deviceCreateRenderPipelineAsync(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier, CompletionHandler<void(bool, String&&)>&&);
    void deviceCreateCommandEncoder(const std::optional<::WebGPU::CommandEncoderDescriptor>&, WebGPUCommandEncoderIdentifier);
    void deviceCreateRenderBundleEncoder(const WebGPU::RenderBundleEncoderDescriptor&, WebGPURenderBundleEncoderIdentifier);
    void deviceCreateQuerySet(const ::WebGPU::QuerySetDescriptor&, WebGPUQuerySetIdentifier);
    void devicePushErrorScope(::WebGPU::ErrorFilter);
    void devicePopErrorScope(CompletionHandler<void(bool, std::optional<::WebGPU::Error>&&)>&&);
    void deviceSetListensForUncapturedErrors(bool);
    void deviceResolveDeviceLostPromise(CompletionHandler<void(::WebGPU::DeviceLostReason, bool)>&&);
    void deviceSetLabel(String&&);
    void devicePauseAllErrorReporting(bool);
    void deviceCreateInvalidBindGroup(WebGPUBindGroupIdentifier);
    void deviceCreateInvalidBindGroupLayout(WebGPUBindGroupLayoutIdentifier);
    void deviceCreateInvalidBuffer(WebGPUBufferIdentifier);
    void deviceCreateInvalidCommandBuffer(WebGPUCommandBufferIdentifier);
    void deviceCreateInvalidCommandEncoder(WebGPUCommandEncoderIdentifier);
    void deviceCreateInvalidComputePipeline(WebGPUComputePipelineIdentifier);
    void deviceCreateInvalidPipelineLayout(WebGPUPipelineLayoutIdentifier);
    void deviceCreateInvalidQuerySet(WebGPUQuerySetIdentifier);
    void deviceCreateInvalidRenderBundleEncoder(String&&, WebGPURenderBundleEncoderIdentifier);
    void deviceCreateInvalidRenderPipeline(WebGPURenderPipelineIdentifier);
    void deviceCreateInvalidSampler(WebGPUSamplerIdentifier);
    void deviceCreateInvalidShaderModule(WebGPUShaderModuleIdentifier);
    void deviceCreateInvalidTexture(WebGPUTextureIdentifier);
    void deviceGenerateAValidationError(String&&);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    void deviceSetSharedVideoFrameSemaphore(IPC::Semaphore&&);
    void deviceSetSharedVideoFrameMemory(WebCore::SharedMemoryHandle&&);
    void deviceImportExternalTextureFromVideoFrame(const WebGPU::ExternalTextureDescriptor&, WebGPUExternalTextureIdentifier);
    void deviceUpdateExternalTexture(WebGPUExternalTextureIdentifier, const WebCore::MediaPlayerIdentifier&);
#endif

    // Queue
    void queueDestruct();
    void queueSubmit(Vector<WebGPUCommandBufferIdentifier>&&);
    void queueOnSubmittedWorkDone(CompletionHandler<void(bool)>&&);
    void queueWriteBufferWithCopy(WebGPUBufferIdentifier, uint64_t bufferOffset, Vector<uint8_t>&&);
    void queueWriteBuffer(WebGPUBufferIdentifier, uint64_t bufferOffset, std::optional<WebCore::SharedMemoryHandle>&&, CompletionHandler<void(bool)>&&);
    void queueWriteTexture(const WebGPU::ImageCopyTexture&, std::optional<WebCore::SharedMemoryHandle>&&, const ::WebGPU::TexelCopyBufferLayout&, const ::WebGPU::Extent3D&, CompletionHandler<void(bool)>&&);
    void queueWriteTextureWithCopy(const WebGPU::ImageCopyTexture&, Vector<uint8_t>&&, const ::WebGPU::TexelCopyBufferLayout&, const ::WebGPU::Extent3D&);
    void queueCopyExternalImageToTexture(const WebGPU::ImageCopyExternalImage&, const WebGPU::ImageCopyTextureTagged&, const ::WebGPU::Extent3D&, CompletionHandler<void()>&&);
    void queueCopyExternalImageDataToTexture(const WebGPU::ImageCopyExternalImageData&, Vector<uint32_t>&&, const WebGPU::ImageCopyTextureTagged&, const ::WebGPU::Extent3D&);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    void queueSetSharedVideoFrameSemaphore(IPC::Semaphore&&);
    void queueSetSharedVideoFrameMemory(WebCore::SharedMemoryHandle&&);
    void queueCopyExternalImageFromVideoFrameToTexture(WebGPU::ImageCopyExternalImageVideoSource&&, const WebGPU::ImageCopyTextureTagged&, const ::WebGPU::Extent3D&);
#endif
    void queueSetLabel(String&&);

    // Buffer
    void bufferGetMappedRange(uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);
    void bufferMapAsync(OptionSet<::WebGPU::MapMode>, uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(bool, std::optional<Vector<uint8_t>>&&)>&&);
    void bufferCopy(std::optional<WebCore::SharedMemoryHandle>&&, uint64_t offset, CompletionHandler<void(bool)>&&);
    void bufferCopyWithCopy(Vector<uint8_t>&&, uint64_t offset);
    void bufferUnmap();
    void bufferDestroy();
    void bufferDestruct();
    void bufferSetLabel(String&&);

    // Texture / TextureView / ExternalTexture
    void textureCreateView(const std::optional<::WebGPU::TextureViewDescriptor>&, WebGPUTextureViewIdentifier);
    void textureCreateInvalidView(WebGPUTextureViewIdentifier);
    void textureDestroy();
    void textureUndestroy();
    void textureDestruct();
    void textureSetLabel(String&&);
    void textureViewDestruct();
    void textureViewSetLabel(String&&);
    void externalTextureDestroy();
    void externalTextureUndestroy();
    void externalTextureDestruct();
    void externalTextureSetLabel(String&&);

    // Sampler / QuerySet / BindGroupLayout / PipelineLayout / BindGroup / ShaderModule / Pipelines
    void samplerDestruct();
    void samplerSetLabel(String&&);
    void querySetDestroy();
    void querySetDestruct();
    void querySetSetLabel(String&&);
    void bindGroupLayoutDestruct();
    void bindGroupLayoutSetLabel(String&&);
    void pipelineLayoutDestruct();
    void pipelineLayoutSetLabel(String&&);
    void bindGroupDestruct();
    void bindGroupUpdateExternalTextures(WebGPUExternalTextureIdentifier, CompletionHandler<void(bool)>&&);
    void bindGroupSetLabel(String&&);
    void shaderModuleCompilationInfo(CompletionHandler<void(Vector<::WebGPU::CompilationMessage>&&)>&&);
    void shaderModuleDestruct();
    void shaderModuleSetLabel(String&&);
    void computePipelineGetBindGroupLayout(uint32_t index, WebGPUBindGroupLayoutIdentifier);
    void computePipelineDestruct();
    void computePipelineSetLabel(String&&);
    void renderPipelineGetBindGroupLayout(uint32_t index, WebGPUBindGroupLayoutIdentifier);
    void renderPipelineDestruct();
    void renderPipelineSetLabel(String&&);

    // CommandEncoder / CommandBuffer
    void commandEncoderBeginRenderPass(const WebGPU::RenderPassDescriptor&, WebGPURenderPassEncoderIdentifier);
    void commandEncoderBeginComputePass(const std::optional<WebGPU::ComputePassDescriptor>&, WebGPUComputePassEncoderIdentifier);
    void commandEncoderBeginInvalidRenderPass(String&&, WebGPURenderPassEncoderIdentifier);
    void commandEncoderBeginInvalidComputePass(String&&, WebGPUComputePassEncoderIdentifier);
    void commandEncoderCopyBufferToBuffer(WebGPUBufferIdentifier, uint64_t, WebGPUBufferIdentifier, uint64_t, uint64_t);
    void commandEncoderCopyBufferToTexture(const WebGPU::ImageCopyBuffer&, const WebGPU::ImageCopyTexture&, const ::WebGPU::Extent3D&);
    void commandEncoderCopyTextureToBuffer(const WebGPU::ImageCopyTexture&, const WebGPU::ImageCopyBuffer&, const ::WebGPU::Extent3D&);
    void commandEncoderCopyTextureToTexture(const WebGPU::ImageCopyTexture&, const WebGPU::ImageCopyTexture&, const ::WebGPU::Extent3D&);
    void commandEncoderClearBuffer(WebGPUBufferIdentifier, uint64_t, std::optional<uint64_t>);
    void commandEncoderDestruct();
    void commandEncoderPushDebugGroup(String&&);
    void commandEncoderPopDebugGroup();
    void commandEncoderInsertDebugMarker(String&&);
    void commandEncoderWriteTimestamp(WebGPUQuerySetIdentifier, uint32_t);
    void commandEncoderResolveQuerySet(WebGPUQuerySetIdentifier, uint32_t, uint32_t, WebGPUBufferIdentifier, uint64_t);
    void commandEncoderFinish(const ::WebGPU::CommandBufferDescriptor&, WebGPUCommandBufferIdentifier);
    void commandEncoderMakeInvalid(String&&);
    void commandEncoderSetLabel(String&&);
    void commandBufferDestruct();
    void commandBufferSetLabel(String&&);

    // ComputePassEncoder
    void computePassDestruct();
    void computePassSetPipeline(WebGPUComputePipelineIdentifier);
    void computePassDispatch(uint32_t, uint32_t, uint32_t);
    void computePassDispatchIndirect(WebGPUBufferIdentifier, uint64_t);
    void computePassEnd();
    void computePassSetBindGroup(uint32_t, std::optional<WebGPUBindGroupIdentifier>, std::optional<Vector<uint32_t>>&&);
    void computePassSetImmediates(uint32_t, Vector<uint32_t>&&);
    void computePassPushDebugGroup(String&&);
    void computePassPopDebugGroup();
    void computePassInsertDebugMarker(String&&);
    void computePassSetLabel(String&&);

    // RenderPassEncoder
    void renderPassDestruct();
    void renderPassSetPipeline(WebGPURenderPipelineIdentifier);
    void renderPassSetIndexBuffer(WebGPUBufferIdentifier, ::WebGPU::IndexFormat, uint64_t, std::optional<uint64_t>);
    void renderPassSetVertexBuffer(uint32_t, WebGPUBufferIdentifier, uint64_t, std::optional<uint64_t>);
    void renderPassUnsetVertexBuffer(uint32_t, uint64_t, std::optional<uint64_t>);
    void renderPassDraw(uint32_t, uint32_t, uint32_t, uint32_t);
    void renderPassDrawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t);
    void renderPassDrawIndirect(WebGPUBufferIdentifier, uint64_t);
    void renderPassDrawIndexedIndirect(WebGPUBufferIdentifier, uint64_t);
    void renderPassSetBindGroup(uint32_t, std::optional<WebGPUBindGroupIdentifier>, std::optional<Vector<uint32_t>>&&);
    void renderPassSetImmediates(uint32_t, Vector<uint32_t>&&);
    void renderPassPushDebugGroup(String&&);
    void renderPassPopDebugGroup();
    void renderPassInsertDebugMarker(String&&);
    void renderPassSetViewport(float, float, float, float, float, float);
    void renderPassSetScissorRect(uint32_t, uint32_t, uint32_t, uint32_t);
    void renderPassSetBlendConstant(::WebGPU::Color);
    void renderPassSetStencilReference(uint32_t);
    void renderPassBeginOcclusionQuery(uint32_t);
    void renderPassEndOcclusionQuery();
    void renderPassExecuteBundles(Vector<WebGPURenderBundleIdentifier>&&);
    void renderPassEnd();
    void renderPassMakeInvalid(String&&);
    void renderPassSetLabel(String&&);

    // RenderBundleEncoder / RenderBundle
    void renderBundleEncoderDestruct();
    void renderBundleEncoderSetPipeline(WebGPURenderPipelineIdentifier);
    void renderBundleEncoderSetIndexBuffer(WebGPUBufferIdentifier, ::WebGPU::IndexFormat, uint64_t, std::optional<uint64_t>);
    void renderBundleEncoderSetVertexBuffer(uint32_t, WebGPUBufferIdentifier, uint64_t, std::optional<uint64_t>);
    void renderBundleEncoderUnsetVertexBuffer(uint32_t, uint64_t, std::optional<uint64_t>);
    void renderBundleEncoderDraw(uint32_t, uint32_t, uint32_t, uint32_t);
    void renderBundleEncoderDrawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t);
    void renderBundleEncoderDrawIndirect(WebGPUBufferIdentifier, uint64_t);
    void renderBundleEncoderDrawIndexedIndirect(WebGPUBufferIdentifier, uint64_t);
    void renderBundleEncoderSetBindGroup(uint32_t, std::optional<WebGPUBindGroupIdentifier>, std::optional<Vector<uint32_t>>&&);
    void renderBundleEncoderSetImmediates(uint32_t, Vector<uint32_t>&&);
    void renderBundleEncoderPushDebugGroup(String&&);
    void renderBundleEncoderPopDebugGroup();
    void renderBundleEncoderInsertDebugMarker(String&&);
    void renderBundleEncoderFinish(const ::WebGPU::RenderBundleDescriptor&, WebGPURenderBundleIdentifier);
    void renderBundleEncoderMakeInvalid(String&&);
    void renderBundleEncoderSetLabel(String&&);
    void renderBundleDestruct();
    void renderBundleSetLabel(String&&);

    // PresentationContext / CompositorIntegration
    void presentationContextConfigure(const WebGPU::CanvasConfiguration&);
    void presentationContextUnconfigure();
    void presentationContextGetCurrentTexture(WebGPUTextureIdentifier, uint32_t frameIndex);
    void presentationContextDestruct();
#if PLATFORM(COCOA)
    void compositorRecreateRenderBuffers(int width, int height, WebCore::ColorSpace&&, WebCore::AlphaPremultiplication, ::WebGPU::TextureFormat, WebGPUDeviceIdentifier, CompletionHandler<void(uint32_t)>&&);
    void compositorPrepareForDisplay(uint32_t frameIndex, CompletionHandler<void(Seconds, Seconds, MachSendRight&&, std::optional<uint32_t>)>&&);
#endif
    void compositorCopyNativeImage(uint32_t bufferIndex, RemoteNativeImageReference);
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    void compositorCopyVideoFrame(uint32_t bufferIndex, RemoteVideoFrameReference, CompletionHandler<void(std::optional<RemoteVideoFrameProxyProperties>&&)>&&);
#endif
    void compositorDestruct();
    void compositorUpdateContentsHeadroom(float);

    // XR
    void xrBindingDestruct();
    void xrBindingCreateProjectionLayer(::WebGPU::TextureFormat, std::optional<::WebGPU::TextureFormat>, OptionSet<::WebGPU::TextureUsage>, double, WebGPUXRProjectionLayerIdentifier);
    void xrBindingGetViewSubImage(WebGPUXRProjectionLayerIdentifier, WebGPUXRSubImageIdentifier);
#if ENABLE(WEBXR) && HAVE(COMPOSITOR_SERVICES)
    void xrProjectionLayerStartFrame(uint64_t, MachSendRight&&, MachSendRight&&, MachSendRight&&, uint64_t, PlatformXR::RateMapDescription&&);
#endif
    void xrProjectionLayerEndFrame();
    void xrProjectionLayerDestroy();
    void xrProjectionLayerDestruct();
    void xrSubImageDestruct();
    void xrSubImageGetColorTexture(WebGPUTextureIdentifier);
    void xrSubImageGetDepthTexture(WebGPUTextureIdentifier);
    void xrViewDestruct();

    struct SessionHolder;

    WeakRef<RemoteGPU> m_gpu;
    RefPtr<IPC::StreamServerConnection> m_streamConnection;
    Ref<RemoteWebGPUSwiftCallbackBridge> m_callbackBridge;
    std::unique_ptr<SessionHolder> m_sessionHolder;

    uint64_t m_currentDestinationID { 0 };
    uint64_t m_nextCallbackID { 0 };
    HashSet<std::pair<uint8_t, uint64_t>> m_registeredReceivers;

    HashMap<uint64_t, std::pair<uint64_t, CompletionHandler<void(std::optional<RemoteGPURequestAdapterResponse>&&)>>> m_pendingRequestAdapters;
    HashMap<uint64_t, std::tuple<uint64_t, uint64_t, CompletionHandler<void(Vector<::WebGPU::FeatureName>&&, WebGPU::SupportedLimits&&, String&&)>>> m_pendingRequestDevices;
    HashMap<uint64_t, CompletionHandler<void(bool, std::optional<Vector<uint8_t>>&&)>> m_pendingMapAsyncs;
    HashMap<uint64_t, CompletionHandler<void(bool, std::optional<::WebGPU::Error>&&)>> m_pendingPopErrorScopes;
    HashMap<uint64_t, CompletionHandler<void(::WebGPU::DeviceLostReason, bool)>> m_pendingDeviceLosts;
    HashMap<uint64_t, CompletionHandler<void(bool)>> m_pendingSubmittedWorkDones;
    HashMap<uint64_t, CompletionHandler<void(Vector<::WebGPU::CompilationMessage>&&)>> m_pendingCompilationInfos;
    HashMap<uint64_t, std::tuple<IPC::ReceiverName, uint64_t, CompletionHandler<void(bool, String&&)>>> m_pendingPipelineAsyncs;
    HashMap<uint64_t, std::tuple<IPC::ReceiverName, uint64_t, CompletionHandler<void(bool)>>> m_pendingPipelineWithLayoutAsyncs;
    HashMap<uint64_t, CompletionHandler<void()>> m_pendingWaitForWork;

    HashMap<uint64_t, UncapturedErrorRateState> m_uncapturedErrorRates;
    HashMap<uint64_t, std::unique_ptr<CompositorIntegrationState>> m_compositorIntegrations;

#if PLATFORM(COCOA) && ENABLE(VIDEO)
    HashMap<uint64_t, std::unique_ptr<SharedVideoFrameReader>> m_deviceVideoFrameReaders;
    HashMap<uint64_t, std::unique_ptr<SharedVideoFrameReader>> m_queueVideoFrameReaders;
#endif
};

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU) && ENABLE(WEBGPU_SWIFT)
