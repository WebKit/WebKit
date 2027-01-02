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
#include "GPUDevice.h"

#if ENABLE(WEBGPU)

#include "ContextDestructionObserverInlines.h"
#include "DOMPromiseProxy.h"
#include "EventLoop.h"
#include "EventNames.h"
#include "EventTargetInlines.h"
#include "GPUAdapterInfo.h"
#include "GPUBindGroup.h"
#include "GPUBindGroupDescriptor.h"
#include "GPUBindGroupLayout.h"
#include "GPUBindGroupLayoutDescriptor.h"
#include "GPUBuffer.h"
#include "GPUBufferDescriptor.h"
#include "GPUCommandEncoder.h"
#include "GPUCommandEncoderDescriptor.h"
#include "GPUComputePipeline.h"
#include "GPUComputePipelineDescriptor.h"
#include "GPUExternalTexture.h"
#include "GPUExternalTextureDescriptor.h"
#include "GPUInternalError.h"
#include "GPUOutOfMemoryError.h"
#include "GPUPipelineError.h"
#include "GPUPipelineLayout.h"
#include "GPUPipelineLayoutDescriptor.h"
#include "GPUPresentationContext.h"
#include "GPUQuerySet.h"
#include "GPUQuerySetDescriptor.h"
#include "GPURenderBundleEncoder.h"
#include "GPURenderBundleEncoderDescriptor.h"
#include "GPURenderPipeline.h"
#include "GPURenderPipelineDescriptor.h"
#include "GPUSampler.h"
#include "GPUSamplerDescriptor.h"
#include "GPUShaderModule.h"
#include "GPUShaderModuleDescriptor.h"
#include "GPUSupportedFeatures.h"
#include "GPUSupportedLimits.h"
#include "GPUTexture.h"
#include "GPUTextureDescriptor.h"
#include "GPUTextureFormat.h"
#include "GPUUncapturedErrorEvent.h"
#include "GPUValidationError.h"
#include "HTMLVideoElement.h"
#include "InspectorInstrumentation.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "JSGPUComputePipeline.h"
#include "JSGPUDeviceLostInfo.h"
#include "JSGPUInternalError.h"
#include "JSGPUOutOfMemoryError.h"
#include "JSGPUPipelineError.h"
#include "JSGPURenderPipeline.h"
#include "JSGPUUncapturedErrorEvent.h"
#include "JSGPUValidationError.h"
#include "RequestAnimationFrameCallback.h"
#include "ScriptExecutionContext.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "WebGPUComputePipelineDescriptor.h"
#include "WebGPURenderPipelineDescriptor.h"
#include "WebGPUShaderModuleDescriptor.h"
#include "XRGPUBinding.h"
#include <WebCore/WebGPUCppAPI.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RAMSize.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(GPUDevice);

Lock GPUDevice::s_instancesLock;

HashSet<GPUDevice*>& GPUDevice::instances()
{
    static NeverDestroyed<HashSet<GPUDevice*>> instances;
    return instances;
}

Lock& GPUDevice::instancesLock()
{
    return s_instancesLock;
}

Ref<GPUDevice> GPUDevice::create(ScriptExecutionContext* scriptExecutionContext, Ref<WebGPU::Device>&& backing, Ref<WebGPUIntegration>&& gpu, String&& label, String&& queueLabel, GPUAdapterInfo& adapterInfo)
{
    Ref device = adoptRef(*new GPUDevice(scriptExecutionContext, WTF::move(backing), WTF::move(gpu), WTF::move(label), WTF::move(queueLabel), adapterInfo));

    InspectorInstrumentation::didCreateWebGPUDevice(device);

    return device;
}

GPUDevice::GPUDevice(ScriptExecutionContext* scriptExecutionContext, Ref<WebGPU::Device>&& backing, Ref<WebGPUIntegration>&& gpu, String&& label, String&& queueLabel, GPUAdapterInfo& adapterInfo)
    : ActiveDOMObject { scriptExecutionContext }
    , m_lostPromise(makeUniqueRef<LostPromise>())
    , m_gpu(WTF::move(gpu))
    , m_backing(WTF::move(backing))
    , m_queue(GPUQueue::create(m_backing->queue(), m_gpu.copyRef(), *this))
    , m_autoPipelineLayout(createAutoPipelineLayout())
    , m_label(WTF::move(label))
    , m_features(GPUSupportedFeatures::create(m_backing->features()))
    , m_limits(GPUSupportedLimits::create(WebGPUSupportedLimits::create(m_backing->limits())))
    , m_adapterInfo(adapterInfo)
    , m_owningThreadUID(currentThreadID())
{
    // The stand-ins for the encoders are in the state of the ones they replace: the command encoder
    // is finished and its passes are ended, so that using them generates a validation error.
    // Finishing an invalid encoder and ending a pass of a finished one generate errors too, which are
    // not the page's.
    static constexpr auto finishedEncoderError = "GPUCommandEncoder.finish() has been called"_s;
    m_backing->pauseAllErrorReporting(true);
    RefPtr invalidCommandEncoder = m_backing->createInvalidCommandEncoder();
    RELEASE_ASSERT(invalidCommandEncoder);
    RefPtr invalidRenderPassEncoder = invalidCommandEncoder->beginInvalidRenderPass(finishedEncoderError);
    RefPtr invalidComputePassEncoder = invalidCommandEncoder->beginInvalidComputePass(finishedEncoderError);
    RefPtr invalidCommandBuffer = m_backing->createInvalidCommandBuffer();
    RefPtr emptyBindGroupLayout = m_backing->createBindGroupLayout({ });
    RELEASE_ASSERT(invalidRenderPassEncoder && invalidComputePassEncoder && invalidCommandBuffer && emptyBindGroupLayout);
    invalidCommandEncoder->finish({ });
    invalidRenderPassEncoder->end();
    invalidComputePassEncoder->end();
    m_backing->pauseAllErrorReporting(false);
    m_invalidCommandEncoder = WTF::move(invalidCommandEncoder);
    m_invalidRenderPassEncoder = WTF::move(invalidRenderPassEncoder);
    m_invalidComputePassEncoder = WTF::move(invalidComputePassEncoder);
    m_invalidCommandBuffer = WTF::move(invalidCommandBuffer);
    m_emptyBindGroupLayout = WTF::move(emptyBindGroupLayout);

    m_queue->setLabel(WTF::move(queueLabel));

    Locker locker { instancesLock() };
    instances().add(this);
}

GPUDevice::~GPUDevice()
{
    InspectorInstrumentation::willDestroyWebGPUDevice(*this);

    GPUComputePipeline::willDestroyDevice(*this);
    GPURenderPipeline::willDestroyDevice(*this);

    {
        Locker locker { instancesLock() };
        instances().remove(this);
    }
}

void GPUDevice::stop()
{
    // Notify the inspector here rather than in contextDestroyed(): a worker's inspector controller is
    // destroyed before ~ScriptExecutionContext notifies destruction observers.
    InspectorInstrumentation::willDestroyWebGPUDevice(*this);
}

bool GPUDevice::virtualHasPendingActivity() const
{
    // An uncapturederror listener keeps the wrapper alive so it can receive future errors.
    return m_listeningForUncapturedErrors && !isContextStopped() && hasEventListeners(eventNames().uncapturederrorEvent);
}

String GPUDevice::label() const
{
    return m_label;
}

void GPUDevice::setLabel(String&& label)
{
    m_label = label;
    m_backing->setLabel(label.releaseImpl());
    InspectorInstrumentation::didChangeWebGPUDeviceLabel(*this);
}

Ref<GPUSupportedFeatures> GPUDevice::features() const
{
    return m_features;
}

Ref<GPUSupportedLimits> GPUDevice::limits() const
{
    return m_limits;
}

Ref<GPUQueue> GPUDevice::queue() const
{
    return m_queue;
}

void GPUDevice::addBufferToUnmap(GPUBuffer& buffer)
{
    m_buffersToUnmap.add(buffer);
}

void GPUDevice::removeBufferToUnmap(GPUBuffer& buffer)
{
    m_buffersToUnmap.remove(buffer);
}

size_t GPUDevice::memoryCost() const
{
    if (m_isDestroyed)
        return 0;

    CheckedSize result;
    for (SUPPRESS_UNCOUNTED_LOCAL auto& buffer : m_buffers)
        result += static_cast<size_t>(buffer.size());
    for (SUPPRESS_UNCOUNTED_LOCAL auto& texture : m_textures)
        result += texture.estimatedMemoryCost();
    return result.hasOverflowed() ? 0 : result.value();
}

void GPUDevice::notifyMemoryCostChanged()
{
    InspectorInstrumentation::didChangeWebGPUMemory(*this);
}

void GPUDevice::didChangeBufferMemoryCost(GPUBuffer& buffer)
{
    if (!m_isDestroyed && m_buffers.contains(buffer))
        notifyMemoryCostChanged();
}

void GPUDevice::didChangeTextureMemoryCost(GPUTexture& texture)
{
    if (!m_isDestroyed && m_textures.contains(texture))
        notifyMemoryCostChanged();
}

void GPUDevice::willDestroyBuffer(GPUBuffer& buffer)
{
    if (m_buffers.remove(buffer) && !m_isDestroyed)
        notifyMemoryCostChanged();
}

void GPUDevice::willDestroyTexture(GPUTexture& texture)
{
    if (m_textures.remove(texture) && !m_isDestroyed)
        notifyMemoryCostChanged();
}

void GPUDevice::destroy(ScriptExecutionContext& scriptExecutionContext)
{
    if (m_isDestroyed)
        return;

    m_isDestroyed = true;
    auto buffersToUnmap = std::exchange(m_buffersToUnmap, { });
    for (Ref buffer : buffersToUnmap)
        buffer->unmap(scriptExecutionContext);

    m_backing->destroy();
    notifyMemoryCostChanged();
}

GPUDevice::LostPromise& GPUDevice::lost()
{
    if (m_waitingForDeviceLostPromise)
        return m_lostPromise;

    m_waitingForDeviceLostPromise = true;
    // When the backing calls back, queue a global task on the WebGPU task source to settle the promise
    // (https://www.w3.org/TR/webgpu/#webgpu-task-source).
    RefPtr context = scriptExecutionContext();
    m_backing->resolveDeviceLostPromise([weakContext = WeakPtr { context }, weakThis = WeakPtr { *this }](WebGPU::DeviceLostReason reason, RefPtr<StringImpl>&& message) mutable {
        RefPtr context = weakContext;
        if (!context)
            return;
        context->queueTask(TaskSource::WebGPU, [weakThis = WTF::move(weakThis), reason, message = WTF::move(message)] mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;

            auto ref = GPUDeviceLostInfo::create(WebCore::WebGPUDeviceLostInfo::create(reason, String { WTF::move(message) }));
            protectedThis->m_lostPromise->resolve(WTF::move(ref));
        });
    });

    return m_lostPromise;
}

RefPtr<WebGPU::XRBinding> GPUDevice::createXRBinding(const WebXRSession&)
{
    return m_backing->createXRBinding();
}

// An object bigger than the system could ever allocate is invalid, so it holds no memory. Telling the GC its size anyway
// would inflate the heap size the GC paces itself by, and put collections off rather than bring them on.
static size_t memoryCostIfAllocatable(size_t memoryCost)
{
    return memoryCost <= ramSize() ? memoryCost : 0;
}

ExceptionOr<Ref<GPUBuffer>> GPUDevice::createBuffer(GPUBufferDescriptor&& bufferDescriptor)
{
    auto bufferSize = bufferDescriptor.size;
    if (bufferDescriptor.mappedAtCreation) {
        if (bufferSize > limits()->maxBufferSize())
            return Exception { ExceptionCode::RangeError, makeString("GPUDevice.createBuffer: mappedAtCreation = true and bufferSize("_s, bufferSize, ") exceeds max buffer size"_s) };
        if (bufferSize % 4)
            return Exception { ExceptionCode::RangeError, makeString("GPUDevice.createBuffer: mappedAtCreation = true and bufferSize("_s, bufferSize, ") is not a multiple of 4"_s) };
    }

    auto usage = bufferDescriptor.usage;
    auto mappedAtCreation = bufferDescriptor.mappedAtCreation;
    auto backingDescriptor = bufferDescriptor.convertToBacking();
    RefPtr buffer = m_backing->createBuffer(backingDescriptor);
    if (!buffer)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createBuffer: Unable to create buffer."_s };

    Ref result = GPUBuffer::create(buffer.releaseNonNull(), bufferSize, usage, mappedAtCreation, String { WTF::move(backingDescriptor.label) }, *this);
    if (mappedAtCreation)
        addBufferToUnmap(result);
    // A buffer over the device's limits is invalid, so it holds no memory.
    if (bufferSize <= limits()->maxBufferSize())
        result->setMemoryCost(memoryCostIfAllocatable(bufferSize));
    m_buffers.add(result);
    didChangeBufferMemoryCost(result);
    return result;
}

static std::optional<String> validateFeature(const auto& featureContainer, const String& featureName, String&& error)
{
    if (!featureContainer.contains(featureName))
        return error;

    return std::nullopt;
}

std::optional<String> GPUDevice::errorValidatingSupportedFormat(GPUTextureFormat format) const
{
    const auto& featureContainer = m_features->backing().features();
    switch (format) {
    case GPUTextureFormat::Depth32floatStencil8:
        return validateFeature(featureContainer, "depth32float-stencil8"_s, convertToString(format));

    // BC compressed formats usable if texture-compression-bc is both
    // supported by the device/user agent and enabled in requestDevice.
    case GPUTextureFormat::Bc1RgbaUnorm:
    case GPUTextureFormat::Bc1RgbaUnormSRGB:
    case GPUTextureFormat::Bc2RgbaUnorm:
    case GPUTextureFormat::Bc2RgbaUnormSRGB:
    case GPUTextureFormat::Bc3RgbaUnorm:
    case GPUTextureFormat::Bc3RgbaUnormSRGB:
    case GPUTextureFormat::Bc4RUnorm:
    case GPUTextureFormat::Bc4RSnorm:
    case GPUTextureFormat::Bc5RgUnorm:
    case GPUTextureFormat::Bc5RgSnorm:
    case GPUTextureFormat::Bc6hRgbUfloat:
    case GPUTextureFormat::Bc6hRgbFloat:
    case GPUTextureFormat::Bc7RgbaUnorm:
    case GPUTextureFormat::Bc7RgbaUnormSRGB:
        return validateFeature(featureContainer, "texture-compression-bc"_s, convertToString(format));

    // ETC2 compressed formats usable if texture-compression-etc2 is both
    // supported by the device/user agent and enabled in requestDevice.
    case GPUTextureFormat::Etc2Rgb8unorm:
    case GPUTextureFormat::Etc2Rgb8unormSRGB:
    case GPUTextureFormat::Etc2Rgb8a1unorm:
    case GPUTextureFormat::Etc2Rgb8a1unormSRGB:
    case GPUTextureFormat::Etc2Rgba8unorm:
    case GPUTextureFormat::Etc2Rgba8unormSRGB:
    case GPUTextureFormat::EacR11unorm:
    case GPUTextureFormat::EacR11snorm:
    case GPUTextureFormat::EacRg11unorm:
    case GPUTextureFormat::EacRg11snorm:
        return validateFeature(featureContainer, "texture-compression-etc2"_s, convertToString(format));

    // ASTC compressed formats usable if texture-compression-astc is both
    // supported by the device/user agent and enabled in requestDevice.
    case GPUTextureFormat::Astc4x4Unorm:
    case GPUTextureFormat::Astc4x4UnormSRGB:
    case GPUTextureFormat::Astc5x4Unorm:
    case GPUTextureFormat::Astc5x4UnormSRGB:
    case GPUTextureFormat::Astc5x5Unorm:
    case GPUTextureFormat::Astc5x5UnormSRGB:
    case GPUTextureFormat::Astc6x5Unorm:
    case GPUTextureFormat::Astc6x5UnormSRGB:
    case GPUTextureFormat::Astc6x6Unorm:
    case GPUTextureFormat::Astc6x6UnormSRGB:
    case GPUTextureFormat::Astc8x5Unorm:
    case GPUTextureFormat::Astc8x5UnormSRGB:
    case GPUTextureFormat::Astc8x6Unorm:
    case GPUTextureFormat::Astc8x6UnormSRGB:
    case GPUTextureFormat::Astc8x8Unorm:
    case GPUTextureFormat::Astc8x8UnormSRGB:
    case GPUTextureFormat::Astc10x5Unorm:
    case GPUTextureFormat::Astc10x5UnormSRGB:
    case GPUTextureFormat::Astc10x6Unorm:
    case GPUTextureFormat::Astc10x6UnormSRGB:
    case GPUTextureFormat::Astc10x8Unorm:
    case GPUTextureFormat::Astc10x8UnormSRGB:
    case GPUTextureFormat::Astc10x10Unorm:
    case GPUTextureFormat::Astc10x10UnormSRGB:
    case GPUTextureFormat::Astc12x10Unorm:
    case GPUTextureFormat::Astc12x10UnormSRGB:
    case GPUTextureFormat::Astc12x12Unorm:
    case GPUTextureFormat::Astc12x12UnormSRGB:
        return validateFeature(featureContainer, "texture-compression-astc"_s, convertToString(format));

    case GPUTextureFormat::R16unorm:
    case GPUTextureFormat::R16snorm:
    case GPUTextureFormat::Rg16unorm:
    case GPUTextureFormat::Rg16snorm:
    case GPUTextureFormat::Rgba16unorm:
    case GPUTextureFormat::Rgba16snorm:
        return validateFeature(featureContainer, "texture-formats-tier1"_s, convertToString(format));

    default:
        return std::nullopt;
    }
}

// A texture over the device's limits is invalid, so it holds no memory.
static bool exceedsLimits(const GPUTexture& texture, const GPUSupportedLimits& limits)
{
    switch (texture.dimension()) {
    case GPUTextureDimension::_1d:
        return texture.width() > limits.maxTextureDimension1D() || texture.height() > 1 || texture.depthOrArrayLayers() > 1;
    case GPUTextureDimension::_2d:
        return std::max(texture.width(), texture.height()) > limits.maxTextureDimension2D() || texture.depthOrArrayLayers() > limits.maxTextureArrayLayers();
    case GPUTextureDimension::_3d:
        return std::max({ texture.width(), texture.height(), texture.depthOrArrayLayers() }) > limits.maxTextureDimension3D();
    }
    ASSERT_NOT_REACHED();
    return true;
}

ExceptionOr<Ref<GPUTexture>> GPUDevice::createTexture(GPUTextureDescriptor&& textureDescriptor)
{
    if (auto error = errorValidatingSupportedFormat(textureDescriptor.format))
        return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createTexture: Unsupported texture format: "_s, *error) };

    Vector<WebGPU::TextureFormat> viewFormats;
    RefPtr texture = m_backing->createTexture(textureDescriptor.convertToBacking(viewFormats));
    if (!texture)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createTexture: Unable to create texture."_s };

    Ref result = GPUTexture::create(texture.releaseNonNull(), textureDescriptor, *this);
    if (!exceedsLimits(result, limits()))
        result->setMemoryCost(memoryCostIfAllocatable(result->estimatedMemoryCost()));
    m_textures.add(result);
    didChangeTextureMemoryCost(result);
    return result;
}

NODELETE static WebGPU::SamplerDescriptor convertToBacking(const std::optional<GPUSamplerDescriptor>& samplerDescriptor)
{
    if (!samplerDescriptor) {
        return {
            { },
            WebGPU::AddressMode::ClampToEdge,
            WebGPU::AddressMode::ClampToEdge,
            WebGPU::AddressMode::ClampToEdge,
            WebGPU::FilterMode::Nearest,
            WebGPU::FilterMode::Nearest,
            WebGPU::MipmapFilterMode::Nearest,
            0,
            32,
            std::nullopt,
            1
        };
    }

    return samplerDescriptor->convertToBacking();
}

ExceptionOr<Ref<GPUSampler>> GPUDevice::createSampler(std::optional<GPUSamplerDescriptor>&& samplerDescriptor)
{
    auto backingDescriptor = convertToBacking(samplerDescriptor);
    RefPtr sampler = m_backing->createSampler(backingDescriptor);
    if (!sampler)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createSampler: Unable to create sampler."_s };
    return GPUSampler::create(sampler.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, *this);
}

ScriptExecutionContext* GPUDevice::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

#if ENABLE(VIDEO)
GPUExternalTexture* GPUDevice::externalTextureForDescriptor(const GPUExternalTextureDescriptor& descriptor)
{
    m_videoElementToExternalTextureMap.removeNullReferences();

#if ENABLE(WEB_CODECS)
    auto* videoElement = std::get_if<Ref<HTMLVideoElement>>(&descriptor.source);
    if (!videoElement)
        return nullptr;
    Ref videoElementRef = *videoElement;
#else
    Ref videoElementRef = descriptor.source;
#endif

    if (m_previouslyImportedExternalTexture.first == videoElementRef.ptr())
        return m_previouslyImportedExternalTexture.second.get();

    auto it = m_videoElementToExternalTextureMap.find(videoElementRef);
    if (it != m_videoElementToExternalTextureMap.end())
        return it->value.get();

    return nullptr;
}

class GPUDeviceVideoFrameRequestCallback final : public VideoFrameRequestCallback {
public:
    static Ref<GPUDeviceVideoFrameRequestCallback> create(GPUExternalTexture& externalTexture, HTMLVideoElement& videoElement, GPUDevice& gpuDevice, ScriptExecutionContext* scriptExecutionContext)
    {
        return adoptRef(*new GPUDeviceVideoFrameRequestCallback(externalTexture, videoElement, gpuDevice, scriptExecutionContext));
    }

    ~GPUDeviceVideoFrameRequestCallback() final { }

private:
    GPUDeviceVideoFrameRequestCallback(GPUExternalTexture& externalTexture, HTMLVideoElement& videoElement, GPUDevice& gpuDevice, ScriptExecutionContext* scriptExecutionContext)
        : VideoFrameRequestCallback(scriptExecutionContext)
        , m_externalTexture(externalTexture)
        , m_videoElement(videoElement)
        , m_gpuDevice(gpuDevice)
    {
    }

    NODELETE bool hasCallback() const final { return true; }

    CallbackResult<void> invoke(double, const VideoFrameMetadata&) override
    {
        m_externalTexture->setVideoFrameCallbackIdentifier(std::nullopt);
        RefPtr videoElement { m_videoElement };
        if (!videoElement)
            return { };
        RefPtr gpuDevice { m_gpuDevice };
        if (!gpuDevice)
            return { };
        if (gpuDevice->removeExternalTextureForVideoElement(*videoElement, m_externalTexture))
            m_externalTexture->destroy();
        return { };
    }

    CallbackResult<void> invokeRethrowingException(double now, const VideoFrameMetadata& metadata) override
    {
        return invoke(now, metadata);
    }

    const Ref<GPUExternalTexture> m_externalTexture;
    const WeakPtr<HTMLVideoElement> m_videoElement;
    const WeakPtr<GPUDevice, WeakPtrImplWithEventTargetData> m_gpuDevice;
};
#endif

ExceptionOr<Ref<GPUExternalTexture>> GPUDevice::importOrUpdateExternalTexture(const GPUExternalTextureDescriptor& externalTextureDescriptor)
{
#if ENABLE(VIDEO)
    RefPtr externalTexture = externalTextureForDescriptor(externalTextureDescriptor);
    if (externalTexture && (externalTexture->colorSpace() != externalTextureDescriptor.colorSpace || externalTexture->linearHDRHeadroom() != externalTextureDescriptor.linearHDRHeadroom))
        externalTexture = nullptr;
    if (externalTexture) {
        if (externalTexture->isActive() && !externalTexture->isDestroyed())
            return externalTexture.releaseNonNull();

#if PLATFORM(COCOA)
        if (auto optionalMediaIdentifier = externalTextureDescriptor.mediaIdentifier()) {
            externalTexture->undestroy();
            m_gpu->updateExternalTexture(m_backing, externalTexture->backing(), *optionalMediaIdentifier);
            return externalTexture.releaseNonNull();
        }
#endif
    }
#endif

    auto backingDescriptor = externalTextureDescriptor.convertToBacking();
    RefPtr texture = m_gpu->importExternalTexture(m_backing, backingDescriptor);
    if (!texture)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.importExternalTexture: Unable to import texture."_s };

    return GPUExternalTexture::create(texture.releaseNonNull(), WTF::move(backingDescriptor.label), externalTextureDescriptor.colorSpace, externalTextureDescriptor.linearHDRHeadroom, *this);
}

ExceptionOr<Ref<GPUExternalTexture>> GPUDevice::importExternalTexture(ScriptExecutionContext& context, GPUExternalTextureDescriptor&& externalTextureDescriptor)
{
    if (context.settingsValues().webGPUImportLinearHDRHeadroomEnabled && !(externalTextureDescriptor.linearHDRHeadroom >= 1))
        return Exception { ExceptionCode::TypeError, "GPUDevice.importExternalTexture: linearHDRHeadroom must be at least 1."_s };

    if (isRec2100ColorSpace(externalTextureDescriptor.colorSpace))
        return Exception { ExceptionCode::TypeError, "GPUDevice.importExternalTexture: Rec. 2100 color spaces are not supported"_s };

#if ENABLE(VIDEO)
#if ENABLE(WEB_CODECS)
    RefPtr<HTMLVideoElement> videoElement;
    if (auto* element = std::get_if<Ref<HTMLVideoElement>>(&externalTextureDescriptor.source))
        videoElement = element->ptr();
#else
    RefPtr<HTMLVideoElement> videoElement = externalTextureDescriptor.source.ptr();
#endif
    if (videoElement) {
        if (RefPtr securityOrigin = context.securityOrigin(); securityOrigin && videoElement->taintsOrigin(*securityOrigin))
            return Exception { ExceptionCode::SecurityError, "GPUDevice.importExternalTexture: Cross origin external videos are not allowed in WebGPU"_s };
    }
#endif

    auto externalTextureOrException = importOrUpdateExternalTexture(externalTextureDescriptor);
    if (externalTextureOrException.hasException())
        return externalTextureOrException.releaseException();
    Ref externalTexture = externalTextureOrException.releaseReturnValue();

#if ENABLE(VIDEO)
    if (!videoElement || externalTexture->isActive())
        return externalTexture;

    Ref videoElementRef = videoElement.releaseNonNull();
    auto cancelPendingVideoFrameCallback = [&](RefPtr<GPUExternalTexture>&& texture) {
        if (!texture)
            return;
        if (auto callbackIdentifier = texture->takeVideoFrameCallbackIdentifier())
            videoElementRef->cancelVideoFrameCallback(*callbackIdentifier);
    };
    cancelPendingVideoFrameCallback(m_videoElementToExternalTextureMap.get(videoElementRef));
    if (m_previouslyImportedExternalTexture.first == videoElementRef.ptr())
        cancelPendingVideoFrameCallback(m_previouslyImportedExternalTexture.second.get());
    cancelPendingVideoFrameCallback(externalTexture.ptr());

    externalTexture->activate();
    protect(context.eventLoop())->runAtEndOfMicrotaskCheckpoint([externalTexture] {
        externalTexture->deactivate();
    });

    m_videoElementToExternalTextureMap.set(videoElementRef, externalTexture.get());
    m_previouslyImportedExternalTexture.first = videoElementRef.ptr();
    m_previouslyImportedExternalTexture.second = externalTexture.ptr();

    externalTexture->setVideoFrameCallbackIdentifier(videoElementRef->requestVideoFrameCallback(GPUDeviceVideoFrameRequestCallback::create(externalTexture.get(), videoElementRef, *this, &context)));
    queueTaskKeepingObjectAlive(*this, TaskSource::WebGPU, [externalTexture](auto&) {
        externalTexture->destroy();
    });
#endif
    return externalTexture;
}

ExceptionOr<Ref<GPUBindGroupLayout>> GPUDevice::createBindGroupLayout(GPUBindGroupLayoutDescriptor&& bindGroupLayoutDescriptor)
{
    for (auto& entry : borrow(bindGroupLayoutDescriptor.entries)) {
        if (entry.storageTexture) {
            if (auto error = errorValidatingSupportedFormat(entry.storageTexture->format))
                return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createBindGroupLayout: Unsupported texture format: "_s, *error) };
        }
    }

    Vector<WebGPU::BindGroupLayoutEntry> entries;
    auto backingDescriptor = bindGroupLayoutDescriptor.convertToBacking(entries);
    RefPtr layout = m_backing->createBindGroupLayout(backingDescriptor);
    if (!layout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createBindGroupLayout: Unable to create bind group layout."_s };
    return GPUBindGroupLayout::create(layout.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, 0, this);
}

RefPtr<GPUPipelineLayout> GPUDevice::createAutoPipelineLayout()
{
    RefPtr layout = m_backing->createPipelineLayout(WebGPU::PipelineLayoutDescriptor {
        .label = "autoLayout"_s,
        .bindGroupLayouts = { },
        .isAutogenerated = true,
        .isAutoImmediateSize = true,
    });
    if (!layout)
        return nullptr;
    return GPUPipelineLayout::create(layout.releaseNonNull(), "autoLayout"_s, *this);
}

ExceptionOr<Ref<GPUPipelineLayout>> GPUDevice::createPipelineLayout(GPUPipelineLayoutDescriptor&& pipelineLayoutDescriptor)
{
    Vector<Ref<WebGPU::BindGroupLayout>> bindGroupLayouts;
    auto backingDescriptor = pipelineLayoutDescriptor.convertToBacking(*this, bindGroupLayouts);
    RefPtr pipelineLayout = m_backing->createPipelineLayout(backingDescriptor);
    if (!pipelineLayout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createPipelineLayout: Unable to make pipeline layout."_s };
    return GPUPipelineLayout::create(pipelineLayout.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, *this);
}

ExceptionOr<Ref<GPUBindGroup>> GPUDevice::createBindGroup(GPUBindGroupDescriptor&& bindGroupDescriptor)
{
    Ref currentLayout = bindGroupDescriptor.layout;
#if ENABLE(VIDEO) && PLATFORM(COCOA)
    bool hasExternalTexture = false;
    auto* externalTexture = bindGroupDescriptor.externalTextureMatches(m_lastCreatedExternalTextureBindGroup.first, hasExternalTexture);
    if (RefPtr externalTextureValue = externalTexture ? externalTexture->ptr() : nullptr) {
        RefPtr bindGroup = m_lastCreatedExternalTextureBindGroup.second;
        bool autoGeneratedLayoutMisMatch = currentLayout->autogeneratedPipelineIdentifier() != bindGroup->autogeneratedPipelineIdentifier();
        if (!autoGeneratedLayoutMisMatch && bindGroup->updateExternalTextures(*externalTextureValue))
            return bindGroup.releaseNonNull();
    }
#endif

    Vector<WebGPU::BindGroupEntry> entries;
    auto backingDescriptor = bindGroupDescriptor.convertToBacking(entries);
    RefPtr group = m_backing->createBindGroup(backingDescriptor);
    if (!group)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createBindGroup: Unable to make bind group."_s };
    auto result = GPUBindGroup::create(group.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, WTF::move(currentLayout), *this);
#if ENABLE(VIDEO) && PLATFORM(COCOA)
    if (hasExternalTexture) {
        m_lastCreatedExternalTextureBindGroup.first = bindGroupDescriptor.entries;
        m_lastCreatedExternalTextureBindGroup.second = result.ptr();
    }
#endif

    return result;
}

ExceptionOr<Ref<GPUShaderModule>> GPUDevice::createShaderModule(GPUShaderModuleDescriptor&& shaderModuleDescriptor)
{
    if (!m_autoPipelineLayout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createShaderModule: Unable to make shader module."_s };

    auto descriptor = shaderModuleDescriptor.convertToBacking(*m_autoPipelineLayout);
    auto backingDescriptor = descriptor;
#if ENABLE(WEBXR)
    // FIXME: Remove once https://bugs.webkit.org/show_bug.cgi?id=297538 is addressed
    if (RefPtr context = scriptExecutionContext(); context && contains(context->url().string(), "toji.github.io/webgpu-metaballs"_s))
        backingDescriptor.code = makeStringByReplacingAll(descriptor.code, "fma(depthSample"_s, "fma(min(depthSample, 0.95)"_s);
#endif
    RefPtr shaderModule = WebCore::createShaderModule(m_backing, backingDescriptor);
    if (!shaderModule)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createShaderModule: Unable to make shader module."_s };

    // The compilation hints contain weak pipeline layout references that may expire before Inspector recompiles this descriptor.
    descriptor.hints.clear();
    return GPUShaderModule::create(shaderModule.releaseNonNull(), WTF::move(descriptor), *this);
}

ExceptionOr<Ref<GPUComputePipeline>> GPUDevice::createComputePipeline(UniquelyAnnotatedDescriptor<GPUComputePipelineDescriptor>&& computePipelineDescriptor)
{
    if (!m_autoPipelineLayout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createComputePipeline: Unable to make pipeline."_s };
    auto descriptor = computePipelineDescriptor->convertToBacking(*m_autoPipelineLayout);
    RefPtr pipeline = WebCore::createComputePipeline(m_backing, descriptor);
    if (!pipeline)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createComputePipeline: Unable to make pipeline."_s };

    auto shaderModuleDescriptor = computePipelineDescriptor->compute.module->descriptor();
    return GPUComputePipeline::create(pipeline.releaseNonNull(), computePipelineDescriptor.uniqueAutogeneratedId(), this, WTF::move(descriptor), shaderModuleDescriptor);
}

ExceptionOr<Ref<GPURenderPipeline>> GPUDevice::createRenderPipeline(UniquelyAnnotatedDescriptor<GPURenderPipelineDescriptor>&& renderPipelineDescriptor)
{
    if (renderPipelineDescriptor->fragment) {
        for (auto& colorState : borrow(renderPipelineDescriptor->fragment->targets)) {
            if (colorState) {
                if (auto error = errorValidatingSupportedFormat(colorState->format))
                    return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderPipeline: Unsupported texture format for color target: "_s, *error) };
            }
        }
    }
    if (renderPipelineDescriptor->depthStencil) {
        if (auto error = errorValidatingSupportedFormat(renderPipelineDescriptor->depthStencil->format))
            return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderPipeline: Unsupported texture format for depth target: "_s, *error) };
    }

    if (!m_autoPipelineLayout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createRenderPipeline: Unable to make pipeline."_s };
    auto descriptor = renderPipelineDescriptor->convertToBacking(*m_autoPipelineLayout);
    RefPtr renderPipeline = WebCore::createRenderPipeline(m_backing, descriptor);
    if (!renderPipeline)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createRenderPipeline: Unable to make pipeline."_s };

    auto vertexShaderModuleDescriptor = renderPipelineDescriptor->vertex.module->descriptor();
    std::optional<WebGPUShaderModuleDescriptor> fragmentShaderModuleDescriptor;
    bool sharesVertexFragmentShader = false;
    if (auto& fragment = renderPipelineDescriptor->fragment) {
        fragmentShaderModuleDescriptor = fragment->module->descriptor();
        sharesVertexFragmentShader = renderPipelineDescriptor->vertex.module.ptr() == fragment->module.ptr();
    }

    return GPURenderPipeline::create(renderPipeline.releaseNonNull(), renderPipelineDescriptor.uniqueAutogeneratedId(), this, WTF::move(descriptor), vertexShaderModuleDescriptor, WTF::move(fragmentShaderModuleDescriptor), sharesVertexFragmentShader);
}

void GPUDevice::createComputePipelineAsync(UniquelyAnnotatedDescriptor<GPUComputePipelineDescriptor>&& computePipelineDescriptor, CreateComputePipelineAsyncPromise&& promise)
{
    RefPtr context = scriptExecutionContext();
    if (!m_autoPipelineLayout) {
        if (context) {
            context->queueTask(TaskSource::WebGPU, [promise = WTF::move(promise)] mutable {
                promise.rejectType<IDLInterface<GPUPipelineError>>(GPUPipelineError::create(""_s, { GPUPipelineErrorReason::Internal }));
            });
        }
        return;
    }
    auto descriptor = computePipelineDescriptor->convertToBacking(*m_autoPipelineLayout);
    auto shaderModuleDescriptor = computePipelineDescriptor->compute.module->descriptor();
    WebCore::createComputePipelineAsync(m_backing, descriptor, [weakContext = WeakPtr { context }, promise = WTF::move(promise), weakThis = WeakPtr { *this }, descriptor, shaderModuleDescriptor = WTF::move(shaderModuleDescriptor), autogeneratedId = computePipelineDescriptor.uniqueAutogeneratedId()](std::expected<Ref<WebGPU::ComputePipeline>, ::WebGPU::PipelineError>&& computePipeline) mutable {
        RefPtr context = weakContext;
        if (!context)
            return;
        context->queueTask(TaskSource::WebGPU, [promise = WTF::move(promise), weakThis = WTF::move(weakThis), descriptor = WTF::move(descriptor), shaderModuleDescriptor = WTF::move(shaderModuleDescriptor), autogeneratedId, computePipeline = WTF::move(computePipeline)] mutable {
            if (computePipeline) {
                RefPtr device { weakThis };
                Ref result = GPUComputePipeline::create(WTF::move(*computePipeline), autogeneratedId, device.get(), WTF::move(descriptor), shaderModuleDescriptor);
                promise.resolve(WTF::move(result));
            } else
                promise.rejectType<IDLInterface<GPUPipelineError>>(GPUPipelineError::create(String { WTF::move(computePipeline.error().message) }, { GPUPipelineErrorReason::Validation }));
        });
    });
}

ExceptionOr<void> GPUDevice::createRenderPipelineAsync(UniquelyAnnotatedDescriptor<GPURenderPipelineDescriptor>&& renderPipelineDescriptor, CreateRenderPipelineAsyncPromise&& promise)
{
    if (renderPipelineDescriptor->fragment) {
        for (auto& colorState : borrow(renderPipelineDescriptor->fragment->targets)) {
            if (colorState) {
                if (auto error = errorValidatingSupportedFormat(colorState->format))
                    return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderBundleEncoder: Unsupported texture format for color format: "_s, *error) };
            }
        }
    }
    if (renderPipelineDescriptor->depthStencil) {
        if (auto error = errorValidatingSupportedFormat(renderPipelineDescriptor->depthStencil->format))
            return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderBundleEncoder: Unsupported texture format for color format: "_s, *error) };
    }

    if (!m_autoPipelineLayout)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createRenderBundleEncoder: Unable to make encoder."_s };

    auto descriptor = renderPipelineDescriptor->convertToBacking(*m_autoPipelineLayout);
    auto vertexShaderModuleDescriptor = renderPipelineDescriptor->vertex.module->descriptor();
    std::optional<WebGPUShaderModuleDescriptor> fragmentShaderModuleDescriptor;
    bool sharesVertexFragmentShader = false;
    if (auto& fragment = renderPipelineDescriptor->fragment) {
        fragmentShaderModuleDescriptor = fragment->module->descriptor();
        sharesVertexFragmentShader = renderPipelineDescriptor->vertex.module.ptr() == fragment->module.ptr();
    }

    RefPtr context = scriptExecutionContext();
    WebCore::createRenderPipelineAsync(m_backing, descriptor, [weakContext = WeakPtr { context }, promise = WTF::move(promise), weakThis = WeakPtr { *this }, descriptor, vertexShaderModuleDescriptor = WTF::move(vertexShaderModuleDescriptor), fragmentShaderModuleDescriptor = WTF::move(fragmentShaderModuleDescriptor), sharesVertexFragmentShader, autogeneratedId = renderPipelineDescriptor.uniqueAutogeneratedId()](std::expected<Ref<WebGPU::RenderPipeline>, ::WebGPU::PipelineError>&& renderPipeline) mutable {
        RefPtr context = weakContext;
        if (!context)
            return;
        context->queueTask(TaskSource::WebGPU, [promise = WTF::move(promise), weakThis = WTF::move(weakThis), descriptor = WTF::move(descriptor), vertexShaderModuleDescriptor = WTF::move(vertexShaderModuleDescriptor), fragmentShaderModuleDescriptor = WTF::move(fragmentShaderModuleDescriptor), sharesVertexFragmentShader, autogeneratedId, renderPipeline = WTF::move(renderPipeline)] mutable {
            if (renderPipeline) {
                RefPtr device { weakThis };
                Ref result = GPURenderPipeline::create(WTF::move(*renderPipeline), autogeneratedId, device.get(), WTF::move(descriptor), vertexShaderModuleDescriptor, WTF::move(fragmentShaderModuleDescriptor), sharesVertexFragmentShader);
                promise.resolve(WTF::move(result));
            } else
                promise.rejectType<IDLInterface<GPUPipelineError>>(GPUPipelineError::create(String { WTF::move(renderPipeline.error().message) }, { GPUPipelineErrorReason::Validation }));
        });
    });
    return { };
}

NODELETE static WebGPU::CommandEncoderDescriptor convertToBacking(const std::optional<GPUCommandEncoderDescriptor>& commandEncoderDescriptor)
{
    if (!commandEncoderDescriptor)
        return { };

    return commandEncoderDescriptor->convertToBacking();
}

ExceptionOr<Ref<GPUCommandEncoder>> GPUDevice::createCommandEncoder(std::optional<GPUCommandEncoderDescriptor>&& commandEncoderDescriptor)
{
    auto backingDescriptor = convertToBacking(commandEncoderDescriptor);
    RefPtr encoder = m_backing->createCommandEncoder(backingDescriptor);
    if (!encoder)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createCommandEncoder: Unable to make command encoder."_s };
    return GPUCommandEncoder::create(encoder.releaseNonNull(), String { WTF::move(backingDescriptor.label) }, *this);
}

ExceptionOr<Ref<GPURenderBundleEncoder>> GPUDevice::createRenderBundleEncoder(GPURenderBundleEncoderDescriptor&& renderBundleEncoderDescriptor)
{
    for (auto& colorFormat : borrow(renderBundleEncoderDescriptor.colorFormats)) {
        if (colorFormat) {
            if (auto error = errorValidatingSupportedFormat(*colorFormat))
                return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderBundleEncoder: Unsupported texture format for color format."_s, *error) };
        }
    }
    if (renderBundleEncoderDescriptor.depthStencilFormat) {
        if (auto error = errorValidatingSupportedFormat(*renderBundleEncoderDescriptor.depthStencilFormat))
            return Exception { ExceptionCode::TypeError, makeString("GPUDevice.createRenderBundleEncoder: Unsupported texture format for depth format."_s, *error) };
    }

    auto backingDescriptor = renderBundleEncoderDescriptor.convertToBacking();
    RefPtr encoder = m_backing->createRenderBundleEncoder({
        .label = backingDescriptor.label.impl(),
        .colorFormats = backingDescriptor.colorFormats.span(),
        .depthStencilFormat = backingDescriptor.depthStencilFormat,
        .sampleCount = backingDescriptor.sampleCount,
        .depthReadOnly = backingDescriptor.depthReadOnly,
        .stencilReadOnly = backingDescriptor.stencilReadOnly,
    });
    if (!encoder)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createRenderBundleEncoder: Unable to make encoder."_s };
    return GPURenderBundleEncoder::create(encoder.releaseNonNull(), String { renderBundleEncoderDescriptor.label }, *this);
}

ExceptionOr<Ref<GPUQuerySet>> GPUDevice::createQuerySet(GPUQuerySetDescriptor&& querySetDescriptor)
{
    if (querySetDescriptor.type == GPUQueryType::Timestamp) {
        if (!m_features->backing().features().contains("timestamp-query"_s))
            return Exception { ExceptionCode::TypeError, "Timestamp queries are not supported."_s };
    }

    RefPtr querySet = m_backing->createQuerySet(querySetDescriptor.convertToBacking());
    if (!querySet)
        return Exception { ExceptionCode::InvalidStateError, "GPUDevice.createQuerySet: Unable to make query set."_s };

    return GPUQuerySet::create(querySet.releaseNonNull(), querySetDescriptor, *this);
}

void GPUDevice::pushErrorScope(GPUErrorFilter errorFilter)
{
    m_backing->pushErrorScope(convertToBacking(errorFilter));
}

static Ref<GPUError> createGPUErrorFromWebGPUError(::WebGPU::Error&& error)
{
    switch (error.type) {
    case ::WebGPU::ErrorType::Validation:
        return GPUValidationError::create(WebGPUValidationError::create(String { WTF::move(error.message) }));
    case ::WebGPU::ErrorType::OutOfMemory:
        return GPUOutOfMemoryError::create(WebGPUOutOfMemoryError::create());
    case ::WebGPU::ErrorType::Internal:
        return GPUInternalError::create(WebGPUInternalError::create(String { WTF::move(error.message) }));
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void GPUDevice::popErrorScope(ErrorScopePromise&& errorScopePromise)
{
    RefPtr context = scriptExecutionContext();
    m_backing->popErrorScope([weakContext = WeakPtr { context }, promise = WTF::move(errorScopePromise)](bool success, std::optional<::WebGPU::Error>&& error) mutable {
        RefPtr context = weakContext;
        if (!context)
            return;
        context->queueTask(TaskSource::WebGPU, [promise = WTF::move(promise), success, error = WTF::move(error)] mutable {
            if (!error) {
                if (success)
                    promise.resolve(nullptr);
                else
                    promise.reject(Exception { ExceptionCode::OperationError, "popErrorScope failed"_s });
                return;
            }
            Ref gpuError = createGPUErrorFromWebGPUError(WTF::move(*error));
            promise.resolve(gpuError.ptr());
        });
    });
}

// The backing device reports uncaptured errors only while the device has uncapturederror listeners, so
// the GPU process does not send the errors that nothing would receive. Adding the first listener starts
// listening right away, so the errors of all later commands are reported. Removing the last one stops
// listening at the next microtask checkpoint, unless a listener was added by then, so that replacing
// the listeners in one turn does not stop and start again, and does not miss the errors of the commands
// issued in between. The errors of the commands issued after listening stops are not reported. The
// errors reported before still fire their events, to the listeners there are when the events fire.
void GPUDevice::eventListenersDidChange()
{
    if (hasEventListeners(eventNames().uncapturederrorEvent)) {
        listenForUncapturedErrors();
        return;
    }
    if (!m_listeningForUncapturedErrors || m_willStopListeningForUncapturedErrors)
        return;
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;
    m_willStopListeningForUncapturedErrors = true;
    context->queueMicrotask([weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->stopListeningForUncapturedErrorsIfUnused();
    });
}

void GPUDevice::listenForUncapturedErrors()
{
    if (m_listeningForUncapturedErrors)
        return;
#if PLATFORM(COCOA)
    m_listeningForUncapturedErrors = true;
    m_backing->setUncapturedErrorCallback([weakThis = WeakPtr { *this }](::WebGPU::Error&& error) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->dispatchUncapturedError(WTF::move(error));
    });
#endif
}

void GPUDevice::stopListeningForUncapturedErrorsIfUnused()
{
    m_willStopListeningForUncapturedErrors = false;
    if (!m_listeningForUncapturedErrors || hasEventListeners(eventNames().uncapturederrorEvent))
        return;
    m_listeningForUncapturedErrors = false;
    m_backing->setUncapturedErrorCallback({ });
}

void GPUDevice::dispatchUncapturedError(::WebGPU::Error&& error)
{
    if (isContextStopped())
        return;

    // https://www.w3.org/TR/webgpu/#abstract-opdef-dispatch-error
    // The backing device reports each error in order with the completions of the other device commands.
    // The tasks that fire the events and the tasks that settle the promises of those commands are queued
    // on the WebGPU task source in that order, so the page sees them in that order.
    queueTaskToDispatchEvent(*this, TaskSource::WebGPU, GPUUncapturedErrorEvent::create(WebCore::eventNames().uncapturederrorEvent, GPUUncapturedErrorEventInit { { }, createGPUErrorFromWebGPUError(WTF::move(error)) }));
}

#if ENABLE(VIDEO)
bool GPUDevice::removeExternalTextureForVideoElement(const HTMLVideoElement& element, const GPUExternalTexture& externalTexture)
{
    auto it = m_videoElementToExternalTextureMap.find(element);
    if (it == m_videoElementToExternalTextureMap.end() || it->value.get() != &externalTexture)
        return false;
    m_videoElementToExternalTextureMap.remove(it);
    return true;
}
#endif

Ref<GPUAdapterInfo> GPUDevice::adapterInfo() const
{
    return m_adapterInfo;
}


NODELETE static OptionSet<::WebGPU::ColorWrite> convertToAPI(uint32_t writeMask)
{
    auto result = OptionSet<::WebGPU::ColorWrite>::fromRaw(writeMask & webGPUColorWriteMaskAll);
    if (writeMask & ~webGPUColorWriteMaskAll)
        result.add(::WebGPU::ColorWrite::Invalid);
    return result;
}

static ::WebGPU::ProgrammableStage convertToAPI(const WebGPUProgrammableStage& stage, Vector<::WebGPU::ConstantEntry>& constantsStorage)
{
    constantsStorage = stage.constants.map([](auto& constant) {
        return ::WebGPU::ConstantEntry { .key = constant.key.impl(), .value = constant.value };
    });
    return {
        .module = stage.module,
        .entryPoint = stage.entryPoint.impl(),
        .constants = constantsStorage.span(),
    };
}

// Calls the function with the WebGPUShaderModuleDescriptor, which borrows its arrays from the stack.
template<typename Function>
static decltype(auto) withAPIDescriptor(const WebGPUShaderModuleDescriptor& descriptor, NOESCAPE Function&& function)
{
    auto hints = descriptor.hints.map([](auto& hint) {
        return ::WebGPU::ShaderModuleCompilationHint { .entryPoint = hint.key.impl(), .layout = hint.value.pipelineLayout };
    });
    return function(::WebGPU::ShaderModuleDescriptor {
        .label = descriptor.label.impl(),
        .code = descriptor.code.impl(),
        .hints = hints.span(),
    });
}

template<typename Function>
static decltype(auto) withAPIDescriptor(const WebGPUComputePipelineDescriptor& descriptor, NOESCAPE Function&& function)
{
    Vector<::WebGPU::ConstantEntry> constants;
    return function(::WebGPU::ComputePipelineDescriptor {
        .label = descriptor.label.impl(),
        .layout = descriptor.layout,
        .compute = convertToAPI(descriptor.compute, constants),
    });
}

template<typename Function>
static decltype(auto) withAPIDescriptor(const WebGPURenderPipelineDescriptor& descriptor, NOESCAPE Function&& function)
{
    Vector<::WebGPU::ConstantEntry> vertexConstants;
    auto vertexBuffers = descriptor.vertex.buffers.map([](auto& buffer) -> std::optional<::WebGPU::VertexBufferLayout> {
        if (!buffer)
            return std::nullopt;
        return ::WebGPU::VertexBufferLayout {
            .arrayStride = buffer->arrayStride,
            .stepMode = buffer->stepMode,
            .attributes = buffer->attributes.span(),
        };
    });

    std::optional<::WebGPU::DepthStencilState> depthStencil;
    if (auto& state = descriptor.depthStencil) {
        depthStencil = ::WebGPU::DepthStencilState {
            .format = state->format,
            .depthWriteEnabled = state->depthWriteEnabled,
            .depthCompare = state->depthCompare,
            .stencilFront = state->stencilFront,
            .stencilBack = state->stencilBack,
            .stencilReadMask = state->stencilReadMask.value_or(0),
            .stencilWriteMask = state->stencilWriteMask.value_or(0),
            .depthBias = state->depthBias,
            .depthBiasSlopeScale = state->depthBiasSlopeScale,
            .depthBiasClamp = state->depthBiasClamp,
        };
    }

    Vector<::WebGPU::ConstantEntry> fragmentConstants;
    Vector<std::optional<::WebGPU::ColorTargetState>> fragmentTargets;
    std::optional<::WebGPU::FragmentState> fragment;
    if (descriptor.fragment) {
        fragmentTargets = descriptor.fragment->targets.map([](auto& target) -> std::optional<::WebGPU::ColorTargetState> {
            if (!target)
                return std::nullopt;
            return ::WebGPU::ColorTargetState {
                .format = target->format,
                .blend = target->blend,
                .writeMask = convertToAPI(target->writeMask),
            };
        });
        fragment = ::WebGPU::FragmentState {
            .stage = convertToAPI(*descriptor.fragment, fragmentConstants),
            .targets = fragmentTargets.span(),
        };
    }

    return function(::WebGPU::RenderPipelineDescriptor {
        .label = descriptor.label.impl(),
        .layout = descriptor.layout,
        .vertex = {
            .stage = convertToAPI(descriptor.vertex, vertexConstants),
            .buffers = vertexBuffers.span(),
        },
        .primitive = descriptor.primitive.value_or(::WebGPU::PrimitiveState { }),
        .depthStencil = depthStencil,
        .multisample = descriptor.multisample.value_or(::WebGPU::MultisampleState { }),
        .fragment = fragment,
    });
}

RefPtr<WebGPU::ShaderModule> createShaderModule(WebGPU::Device& device, const WebGPUShaderModuleDescriptor& descriptor)
{
    return withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        return device.createShaderModule(apiDescriptor);
    });
}

RefPtr<WebGPU::ComputePipeline> createComputePipeline(WebGPU::Device& device, const WebGPUComputePipelineDescriptor& descriptor)
{
    return withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        return device.createComputePipeline(apiDescriptor);
    });
}

RefPtr<WebGPU::RenderPipeline> createRenderPipeline(WebGPU::Device& device, const WebGPURenderPipelineDescriptor& descriptor)
{
    return withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        return device.createRenderPipeline(apiDescriptor);
    });
}

void createComputePipelineAsync(WebGPU::Device& device, const WebGPUComputePipelineDescriptor& descriptor, CompletionHandler<void(std::expected<Ref<WebGPU::ComputePipeline>, ::WebGPU::PipelineError>&&)>&& callback)
{
    withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        device.createComputePipelineAsync(apiDescriptor, WTF::move(callback));
    });
}

void createRenderPipelineAsync(WebGPU::Device& device, const WebGPURenderPipelineDescriptor& descriptor, CompletionHandler<void(std::expected<Ref<WebGPU::RenderPipeline>, ::WebGPU::PipelineError>&&)>&& callback)
{
    withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        device.createRenderPipelineAsync(apiDescriptor, WTF::move(callback));
    });
}

void createComputePipelineWithPipelineLayoutFromPipelineAsync(WebGPU::Device& device, const WebGPUComputePipelineDescriptor& descriptor, const WebGPU::ComputePipeline& pipelineToReplace, CompletionHandler<void(std::expected<Ref<WebGPU::ComputePipeline>, ::WebGPU::PipelineError>&&)>&& callback)
{
    withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        device.createComputePipelineWithPipelineLayoutFromPipelineAsync(apiDescriptor, pipelineToReplace, WTF::move(callback));
    });
}

void createRenderPipelineWithPipelineLayoutFromPipelineAsync(WebGPU::Device& device, const WebGPURenderPipelineDescriptor& descriptor, const WebGPU::RenderPipeline& pipelineToReplace, CompletionHandler<void(std::expected<Ref<WebGPU::RenderPipeline>, ::WebGPU::PipelineError>&&)>&& callback)
{
    withAPIDescriptor(descriptor, [&](const auto& apiDescriptor) {
        device.createRenderPipelineWithPipelineLayoutFromPipelineAsync(apiDescriptor, pipelineToReplace, WTF::move(callback));
    });
}

}

#endif // ENABLE(WEBGPU)
