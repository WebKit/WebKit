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

#pragma once

#if ENABLE(GPU_PROCESS)

#include "GPUConnectionToWebProcess.h"
#include "RemoteQueue.h"
#include "RemoteVideoFrameIdentifier.h"
#include "SharedVideoFrame.h"
#include "StreamMessageReceiver.h"
#include "WebGPUBufferDescriptor.h"
#include "WebGPUCommandEncoderDescriptor.h"
#include "WebGPUIdentifier.h"
#include "WebGPUQuerySetDescriptor.h"
#include "WebGPUSamplerDescriptor.h"
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/WebGPUCppAPI.h>
#include <WebCore/WebGPUDevice.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WeakRef.h>
#include <wtf/text/WTFString.h>

#if ENABLE(VIDEO)
#include "RemoteVideoFrameObjectHeap.h"
#endif

typedef struct __CVBuffer* CVPixelBufferRef;

namespace IPC {
class Connection;
class Semaphore;
class StreamServerConnection;
}

namespace WebCore {
class MediaPlayer;
class SharedMemoryHandle;
class VideoFrame;
}

namespace WebKit {

class RemoteGPU;
struct SharedVideoFrame;

namespace WebGPU {
struct BindGroupDescriptor;
struct BindGroupLayoutDescriptor;
struct ComputePipelineDescriptor;
struct ExternalTextureDescriptor;
class ObjectHeap;
struct PipelineLayoutDescriptor;
struct RenderBundleEncoderDescriptor;
struct RenderPipelineDescriptor;
struct ShaderModuleDescriptor;
struct TextureDescriptor;
}

class RemoteDevice final : public IPC::StreamMessageReceiver {
    WTF_MAKE_TZONE_ALLOCATED(RemoteDevice);
public:
    static Ref<RemoteDevice> create(GPUConnectionToWebProcess& gpuConnectionToWebProcess, RemoteGPU& gpu, ::WebGPU::Device& device, WebGPU::ObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, WebGPUDeviceIdentifier identifier, WebGPUQueueIdentifier queueIdentifier)
    {
        return adoptRef(*new RemoteDevice(gpuConnectionToWebProcess, gpu, device, objectHeap, WTF::move(streamConnection), identifier, queueIdentifier));
    }

    ~RemoteDevice();

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const { return m_gpu->sharedPreferencesForWebProcess(); }

    void stopListeningForIPC();

    RemoteQueue& queue() LIFETIME_BOUND { return m_queue; }

private:
    friend class WebGPU::ObjectHeap;

    RemoteDevice(GPUConnectionToWebProcess&, RemoteGPU&, ::WebGPU::Device&, WebGPU::ObjectHeap&, Ref<IPC::StreamServerConnection>&&, WebGPUDeviceIdentifier, WebGPUQueueIdentifier);

    RemoteDevice(const RemoteDevice&) = delete;
    RemoteDevice(RemoteDevice&&) = delete;
    RemoteDevice& operator=(const RemoteDevice&) = delete;
    RemoteDevice& operator=(RemoteDevice&&) = delete;

    ::WebGPU::Device& backing() LIFETIME_BOUND { return m_backing; }

    void didReceiveStreamMessage(IPC::StreamServerConnection&, IPC::Decoder&) final;

    void destroy();
    void destruct();

    void createXRBinding(WebGPUXRBindingIdentifier);
    void createBuffer(const WebGPU::BufferDescriptor&, WebGPUBufferIdentifier);
    void createTexture(const WebGPU::TextureDescriptor&, WebGPUTextureIdentifier);
    void createSampler(const WebGPU::SamplerDescriptor&, WebGPUSamplerIdentifier);
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    void importExternalTextureFromVideoFrame(const WebGPU::ExternalTextureDescriptor&, WebGPUExternalTextureIdentifier);
    void updateExternalTexture(WebGPUExternalTextureIdentifier, const WebCore::MediaPlayerIdentifier&);
#endif

    void createBindGroupLayout(const WebGPU::BindGroupLayoutDescriptor&, WebGPUBindGroupLayoutIdentifier);
    void createPipelineLayout(const WebGPU::PipelineLayoutDescriptor&, WebGPUPipelineLayoutIdentifier);
    void createBindGroup(const WebGPU::BindGroupDescriptor&, WebGPUBindGroupIdentifier);

    void createShaderModule(const WebGPU::ShaderModuleDescriptor&, WebGPUShaderModuleIdentifier);
    void createComputePipeline(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier);
    void createComputePipelineWithPipelineLayoutFromPipeline(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier, WebGPUComputePipelineIdentifier pipelineToReplaceIdentifier, CompletionHandler<void(bool)>&&);
    void createRenderPipeline(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier);
    void createRenderPipelineWithPipelineLayoutFromPipeline(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier, WebGPURenderPipelineIdentifier pipelineToReplaceIdentifier, CompletionHandler<void(bool)>&&);
    void createComputePipelineAsync(const WebGPU::ComputePipelineDescriptor&, WebGPUComputePipelineIdentifier, CompletionHandler<void(bool, RefPtr<StringImpl>&&)>&&);
    void createRenderPipelineAsync(const WebGPU::RenderPipelineDescriptor&, WebGPURenderPipelineIdentifier, CompletionHandler<void(bool, RefPtr<StringImpl>&&)>&&);

    void createCommandEncoder(const std::optional<WebGPU::CommandEncoderDescriptor>&, WebGPUCommandEncoderIdentifier);
    void createRenderBundleEncoder(const WebGPU::RenderBundleEncoderDescriptor&, WebGPURenderBundleEncoderIdentifier);

    void createQuerySet(const WebGPU::QuerySetDescriptor&, WebGPUQuerySetIdentifier);

    void pushErrorScope(::WebGPU::ErrorFilter);
    void popErrorScope(CompletionHandler<void(bool, std::optional<::WebGPU::Error>&&)>&&);
    void setListensForUncapturedErrors(bool);
    void resolveDeviceLostPromise(CompletionHandler<void(::WebGPU::DeviceLostReason, bool isLost)>&&);

    void setLabel(RefPtr<StringImpl>&&);
    void setSharedVideoFrameSemaphore(IPC::Semaphore&&);
    void setSharedVideoFrameMemory(WebCore::SharedMemoryHandle&&);
    void pauseAllErrorReporting(bool pauseErrorReporting);

    void createInvalidBindGroup(WebGPUBindGroupIdentifier);
    void createInvalidBindGroupLayout(WebGPUBindGroupLayoutIdentifier);
    void createInvalidBuffer(WebGPUBufferIdentifier);
    void createInvalidCommandBuffer(WebGPUCommandBufferIdentifier);
    void createInvalidCommandEncoder(WebGPUCommandEncoderIdentifier);
    void createInvalidComputePipeline(WebGPUComputePipelineIdentifier);
    void createInvalidPipelineLayout(WebGPUPipelineLayoutIdentifier);
    void createInvalidQuerySet(WebGPUQuerySetIdentifier);
    void createInvalidRenderBundleEncoder(RefPtr<StringImpl>&& error, WebGPURenderBundleEncoderIdentifier);
    void createInvalidRenderPipeline(WebGPURenderPipelineIdentifier);
    void createInvalidSampler(WebGPUSamplerIdentifier);
    void createInvalidShaderModule(WebGPUShaderModuleIdentifier);
    void createInvalidTexture(WebGPUTextureIdentifier);
    void generateAValidationError(RefPtr<StringImpl>&& message);

    const Ref<::WebGPU::Device> m_backing;
    WeakRef<WebGPU::ObjectHeap> m_objectHeap;
    const Ref<IPC::StreamServerConnection> m_streamConnection;
    WebGPUDeviceIdentifier m_identifier;
    const Ref<RemoteQueue> m_queue;
#if ENABLE(VIDEO)
    const Ref<RemoteVideoFrameObjectHeap> m_videoFrameObjectHeap;
#if PLATFORM(COCOA)
    SharedVideoFrameReader m_sharedVideoFrameReader;
#endif
#endif
    ThreadSafeWeakPtr<GPUConnectionToWebProcess> m_gpuConnectionToWebProcess;
    WeakRef<RemoteGPU> m_gpu;
};

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
