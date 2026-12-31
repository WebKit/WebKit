/*
 * Copyright (c) 2021-2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "Device.h"

#import "API.h"
#import "APIConversions.h"
#import "BindGroup.h"
#import "BindGroupLayout.h"
#import "Buffer.h"
#import "CommandBuffer.h"
#import "CommandEncoder.h"
#import "ComputePipeline.h"
#import "MetalSPI.h"
#import "PipelineLayout.h"
#import "PresentationContext.h"
#import "QuerySet.h"
#import "Queue.h"
#import "RenderBundleEncoder.h"
#import "RenderPipeline.h"
#import "Sampler.h"
#import "ShaderModule.h"
#import "Texture.h"
#import "XRSubImage.h"
#import <algorithm>
#import <notify.h>
#import <ranges>
#import <time.h>
#import <wtf/CryptographicallyRandomNumber.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WeakPtr.h>
#import <wtf/darwin/DispatchExtras.h>

#define OBJC_STRINGIFYHELPER(x) @#x
#define OBJC_STRINGIFY(x) OBJC_STRINGIFYHELPER(x)

namespace WebGPU::Metal {

struct GPUFrameCapture {
    static void captureSingleFrameIfNeeded(id<MTLDevice> captureObject)
    {
        if (enabled) {
            captureFrame(captureObject);
            enabled = false;
        }
    }

    static void registerForFrameCapture(id<MTLDevice> captureObject)
    {
        // Allow GPU frame capture "notifyutil -p com.apple.WebKit.WebGPU.CaptureFrame" when process is
        // run with __XPC_METAL_CAPTURE_ENABLED=1
        // notifyutil -s com.apple.WebKit.WebGPU.CaptureFrame 10 --> captures 10 GPUQueue.submit calls
        static std::once_flag onceFlag;
        std::call_once(onceFlag, [] {
            int captureFrameToken;
            notify_register_dispatch("com.apple.WebKit.WebGPU.CaptureFrame", &captureFrameToken, mainDispatchQueueSingleton(), ^(int token) {
                uint64_t state;
                notify_get_state(token, &state);
                maxSubmitCallsToCapture = std::max<int>(1, state);
                enabled = true;
            });

            int captureFirstFrameToken;
            notify_register_dispatch("com.apple.WebKit.WebGPU.ToggleCaptureFirstFrame", &captureFirstFrameToken, mainDispatchQueueSingleton(), ^(int) {
                captureFirstFrame = !captureFirstFrame;
            });
        });

        if (captureFirstFrame)
            captureFrame(captureObject);
    }

    NODELETE static bool shouldStopCaptureAfterSubmit()
    {
        ++submitCallsCaptured;
        auto result = submitCallsCaptured >= maxSubmitCallsToCapture;
        if (result)
            submitCallsCaptured = 0;

        return result;
    }

private:
    static void captureFrame(id<MTLDevice> captureObject)
    {
        MTLCaptureManager* captureManager = [MTLCaptureManager sharedCaptureManager];
        if ([captureManager isCapturing])
            return;

        MTLCaptureDescriptor* captureDescriptor = [[MTLCaptureDescriptor alloc] init];
        captureDescriptor.captureObject = captureObject;
        captureDescriptor.destination = MTLCaptureDestinationGPUTraceDocument;
        captureDescriptor.outputURL = [[NSFileManager.defaultManager temporaryDirectory] URLByAppendingPathComponent:[NSString stringWithFormat:@"%@.gputrace", NSUUID.UUID.UUIDString]];

        NSError *error;
        if (![captureManager startCaptureWithDescriptor:captureDescriptor error:&error])
            WTFLogAlways("Failed to start GPU frame capture at path %@, error %@", captureDescriptor.outputURL.absoluteString, error);
        else
            WTFLogAlways("Success starting GPU frame capture at path %@ - frame count = %d", captureDescriptor.outputURL.absoluteString, maxSubmitCallsToCapture);
    }

    static bool captureFirstFrame;
    static bool enabled;
    static int submitCallsCaptured;
    static int maxSubmitCallsToCapture;
};

bool GPUFrameCapture::captureFirstFrame = false;
bool GPUFrameCapture::enabled = false;
int GPUFrameCapture::submitCallsCaptured = 0;
int GPUFrameCapture::maxSubmitCallsToCapture = 1;

WTF_MAKE_TZONE_ALLOCATED_IMPL(Device);

GPUShaderValidation Device::shaderValidationState() const
{
#if ENABLE(WEBGPU_BY_DEFAULT)
    static MTLShaderValidation shaderValidationState = MTLShaderValidationDefault;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        int captureFirstFrameToken;
        notify_register_dispatch("com.apple.WebKit.WebGPU.ToggleShaderValidationState", &captureFirstFrameToken, mainDispatchQueueSingleton(), ^(int) {
            shaderValidationState = (shaderValidationState == MTLShaderValidationEnabled ? MTLShaderValidationDefault : MTLShaderValidationEnabled);
        });
    });

    return shaderValidationState;
#else
    return 0;
#endif
}

bool Device::enableEncoderTimestamps() const
{
    static bool enable = false;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        int token;
        notify_register_dispatch("com.apple.WebKit.WebGPU.EnableEncoderTimestamps", &token, mainDispatchQueueSingleton(), ^(int) {
            enable = !enable;
            WTFLogAlways("Encoder timestamps are %s", enable ? "ENABLED" : "DISABLED");
        });
    });

    return enable;
}

id<MTLCounterSampleBuffer> Device::timestampsBuffer(id<MTLCommandBuffer> commandBuffer, size_t timestampCount)
{
#if !PLATFORM(WATCHOS)
    MTLCounterSampleBufferDescriptor* sampleBufferDesc = [MTLCounterSampleBufferDescriptor new];
    sampleBufferDesc.sampleCount = timestampCount;
    sampleBufferDesc.storageMode = MTLStorageModeShared;
    sampleBufferDesc.counterSet = m_capabilities.baseCapabilities.timestampCounterSet;

    NSError* error = nil;
    id<MTLCounterSampleBuffer> buffer = [m_device newCounterSampleBufferWithDescriptor:sampleBufferDesc error:&error];
    if (error) {
        WTFLogAlways("newCounterSamplerBufferWithDescriptor failed %@", error.localizedDescription);
        return nil;
    }

    trackTimestampsBuffer(commandBuffer, buffer);

    return buffer;
#else
    UNUSED_PARAM(commandBuffer);
    UNUSED_PARAM(timestampCount);
    return nil;
#endif
}

void Device::resolveTimestampsForBuffer(id<MTLCommandBuffer> commandBuffer)
{
    if (!enableEncoderTimestamps())
        return;

    NSMutableArray<id<MTLCounterSampleBuffer>>* sampleBufferArray = [m_sampleCounterBuffers objectForKey:commandBuffer];
    if (!sampleBufferArray)
        return;

    [m_sampleCounterBuffers removeObjectForKey:commandBuffer];
    for (id<MTLCounterSampleBuffer> sampleBuffer in sampleBufferArray) {
        id<MTLBlitCommandEncoder> blitCommandEncoder = [commandBuffer blitCommandEncoder];
        auto timestampCount = sampleBuffer.sampleCount;
        id<MTLBuffer> counterDataBuffer = safeCreateBuffer(sizeof(MTLCounterResultTimestamp) * timestampCount);
        [blitCommandEncoder resolveCounters:sampleBuffer inRange:NSMakeRange(0, timestampCount) destinationBuffer:counterDataBuffer destinationOffset:0];
        [blitCommandEncoder endEncoding];
        NSMutableArray<id<MTLBuffer>>* resolvedBuffers = [m_resolvedSampleCounterBuffers objectForKey:commandBuffer];
        if (!resolvedBuffers) {
            resolvedBuffers = [NSMutableArray arrayWithObject:counterDataBuffer];
            [m_resolvedSampleCounterBuffers setObject:resolvedBuffers forKey:commandBuffer];
        } else
            [resolvedBuffers addObject:counterDataBuffer];

        [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completedCommandBuffer) {
            for (id<MTLBuffer> buffer in resolvedBuffers) {
                auto timestamps = unsafeMakeSpan(static_cast<MTLCounterResultTimestamp*>(buffer.contents), buffer.length);
                WTFLogAlways("Timestamps for buffer %@", buffer.label); // NOLINT
                for (size_t i = 0, timestampCount = buffer.length / sizeof(MTLCounterResultTimestamp); (i + 1) < timestampCount; i += 2) {
                    auto timeDifference = timestamps[i + 1].timestamp - timestamps[i].timestamp;
                    WTFLogAlways("\tencoder time %f", timeDifference / 100000.0f); // NOLINT
                }
            }
            [m_resolvedSampleCounterBuffers removeObjectForKey:completedCommandBuffer];
        }];
    }
}

bool Device::shouldStopCaptureAfterSubmit()
{
    return GPUFrameCapture::shouldStopCaptureAfterSubmit();
}

bool Device::isDestroyed() const
{
    return m_destroyed;
}

Ref<Device> Device::create(id<MTLDevice> device, RefPtr<StringImpl>&& deviceLabel, HardwareCapabilities&& capabilities, Adapter& adapter)
{
    id<MTLCommandQueue> commandQueue = [device newCommandQueueWithMaxCommandBufferCount:4096];
    if (!commandQueue)
        return Device::createInvalid(adapter);

    // See the comment in Device::setLabel() about why we're not setting the label on the MTLDevice here.

    commandQueue.label = @"Default queue";
    if (!isEmpty(deviceLabel))
        commandQueue.label = [NSString stringWithFormat:@"Default queue for device %@", createNSString(deviceLabel).get()];

    return adoptRef(*new Device(device, commandQueue, WTF::move(capabilities), adapter));
}

static uint32_t computeMaxCountForDevice(id<MTLDevice> device)
{
#if HAVE(METAL_FAMILY_9)
    if (supportsFamily(device, MTLGPUFamilyApple9))
        return 3 * GB;
#endif
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (supportsFamily(device, MTLGPUFamilyMac2))
        return 3 * GB;
ALLOW_DEPRECATED_DECLARATIONS_END
    return 2 * GB;
}

static uint32_t computeAppleGPUFamily(id<MTLDevice> device)
{
#if HAVE(METAL_FAMILY_9)
    if (supportsFamily(device, MTLGPUFamilyApple9))
        return 9;
#endif
#if HAVE(METAL_FAMILY_8)
    if (supportsFamily(device, MTLGPUFamilyApple8))
        return 8;
#endif
    if (supportsFamily(device, MTLGPUFamilyApple7))
        return 7;
    if (supportsFamily(device, MTLGPUFamilyApple6))
        return 6;
    if (supportsFamily(device, MTLGPUFamilyApple5))
        return 5;
    if (supportsFamily(device, MTLGPUFamilyApple4))
        return 4;
    return 0xFF;
}

static Ref<BufferMemoryTracker> bufferMemoryTrackerForAdapter(const Adapter& adapter)
{
    if (RefPtr instance = adapter.weakInstance())
        return instance->bufferMemoryTracker();
    return BufferMemoryTracker::create();
}

Device::Device(id<MTLDevice> device, id<MTLCommandQueue> defaultQueue, HardwareCapabilities&& capabilities, Adapter& adapter)
    : m_device(device)
    , m_defaultQueue(Queue::create(defaultQueue, adapter, *this))
    , m_xrSubImage(XRSubImage::create(*this))
    , m_capabilities(WTF::move(capabilities))
    , m_bufferHeapAllocator(BufferHeapAllocator::create(device))
    , m_argumentBufferHeapAllocator(BufferHeapAllocator::create(device))
    , m_adapter(adapter)
    , m_instance(adapter.weakInstance())
    , m_bufferMemoryTracker(bufferMemoryTrackerForAdapter(adapter))
    , m_appleGPUFamily(computeAppleGPUFamily(device))
    , m_maxVerticesPerDrawCall(computeMaxCountForDevice(device))
{
#if PLATFORM(MAC)
    m_device.shouldMaximizeConcurrentCompilation = YES;
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    auto devices = MTLCopyAllDevicesWithObserver(&m_deviceObserver, [weakThis = ThreadSafeWeakPtr { *this }](id<MTLDevice> device, MTLDeviceNotificationName) {
        RefPtr<Device> protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (RefPtr instance = protectedThis->weakInstance()) {
            instance->scheduleWork([protectedThis = WTF::move(protectedThis), device = device]() {
                if (![protectedThis->m_device isEqual:device])
                    return;
                protectedThis->loseTheDevice(WebGPU::DeviceLostReason::Unknown);
            });
        }
    });
    ALLOW_DEPRECATED_DECLARATIONS_END

#if ASSERT_ENABLED
    bool found = false;
    for (id<MTLDevice> observedDevice in devices) {
        if ([observedDevice isEqual:device]) {
            found = true;
            break;
        }
    }
    ASSERT(found);
#else
    UNUSED_VARIABLE(devices);
#endif
#endif

#if HAVE(COREVIDEO_METAL_SUPPORT)
    // This is an out-parameter which is immediately adopted below.
    SUPPRESS_UNRETAINED_LOCAL CVMetalTextureCacheRef coreVideoTextureCache;
    CVReturn result = CVMetalTextureCacheCreate(nullptr, nullptr, device, nullptr, &coreVideoTextureCache);
    ASSERT_UNUSED(result, result == kCVReturnSuccess);
    m_coreVideoTextureCache = adoptCF(coreVideoTextureCache);
#endif
    GPUFrameCapture::registerForFrameCapture(m_device);

    auto installHeapAttribution = [this](BufferHeapAllocator& allocator) {
        allocator.setHeapCreationHandler([weakThis = ThreadSafeWeakPtr { *this }](id<MTLHeap> heap) {
            if (RefPtr protectedThis = weakThis)
                protectedThis->setOwnerWithIdentity(heap);
        });
    };
    installHeapAttribution(*m_bufferHeapAllocator);
    installHeapAttribution(*m_argumentBufferHeapAllocator);

    m_placeholderBuffer = safeCreateBuffer(1, MTLStorageModeShared);
    auto desc = [MTLTextureDescriptor new];
    desc.width = 1;
    desc.height = 1;
    desc.mipmapLevelCount = 1;
    desc.pixelFormat = MTLPixelFormatBGRA8Unorm;
    desc.textureType = MTLTextureType2D;
#if PLATFORM(MAC)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    desc.storageMode = hasUnifiedMemory() ? MTLStorageModeShared : MTLStorageModeManaged;
    ALLOW_DEPRECATED_DECLARATIONS_END
#else
    desc.storageMode = MTLStorageModeShared;
#endif
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    m_placeholderTexture = [m_device newTextureWithDescriptor:desc];
    desc.pixelFormat = MTLPixelFormatDepth32Float_Stencil8;
    desc.storageMode = MTLStorageModePrivate;
    m_placeholderDepthStencilTexture = [m_device newTextureWithDescriptor:desc];
    m_sampleCounterBuffers = [NSMapTable weakToStrongObjectsMapTable];
    m_resolvedSampleCounterBuffers = [NSMapTable weakToStrongObjectsMapTable];

    m_shaderValidationEnabled = WebGPU::Metal::isShaderValidationEnabled(m_device);
}

Device::Device(Adapter& adapter)
    : m_defaultQueue(Queue::createInvalid(adapter, *this))
    , m_bufferHeapAllocator(BufferHeapAllocator::create(nil))
    , m_argumentBufferHeapAllocator(BufferHeapAllocator::create(nil))
    , m_adapter(adapter)
    , m_instance(adapter.weakInstance())
    , m_bufferMemoryTracker(bufferMemoryTrackerForAdapter(adapter))
{
    if (!m_adapter->isValid())
        makeInvalid();
}

Device::~Device()
{
    m_isLost = true;
    drainPendingShaderModules();
    drainPendingPipelines();
#if PLATFORM(MAC)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    MTLRemoveDeviceObserver(m_deviceObserver);
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
    if (m_deviceLostCallback)
        m_deviceLostCallback(WebGPU::DeviceLostReason::Destroyed, ""_s);
}

RefPtr<WebGPU::Instance> Device::instance() const
{
    return m_instance.get();
}

RefPtr<XRSubImage> Device::getXRViewSubImage(XRProjectionLayer& projectionLayer)
{
    m_xrSubImage->update(projectionLayer);
    return m_xrSubImage;
}

RefPtr<XRSubImage> Device::getXRViewSubImage() const
{
    return m_xrSubImage;
}

id<MTLTexture> Device::getXRViewSubImageDepthTexture() const
{
    if (auto subImage = getXRViewSubImage()) {
        if (RefPtr depthTexture = subImage->depthTexture())
            return depthTexture->texture();
    }

    return nil;
}

void Device::makeInvalid()
{
    m_device = nil;
    m_zeroBuffer = nil;
    m_argumentBufferSlab = nil;
    m_argumentBufferSlabOffset = 0;
    m_bufferHeapAllocator->clear();
    m_argumentBufferHeapAllocator->clear();
    protect(m_defaultQueue)->makeInvalid();
}

void Device::loseTheDevice(WebGPU::DeviceLostReason reason)
{
    m_device = nil;
    m_zeroBuffer = nil;
    m_argumentBufferSlab = nil;
    m_argumentBufferSlabOffset = 0;
    m_recycledBuffers.clear();
    m_recycledBufferBytes = 0;
    m_bufferHeapAllocator->clear();
    m_argumentBufferHeapAllocator->clear();
    m_argumentEncoderCache.clear();

    m_adapter->makeInvalid();

    // The callback sees that the device is lost.
    m_isLost = true;
    drainPendingShaderModules();
    drainPendingPipelines();
    if (m_deviceLostCallback)
        m_deviceLostCallback(reason, "Device lost."_s);

    protect(m_defaultQueue)->makeInvalid();
    // No errors are surfaced from a lost device.
    m_uncapturedErrorCallback = nullptr;
}

static void setOwnerWithIdentity(id<MTLResourceSPI> resource, auto webProcessID)
{
    if (!resource)
        return;

    if (![resource respondsToSelector:@selector(setOwnerWithIdentity:)])
        return;

    [resource setOwnerWithIdentity:webProcessID];
}

void Device::setOwnerWithIdentity(id<MTLResource> resource) const
{
    RefPtr scheduler = weakInstance();
    if (!scheduler)
        return;

    const auto& optionalWebProcessID = scheduler->webProcessID();
    if (!optionalWebProcessID)
        return;

    auto sendRight = optionalWebProcessID->sendRight();
    if (!sendRight)
        return;

    WebGPU::Metal::setOwnerWithIdentity((id<MTLResourceSPI>)resource, sendRight);
}

void Device::setOwnerWithIdentity(id<MTLHeap> heap) const
{
    RefPtr scheduler = weakInstance();
    if (!scheduler)
        return;

    const auto& optionalWebProcessID = scheduler->webProcessID();
    if (!optionalWebProcessID)
        return;

    auto sendRight = optionalWebProcessID->sendRight();
    if (!sendRight)
        return;

    WebGPU::Metal::setOwnerWithIdentity((id<MTLResourceSPI>)heap, sendRight);
}

void Device::destroy()
{
    m_destroyed = true;

    auto textures = m_textures.values();
    m_textures.clear();
    for (Ref texture : textures) {
        if (!texture->isDestroyed())
            texture->destroy();
    }

    loseTheDevice(WebGPU::DeviceLostReason::Destroyed);
}

void Device::addTexture(const Texture& texture)
{
    m_textures.add(texture);
}

Vector<WebGPU::FeatureName> Device::features() const
{
    return m_capabilities.features;
}

id<MTLTexture> Device::placeholderTexture(WebGPU::TextureFormat format) const
{
    return Texture::isDepthOrStencilFormat(format) ? m_placeholderDepthStencilTexture : m_placeholderTexture;
}

bool Device::hasFeature(WebGPU::FeatureName feature) const
{
    return m_capabilities.features.contains(feature);
}

auto Device::currentErrorScope(WebGPU::ErrorFilter type) -> Box<ErrorScope>
{
    // https://gpuweb.github.io/gpuweb/#abstract-opdef-current-error-scope

    for (auto iterator = m_errorScopeStack.rbegin(); iterator != m_errorScopeStack.rend(); ++iterator) {
        if ((*iterator)->filter == type)
            return *iterator;
    }
    return nullptr;
}

RefPtr<WebGPU::BindGroup> Device::createInvalidBindGroup()
{
    return BindGroup::createInvalid(*this);
}

RefPtr<WebGPU::BindGroupLayout> Device::createInvalidBindGroupLayout()
{
    return BindGroupLayout::createInvalid(*this);
}

RefPtr<WebGPU::Buffer> Device::createInvalidBuffer()
{
    return Buffer::createInvalid(*this);
}

RefPtr<WebGPU::CommandBuffer> Device::createInvalidCommandBuffer()
{
    return CommandBuffer::createInvalid(*this);
}

RefPtr<WebGPU::CommandEncoder> Device::createInvalidCommandEncoder()
{
    return CommandEncoder::createInvalid(*this);
}

RefPtr<WebGPU::ComputePipeline> Device::createInvalidComputePipeline()
{
    return ComputePipeline::createInvalid(*this);
}

RefPtr<WebGPU::PipelineLayout> Device::createInvalidPipelineLayout()
{
    return PipelineLayout::createInvalid(*this);
}

RefPtr<WebGPU::QuerySet> Device::createInvalidQuerySet()
{
    return QuerySet::createInvalid(*this);
}

RefPtr<WebGPU::RenderBundleEncoder> Device::createInvalidRenderBundleEncoder(RefPtr<StringImpl>&& error)
{
    return RenderBundleEncoder::createInvalid(*this, createNSString(error).get());
}

RefPtr<WebGPU::RenderPipeline> Device::createInvalidRenderPipeline()
{
    return RenderPipeline::createInvalid(*this);
}

RefPtr<WebGPU::Sampler> Device::createInvalidSampler()
{
    return Sampler::createInvalid(*this);
}

RefPtr<WebGPU::ShaderModule> Device::createInvalidShaderModule()
{
    return ShaderModule::createInvalid(*this);
}

RefPtr<WebGPU::Texture> Device::createInvalidTexture()
{
    return Texture::createInvalid(*this);
}

void Device::dispatchUncapturedError(WebGPU::Error&& error)
{
    // https://www.w3.org/TR/webgpu/#abstract-opdef-dispatch-error
    if (m_isLost)
        return;

    if (RefPtr callback = m_uncapturedErrorCallback)
        callback->run(WTF::move(error));
}

void Device::reportUncapturedValidationError(RefPtr<StringImpl>&& message)
{
    if (m_supressAllErrors || m_isLost)
        return;
    dispatchUncapturedError(WebGPU::Error { WebGPU::ErrorType::Validation, WTF::move(message) });
}

void Device::completeReadyPendingShaderModules()
{
    while (!m_pendingShaderModules.isEmpty()) {
        RefPtr shaderModule = m_pendingShaderModules.first();
        if (!shaderModule) {
            m_pendingShaderModules.takeFirst();
            continue;
        }
        if (!shaderModule->hasCompletedPendingCheck())
            break;
        m_pendingShaderModules.takeFirst();
        shaderModule->ensureCompiled();
    }
}

void Device::drainPendingShaderModules()
{
    while (!m_pendingShaderModules.isEmpty()) {
        if (RefPtr shaderModule = m_pendingShaderModules.takeFirst())
            shaderModule->ensureCompiled();
    }
}

void Device::registerPendingComputePipeline(ComputePipeline& pipeline)
{
    m_pendingComputePipelines.append(ThreadSafeWeakPtr<ComputePipeline> { pipeline });
}

void Device::registerPendingRenderPipeline(RenderPipeline& pipeline)
{
    m_pendingRenderPipelines.append(ThreadSafeWeakPtr<RenderPipeline> { pipeline });
}

void Device::completeReadyPendingPipelines()
{
    while (!m_pendingComputePipelines.isEmpty()) {
        RefPtr pipeline = m_pendingComputePipelines.first();
        if (!pipeline) {
            m_pendingComputePipelines.takeFirst();
            continue;
        }
        if (!pipeline->isPipelineStateReady())
            break;
        m_pendingComputePipelines.takeFirst();
        pipeline->ensureCompiled();
    }
    while (!m_pendingRenderPipelines.isEmpty()) {
        RefPtr pipeline = m_pendingRenderPipelines.first();
        if (!pipeline) {
            m_pendingRenderPipelines.takeFirst();
            continue;
        }
        if (!pipeline->isPipelineStateReady())
            break;
        m_pendingRenderPipelines.takeFirst();
        pipeline->ensureCompiled();
    }
}

void Device::drainPendingPipelines()
{
    while (!m_pendingComputePipelines.isEmpty()) {
        if (RefPtr pipeline = m_pendingComputePipelines.takeFirst())
            pipeline->ensureCompiled();
    }
    while (!m_pendingRenderPipelines.isEmpty()) {
        if (RefPtr pipeline = m_pendingRenderPipelines.takeFirst())
            pipeline->ensureCompiled();
    }
}

std::unique_ptr<PendingPipelineErrorState> Device::reservePendingPipelineErrorState()
{
    auto state = makeUnique<PendingPipelineErrorState>();
    state->suppressErrors = m_supressAllErrors;
    if (!m_supressAllErrors && !m_isLost) {
        if (auto validationScope = currentErrorScope(WebGPU::ErrorFilter::Validation)) {
            state->validationOperationIndex = validationScope->nextOperationIndex++;
            ++validationScope->pendingAsyncOperations;
            state->validationScope = WTF::move(validationScope);
        }
        if (auto outOfMemoryScope = currentErrorScope(WebGPU::ErrorFilter::OutOfMemory)) {
            state->outOfMemoryOperationIndex = outOfMemoryScope->nextOperationIndex++;
            ++outOfMemoryScope->pendingAsyncOperations;
            state->outOfMemoryScope = WTF::move(outOfMemoryScope);
        }
    }
    return state;
}

void Device::resolvePendingPipelineErrorState(std::unique_ptr<PendingPipelineErrorState>&& state, std::optional<RefPtr<StringImpl>>&& validationError, std::optional<RefPtr<StringImpl>>&& outOfMemoryError)
{
    if (!state)
        return;

    if (!state->suppressErrors && !m_isLost) {
        if (outOfMemoryError) {
            if (state->outOfMemoryScope)
                state->outOfMemoryScope->recordErrorAt(state->outOfMemoryOperationIndex, WebGPU::ErrorType::OutOfMemory, WTF::move(*outOfMemoryError));
            else
                dispatchUncapturedError(WebGPU::Error { WebGPU::ErrorType::OutOfMemory, WTF::move(*outOfMemoryError) });
        }
        if (validationError) {
            if (state->validationScope)
                state->validationScope->recordErrorAt(state->validationOperationIndex, WebGPU::ErrorType::Validation, WTF::move(*validationError));
            else
                reportUncapturedValidationError(WTF::move(*validationError));
        }
    }

    if (state->validationScope)
        state->validationScope->completeAsyncOperation(m_isLost);
    if (state->outOfMemoryScope)
        state->outOfMemoryScope->completeAsyncOperation(m_isLost);
}

void Device::generateAValidationError(NSString * message)
{
    generateAValidationError(StringImpl::create(message));
}

void Device::generateAValidationError(RefPtr<StringImpl>&& message)
{
    if (m_supressAllErrors || m_isLost)
        return;

    // https://gpuweb.github.io/gpuweb/#abstract-opdef-generate-a-validation-error
    if (auto scope = currentErrorScope(WebGPU::ErrorFilter::Validation)) {
        scope->recordErrorAt(scope->nextOperationIndex++, WebGPU::ErrorType::Validation, WTF::move(message));
        return;
    }

    drainPendingShaderModules();
    drainPendingPipelines();
    dispatchUncapturedError(WebGPU::Error { WebGPU::ErrorType::Validation, WTF::move(message) });
}

void Device::generateAnOutOfMemoryError(RefPtr<StringImpl>&& message)
{
    if (m_supressAllErrors || m_isLost)
        return;

    // https://gpuweb.github.io/gpuweb/#abstract-opdef-generate-an-out-of-memory-error

    if (auto scope = currentErrorScope(WebGPU::ErrorFilter::OutOfMemory)) {
        scope->recordErrorAt(scope->nextOperationIndex++, WebGPU::ErrorType::OutOfMemory, WTF::move(message));
        return;
    }

    drainPendingShaderModules();
    drainPendingPipelines();
    dispatchUncapturedError(WebGPU::Error { WebGPU::ErrorType::OutOfMemory, WTF::move(message) });
}

void Device::generateAnInternalError(RefPtr<StringImpl>&& message)
{
    if (m_supressAllErrors || m_isLost)
        return;

    // https://gpuweb.github.io/gpuweb/#abstract-opdef-generate-an-internal-error

    if (auto scope = currentErrorScope(WebGPU::ErrorFilter::Internal)) {
        scope->recordErrorAt(scope->nextOperationIndex++, WebGPU::ErrorType::Internal, WTF::move(message));
        return;
    }

    drainPendingShaderModules();
    drainPendingPipelines();
    dispatchUncapturedError(WebGPU::Error { WebGPU::ErrorType::Internal, WTF::move(message) });
}

id<MTLBuffer> Device::newBufferWithBytes(const void* pointer, size_t length, MTLResourceOptions options, bool skipAttribution) const
{
    if (length && BufferHeapAllocator::isCPUWritable(options) && BufferHeapAllocator::isHeapEligible(options)) {
        if (id<MTLBuffer> buffer = m_bufferHeapAllocator->createBuffer(length, options, BufferHeapAllocator::ZeroInitialize::No); buffer.contents) {
            auto destination = unsafeMakeSpan(static_cast<uint8_t*>(buffer.contents), buffer.length);
            memcpySpan(destination.first(length), unsafeMakeSpan(static_cast<const uint8_t*>(pointer), length));
            if (buffer.length > length)
                memsetSpan(destination.subspan(length), 0);
            if (!skipAttribution && !buffer.heap)
                setOwnerWithIdentity(buffer);
            return buffer;
        }
    }

    id<MTLBuffer> buffer = [m_device newBufferWithBytes:pointer length:length options:options];
    if (!skipAttribution)
        setOwnerWithIdentity(buffer);
    return buffer;
}

id<MTLBuffer> Device::newBufferWithBytesNoCopy(void* pointer, size_t length, MTLResourceOptions options, bool skipAttribution) const
{
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    // MTLSimDevice requires page-aligned Mach VM memory for newBufferWithBytesNoCopy.
    return newBufferWithBytes(pointer, length, options, skipAttribution);
#else
    id<MTLBuffer> buffer = [m_device newBufferWithBytesNoCopy:pointer length:length options:options deallocator:nil];
    if (!skipAttribution)
        setOwnerWithIdentity(buffer);
    return buffer;
#endif
}

id<MTLTexture> Device::newTextureWithDescriptor(MTLTextureDescriptor *textureDescriptor, IOSurfaceRef ioSurface, NSUInteger plane) const
{
    id<MTLTexture> texture = ioSurface ? [m_device newTextureWithDescriptor:textureDescriptor iosurface:ioSurface plane:plane] : [m_device newTextureWithDescriptor:textureDescriptor];
    setOwnerWithIdentity(texture);
    return texture;
}

void Device::captureFrameIfNeeded() const
{
    GPUFrameCapture::captureSingleFrameIfNeeded(m_device);
}

std::optional<bool> Device::validatePopErrorScope() const
{
    if (m_isLost)
        return true;

    if (m_errorScopeStack.isEmpty())
        return false;

    return std::nullopt;
}

Ref<WebGPU::Queue> Device::queue()
{
    return m_defaultQueue;
}

void Device::pauseAllErrorReporting(bool pause)
{
    pauseErrorReporting(pause);
}

void Device::popErrorScope(CompletionHandler<void(bool, std::optional<WebGPU::Error>&&)>&& callback)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudevice-poperrorscope

    if (auto success = validatePopErrorScope()) {
        // A lost device completes as a scope without errors.
        callback(*success, std::nullopt);
        return;
    }

    auto scope = m_errorScopeStack.takeLast();
    if (scope->pendingAsyncOperations) {
        scope->popCallback = WTF::move(callback);
        return;
    }

    if (RefPtr inst = weakInstance()) {
        inst->scheduleWork([scope = WTF::move(scope), callback = WTF::move(callback)]() mutable {
            bool caughtNoError = !scope->error;
            callback(caughtNoError, WTF::move(scope->error));
        });
    } else
        callback(true, std::nullopt);
}

void Device::pushErrorScope(WebGPU::ErrorFilter filter)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudevice-pusherrorscope

    m_errorScopeStack.append(Box<ErrorScope>::create(filter));
}

void Device::resolveDeviceLostPromise(CompletionHandler<void(WebGPU::DeviceLostReason, RefPtr<StringImpl>&&)>&& callback)
{
    if (m_deviceLostCallback)
        m_deviceLostCallback(WebGPU::DeviceLostReason::Destroyed, ""_s);

    m_deviceLostCallback = WTF::move(callback);
    if (m_isLost)
        loseTheDevice(WebGPU::DeviceLostReason::Destroyed);
    else if (!m_adapter->isValid())
        loseTheDevice(WebGPU::DeviceLostReason::Unknown);
}

void Device::setUncapturedErrorCallback(Function<void(WebGPU::Error&&)>&& callback)
{
    drainPendingShaderModules();
    drainPendingPipelines();
    // A lost device reports no errors, so it does not keep the callback.
    if (!callback || m_isLost) {
        m_uncapturedErrorCallback = nullptr;
        return;
    }
    m_uncapturedErrorCallback = createSharedTask<void(WebGPU::Error&&)>(WTF::move(callback));
}

void Device::setLabel(RefPtr<StringImpl>&&)
{
    // Because MTLDevices are process-global, we can't set the label on it, because 2 contexts' labels would fight each other.
}

const std::optional<const MachSendRight> Device::webProcessID() const
{
    RefPtr scheduler = weakInstance();
    return scheduler ? scheduler->webProcessID() : std::nullopt;
}

id<MTLBuffer> Device::dispatchCallBuffer()
{
    if (!m_device)
        return nil;

    if (!m_dispatchCallBuffer)
        m_dispatchCallBuffer = safeCreateBuffer(sizeof(MTLDispatchThreadgroupsIndirectArguments), MTLStorageModePrivate);
    return m_dispatchCallBuffer;
}

id<MTLComputePipelineState> Device::dispatchCallPipelineState(id<MTLFunction> function)
{
    if (!m_device)
        return nil;

    if (!m_dispatchCallPipelineState) {
        NSError* error = nil;
        m_dispatchCallPipelineState = [m_device newComputePipelineStateWithFunction:function error:&error];
        if (error)
            WTFLogAlways("Metal code failure: %@", error);
    }
    return m_dispatchCallPipelineState;
}

static MTLRenderPipelineDescriptor* vertexOnlyRenderPipelineDescriptor(id<MTLFunction> vertexFunction, NSUInteger rasterSampleCount)
{
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = [MTLRenderPipelineDescriptor new];
    mtlRenderPipelineDescriptor.vertexFunction = vertexFunction;
    mtlRenderPipelineDescriptor.rasterizationEnabled = false;
    mtlRenderPipelineDescriptor.rasterSampleCount = rasterSampleCount;
    mtlRenderPipelineDescriptor.fragmentFunction = nil;
    mtlRenderPipelineDescriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassPoint;
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    // MTLSimDevice advertises Apple2 (supportsRenderPassWithoutRenderTarget = NO), so Metal
    // validation requires at least one attachment pixelFormat even with rasterizationEnabled = NO.
    mtlRenderPipelineDescriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
#endif
    return mtlRenderPipelineDescriptor;
}

id<MTLRenderPipelineState> Device::indexBufferClampPipeline(MTLIndexType indexType, NSUInteger rasterSampleCount)
{
    if (!m_device)
        return nil;

    bool isUint16 = indexType == MTLIndexTypeUInt16;
    id<MTLRenderPipelineState> result = isUint16 ? (rasterSampleCount > 1 ? m_indexBufferClampUshortPSOMS : m_indexBufferClampUshortPSO) : (rasterSampleCount > 1 ? m_indexBufferClampUintPSOMS : m_indexBufferClampUintPSO);
    if (result)
        return result;

    static id<MTLFunction> function = nil;
    static id<MTLFunction> functionUshort = nil;
    NSError *error = nil;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&, &device = m_device] {
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        /* NOLINT */ id<MTLLibrary> library = [device newLibraryWithSource:@R"(
#define vertexCount 0
#define primitiveRestart 1
#define indexCountMinusOne 2
    using namespace metal;
    )"  OBJC_STRINGIFY(WEBKIT_DRAW_INDEXED_INDIRECT_STRUCT_TYPE)   @R"(
    [[vertex]] void vsUshortIndexClamp(device const ushort* indexBuffer [[buffer(0)]], device WebKitMTLDrawIndexedPrimitivesIndirectArguments& wkindexedOutput [[buffer(1)]], const constant uint* data [[buffer(2)]], uint indexId [[vertex_id]])
    {
        device MTLDrawIndexedPrimitivesIndirectArguments& indexedOutput = wkindexedOutput.args;
        ushort indexBufferValue = indexBuffer[min(indexId, data[indexCountMinusOne])];
        // MSL promotes ushort + ushort to int. Truncate so that the strip restart index 0xFFFF
        // wraps to 0 and is not treated as out of bounds.
        uint vertexIndex = uint(ushort(data[primitiveRestart] + indexBufferValue));
        if (addsat(vertexIndex, indexedOutput.baseVertex) >= data[vertexCount] + data[primitiveRestart]) {
            indexedOutput.indexCount = 0u;
            indexedOutput.instanceCount = 0u;
            indexedOutput.indexStart = 0u;
            indexedOutput.baseVertex = 0u;
            indexedOutput.baseInstance = 0u;
            wkindexedOutput.lostOrOOBRead = 1;
        }
    }
    [[vertex]] void vsUintIndexClamp(device const uint* indexBuffer [[buffer(0)]], device WebKitMTLDrawIndexedPrimitivesIndirectArguments& wkindexedOutput [[buffer(1)]], const constant uint* data [[buffer(2)]], uint indexId [[vertex_id]])
    {
        device MTLDrawIndexedPrimitivesIndirectArguments& indexedOutput = wkindexedOutput.args;
        uint indexBufferValue = indexBuffer[min(indexId, data[indexCountMinusOne])];
        uint vertexIndex = data[primitiveRestart] + indexBufferValue;
        if (addsat(vertexIndex, indexedOutput.baseVertex) >= data[vertexCount] + data[primitiveRestart]) {
            indexedOutput.indexCount = 0u;
            indexedOutput.instanceCount = 0u;
            indexedOutput.indexStart = 0u;
            indexedOutput.baseVertex = 0u;
            indexedOutput.baseInstance = 0u;
            wkindexedOutput.lostOrOOBRead = 1;
        }
    })" /* NOLINT */ options:options error:&error];
        if (error)
            WTFLogAlways("%@", error);

        function = [library newFunctionWithName:@"vsUintIndexClamp"];
        functionUshort = [library newFunctionWithName:@"vsUshortIndexClamp"];
    });

    RELEASE_ASSERT(function && functionUshort);
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = vertexOnlyRenderPipelineDescriptor(isUint16 ? functionUshort : function, rasterSampleCount);

    if (isUint16) {
        if (rasterSampleCount > 1)
            result = m_indexBufferClampUshortPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_indexBufferClampUshortPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    } else {
        if (rasterSampleCount > 1)
            result = m_indexBufferClampUintPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_indexBufferClampUintPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    }

    if (error) {
        WTFLogAlways("%@", error);
        return nil;
    }
    return result;
}

id<MTLRenderPipelineState> Device::indexedIndirectBufferClampPipeline(NSUInteger rasterSampleCount)
{
    if (!m_device)
        return nil;

    id<MTLRenderPipelineState> result = rasterSampleCount > 1 ? m_indexedIndirectBufferClampPSOMS : m_indexedIndirectBufferClampPSO;
    if (result)
        return result;

    static id<MTLFunction> function = [&] {
        NSError *error = nil;
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        /* NOLINT */ id<MTLLibrary> library = [m_device newLibraryWithSource:[NSString stringWithFormat:@R"(
    using namespace metal;
    )"  OBJC_STRINGIFY(WEBKIT_DRAW_INDIRECT_STRUCT_TYPE)   @R"(
    )"  OBJC_STRINGIFY(WEBKIT_DRAW_INDEXED_INDIRECT_STRUCT_TYPE)   @R"(
    [[vertex]] void vsIndexedIndirect(device const MTLDrawIndexedPrimitivesIndirectArguments& input [[buffer(0)]], device WebKitMTLDrawIndexedPrimitivesIndirectArguments& wkindexedOutput [[buffer(1)]], device WebKitMTLDrawPrimitivesIndirectArguments& wkoutput [[buffer(2)]], const constant uint* indexBufferCount [[buffer(3)]])
    {
        device MTLDrawPrimitivesIndirectArguments& output = wkoutput.args;
        device MTLDrawIndexedPrimitivesIndirectArguments& indexedOutput = wkindexedOutput.args;
        bool lostCondition = input.indexCount > %u || input.instanceCount > %u || madsat(input.indexCount, input.instanceCount, 0u) > %u;
        bool condition = lostCondition
            || addsat(input.indexCount, input.indexStart) > indexBufferCount[0]
            || input.indexStart >= indexBufferCount[0]
            || addsat(input.instanceCount, input.baseInstance) > indexBufferCount[1]
            || input.baseInstance >= indexBufferCount[1];

        indexedOutput.indexCount = metal::select(input.indexCount, 0u, condition);
        indexedOutput.instanceCount = input.instanceCount;
        indexedOutput.indexStart = metal::select(input.indexStart, 0u, condition);
        indexedOutput.baseVertex = input.baseVertex;
        indexedOutput.baseInstance = input.baseInstance;

        output.vertexCount = metal::select(input.indexCount, 0u, condition);
        output.instanceCount = 1;
        output.vertexStart = input.indexStart;
        output.baseInstance = 0;
        if (lostCondition)
            wkoutput.lostOrOOBRead = 1;
    })", m_maxVerticesPerDrawCall, m_maxVerticesPerDrawCall, m_maxVerticesPerDrawCall] /* NOLINT */ options:options error:&error];
        if (error)
            WTFLogAlways("%@", error);

        return [library newFunctionWithName:@"vsIndexedIndirect"];
    }();

    RELEASE_ASSERT(function);
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = vertexOnlyRenderPipelineDescriptor(function, rasterSampleCount);

    NSError *error = nil;
    if (rasterSampleCount > 1)
        result = m_indexedIndirectBufferClampPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    else
        result = m_indexedIndirectBufferClampPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];

    if (error) {
        WTFLogAlways("%@", error);
        return nil;
    }
    return result;
}

id<MTLRenderPipelineState> Device::indirectBufferClampPipeline(NSUInteger rasterSampleCount)
{
    if (!m_device)
        return nil;

    id<MTLRenderPipelineState> result = rasterSampleCount > 1 ? m_indirectBufferClampPSOMS : m_indirectBufferClampPSO;
    if (result)
        return result;

    static id<MTLFunction> function = nil;
    NSError *error = nil;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&, &device = m_device, maxVerticesPerDrawCall = m_maxVerticesPerDrawCall] {
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        /* NOLINT */ id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithFormat:@R"(
    using namespace metal;
    )"  OBJC_STRINGIFY(WEBKIT_DRAW_INDIRECT_STRUCT_TYPE)   @R"(
    [[vertex]] void vsIndirect(device const MTLDrawPrimitivesIndirectArguments& input [[buffer(0)]], device WebKitMTLDrawPrimitivesIndirectArguments& wkoutput [[buffer(1)]], const constant uint* minCounts [[buffer(2)]])
    {
        device MTLDrawPrimitivesIndirectArguments& output = wkoutput.args;
        bool lostCondition = input.vertexCount > %u || input.instanceCount > %u || madsat(input.vertexCount, input.instanceCount, 0u) > %u;
        bool vertexCondition = lostCondition
            || addsat(input.vertexCount, input.vertexStart) > minCounts[0]
            || input.vertexStart >= minCounts[0];
        bool instanceCondition = addsat(input.baseInstance, input.instanceCount) > minCounts[1] || input.baseInstance >= minCounts[1];
        auto minVertexCountMinusVertexStart = minCounts[0] > input.vertexStart ? (minCounts[0] - input.vertexStart) : 0u;
        output.vertexCount = metal::select(input.vertexCount, minVertexCountMinusVertexStart, vertexCondition);
        auto minInstanceCountMinusInstanceStart = minCounts[1] > input.baseInstance ? (minCounts[1] - input.baseInstance) : 0u;
        output.instanceCount = metal::select(input.instanceCount, minInstanceCountMinusInstanceStart, instanceCondition);
        output.vertexStart = input.vertexStart;
        output.baseInstance = input.baseInstance;
        if (lostCondition)
            wkoutput.lostOrOOBRead = 1;
    })", maxVerticesPerDrawCall, maxVerticesPerDrawCall, maxVerticesPerDrawCall] /* NOLINT */ options:options error:&error];
        if (error)
            WTFLogAlways("%@", error);

        function = [library newFunctionWithName:@"vsIndirect"];
    });

    RELEASE_ASSERT(function);
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = vertexOnlyRenderPipelineDescriptor(function, rasterSampleCount);

    if (rasterSampleCount > 1)
        result = m_indirectBufferClampPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    else
        result = m_indirectBufferClampPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];

    if (error) {
        WTFLogAlways("%@", error);
        return nil;
    }
    return result;
}

id<MTLRenderPipelineState> Device::icbIndirectEncodePipeline(bool isIndexed, MTLIndexType indexType, NSUInteger rasterSampleCount)
{
    if (!m_device)
        return nil;

    bool isUint16 = indexType == MTLIndexTypeUInt16;
    id<MTLRenderPipelineState> result;
    if (!isIndexed)
        result = rasterSampleCount > 1 ? m_icbIndirectEncodeDrawPSOMS : m_icbIndirectEncodeDrawPSO;
    else
        result = isUint16 ? (rasterSampleCount > 1 ? m_icbIndirectEncodeUshortPSOMS : m_icbIndirectEncodeUshortPSO) : (rasterSampleCount > 1 ? m_icbIndirectEncodeUintPSOMS : m_icbIndirectEncodeUintPSO);
    if (result)
        return result;

    NSError *error = nil;
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = vertexOnlyRenderPipelineDescriptor(icbIndirectEncodeFunction(isIndexed, indexType), rasterSampleCount);

    if (!isIndexed) {
        if (rasterSampleCount > 1)
            result = m_icbIndirectEncodeDrawPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_icbIndirectEncodeDrawPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    } else if (isUint16) {
        if (rasterSampleCount > 1)
            result = m_icbIndirectEncodeUshortPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_icbIndirectEncodeUshortPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    } else {
        if (rasterSampleCount > 1)
            result = m_icbIndirectEncodeUintPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_icbIndirectEncodeUintPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    }

    if (error) {
        WTFLogAlways("%@", error);  // NOLINT
        return nil;
    }
    return result;
}

// Encodes an indirect draw into an ICB slot on the GPU, reading the draw counts from the args buffer
// (clamped shadow args, or the app's raw buffer when no clamping is required) at executeBundles() time.
id<MTLFunction> Device::icbIndirectEncodeFunction(bool isIndexed, MTLIndexType indexType)
{
    static id<MTLFunction> functionDraw = nil;
    static id<MTLFunction> functionIndexedUint = nil;
    static id<MTLFunction> functionIndexedUshort = nil;
    NSError *error = nil;
    static std::once_flag onceFlag;
    // The shader below hardcodes [[buffer(1)]] for the ICB container to match bufferIndexForICBContainer().
    RELEASE_ASSERT(bufferIndexForICBContainer() == 1);
    std::call_once(onceFlag, [&, &device = m_device] {
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        /* NOLINT */ id<MTLLibrary> library = [device newLibraryWithSource:@R"(
    using namespace metal;
    struct ICBContainer {
        device uint* outOfBoundsRead [[ id(0) ]];
        command_buffer commandBuffer [[ id(1) ]];
    };

    static_assert(sizeof(primitive_type) == sizeof(uint32_t), "API assumes primitive type is sizeof uint32_t");

    // slotData[0] = ICB slot index, slotData[1] = primitive_type.
    [[vertex]] void vsICBIndirectDraw(device const MTLDrawPrimitivesIndirectArguments& args [[buffer(0)]],
        device ICBContainer *icb_container [[buffer(1)]],
        const constant uint* slotData [[buffer(2)]])
    {
        render_command cmd(icb_container->commandBuffer, slotData[0]);
        cmd.draw_primitives(static_cast<primitive_type>(slotData[1]),
            args.vertexStart,
            args.vertexCount,
            args.instanceCount,
            args.baseInstance);
    }

    // slotData[2] = index buffer element offset.
    [[vertex]] void vsICBIndirectIndexedUint(device const MTLDrawIndexedPrimitivesIndirectArguments& args [[buffer(0)]],
        device ICBContainer *icb_container [[buffer(1)]],
        device uint* indexBuffer [[buffer(2)]],
        const constant uint* slotData [[buffer(3)]])
    {
        render_command cmd(icb_container->commandBuffer, slotData[0]);
        device uint* indexBufferBase = indexBuffer + slotData[2] + args.indexStart;
        cmd.draw_indexed_primitives(static_cast<primitive_type>(slotData[1]),
            args.indexCount,
            indexBufferBase,
            args.instanceCount,
            args.baseVertex,
            args.baseInstance);
    }

    [[vertex]] void vsICBIndirectIndexedUshort(device const MTLDrawIndexedPrimitivesIndirectArguments& args [[buffer(0)]],
        device ICBContainer *icb_container [[buffer(1)]],
        device ushort* indexBuffer [[buffer(2)]],
        const constant uint* slotData [[buffer(3)]])
    {
        render_command cmd(icb_container->commandBuffer, slotData[0]);
        device ushort* indexBufferBase = indexBuffer + slotData[2] + args.indexStart;
        cmd.draw_indexed_primitives(static_cast<primitive_type>(slotData[1]),
            args.indexCount,
            indexBufferBase,
            args.instanceCount,
            args.baseVertex,
            args.baseInstance);
    })" /* NOLINT */ options:options error:&error];
        if (error)
            WTFLogAlways("%@", error);  // NOLINT

        functionDraw = [library newFunctionWithName:@"vsICBIndirectDraw"];
        functionIndexedUint = [library newFunctionWithName:@"vsICBIndirectIndexedUint"];
        functionIndexedUshort = [library newFunctionWithName:@"vsICBIndirectIndexedUshort"];
    });

    RELEASE_ASSERT(functionDraw && functionIndexedUint && functionIndexedUshort);
    if (!isIndexed)
        return functionDraw;
    return indexType == MTLIndexTypeUInt16 ? functionIndexedUshort : functionIndexedUint;
}

id<MTLRenderPipelineState> Device::icbCommandClampPipeline(MTLIndexType indexType, NSUInteger rasterSampleCount)
{
    if (!m_device)
        return nil;

    bool isUint16 = indexType == MTLIndexTypeUInt16;
    id<MTLRenderPipelineState> result = isUint16 ? (rasterSampleCount > 1 ? m_icbCommandClampUshortPSOMS : m_icbCommandClampUshortPSO) : (rasterSampleCount > 1 ? m_icbCommandClampUintPSOMS : m_icbCommandClampUintPSO);
    if (result)
        return result;

    NSError *error = nil;
    MTLRenderPipelineDescriptor* mtlRenderPipelineDescriptor = vertexOnlyRenderPipelineDescriptor(icbCommandClampFunction(indexType), rasterSampleCount);

    if (isUint16) {
        if (rasterSampleCount > 1)
            result = m_icbCommandClampUshortPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_icbCommandClampUshortPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    } else {
        if (rasterSampleCount > 1)
            result = m_icbCommandClampUintPSOMS = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
        else
            result = m_icbCommandClampUintPSO = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    }

    if (error) {
        WTFLogAlways("%@", error);
        return nil;
    }
    return result;
}

int Device::bufferIndexForICBContainer() const
{
#define DEVICE_BUFFER_INDEX_FOR_ICB_CONTAINER 1
    return DEVICE_BUFFER_INDEX_FOR_ICB_CONTAINER;
}

id<MTLFunction> Device::icbCommandClampFunction(MTLIndexType indexType)
{
    static id<MTLFunction> function = nil;
    static id<MTLFunction> functionUshort = nil;
    NSError *error = nil;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&, &device = m_device] {
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        /* NOLINT */ id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithFormat:@R"(
    using namespace metal;
    struct ICBContainer {
        device uint* outOfBoundsRead [[ id(0) ]];
        command_buffer commandBuffer [[ id(1) ]];
    };
    struct IndexDataUshort {
        uint64_t renderCommand { 0 };
        uint32_t minVertexCount { UINT_MAX };
        uint32_t minInstanceCount { UINT_MAX };
        device ushort* indexBuffer;
        uint32_t indexBufferElementCountMinusOne;
        uint32_t indexCount { 0 };
        uint32_t instanceCount { 0 };
        uint32_t firstIndex { 0 };
        uint32_t baseVertex { 0 };
        uint32_t baseInstance { 0 };
        primitive_type primitiveType { primitive_type::triangle };
    };
    struct IndexDataUint {
        uint64_t renderCommand { 0 };
        uint32_t minVertexCount { UINT_MAX };
        uint32_t minInstanceCount { UINT_MAX };
        device uint* indexBuffer;
        uint32_t indexBufferElementCountMinusOne;
        uint32_t indexCount { 0 };
        uint32_t instanceCount { 0 };
        uint32_t firstIndex { 0 };
        uint32_t baseVertex { 0 };
        uint32_t baseInstance { 0 };
        primitive_type primitiveType { primitive_type::triangle };
    };

    static_assert(sizeof(primitive_type) == sizeof(uint32_t), "API assumes primitive type is sizeof uint32_t");
    static_assert(sizeof(IndexDataUshort) == %lu, "sizeof(IndexDataUshort) in shader mismatches the API size");
    static_assert(sizeof(IndexDataUint) == %lu, "sizeof(IndexDataUint) in shader mismatches the API size");

    [[vertex]] void vsICB(device const IndexDataUint* indexData [[buffer(0)]],
        device ICBContainer *icb_container [[buffer()" OBJC_STRINGIFY(DEVICE_BUFFER_INDEX_FOR_ICB_CONTAINER) @R"()]],
        uint indexId [[vertex_id]])
    {
        device const IndexDataUint& data = *indexData;
        uint32_t k = (data.primitiveType == primitive_type::triangle_strip || data.primitiveType == primitive_type::line_strip) ? 1 : 0;
        uint32_t indexBufferValue = data.indexBuffer[min(data.indexBufferElementCountMinusOne, indexId + data.firstIndex)];
        uint32_t vertexIndex = indexBufferValue + k;
        if (addsat(vertexIndex, data.baseVertex) >= data.minVertexCount + k) {
            *icb_container->outOfBoundsRead = 1;
            render_command cmd(icb_container->commandBuffer, data.renderCommand);
            cmd.draw_indexed_primitives(data.primitiveType,
                0u,
                data.indexBuffer,
                data.instanceCount,
                data.baseVertex,
                data.baseInstance);
        }
    }

    [[vertex]] void vsUshortICB(device const IndexDataUshort* indexData [[buffer(0)]],
        device ICBContainer *icb_container [[buffer()" OBJC_STRINGIFY(DEVICE_BUFFER_INDEX_FOR_ICB_CONTAINER) @R"()]],
        uint indexId [[vertex_id]])
    {
        device const IndexDataUshort& data = *indexData;
        uint32_t k = (data.primitiveType == primitive_type::triangle_strip || data.primitiveType == primitive_type::line_strip) ? 1 : 0;
        ushort indexBufferValue = data.indexBuffer[min(data.indexBufferElementCountMinusOne, indexId + data.firstIndex)];
        // Truncate to 16 bits so that the strip restart index 0xFFFF wraps to 0.
        uint32_t vertexIndex = uint(ushort(indexBufferValue + k));
        if (addsat(vertexIndex, data.baseVertex) >= data.minVertexCount + k) {
            *icb_container->outOfBoundsRead = 1;
            render_command cmd(icb_container->commandBuffer, data.renderCommand);
            cmd.draw_indexed_primitives(data.primitiveType,
                0u,
                data.indexBuffer,
                data.instanceCount,
                data.baseVertex,
                data.baseInstance);
        }

    })", sizeof(IndexData), sizeof(IndexData)] /* NOLINT */ options:options error:&error];
        if (error)
            WTFLogAlways("%@", error);

        function = [library newFunctionWithName:@"vsICB"];
        functionUshort = [library newFunctionWithName:@"vsUshortICB"];
    });
#undef DEVICE_BUFFER_INDEX_FOR_ICB_CONTAINER
#undef OBJC_STRINGIFY
#undef OBJC_STRINGIFYHELPER

    RELEASE_ASSERT(function && functionUshort);
    return indexType == MTLIndexTypeUInt16 ? functionUshort : function;
}

bool Device::pauseErrorReporting(bool pauseReporting)
{
    return std::exchange(m_supressAllErrors, pauseReporting);
}

uint32_t Device::vertexBufferIndexForBindGroup(uint32_t groupIndex) const
{
    ASSERT(maxBuffersPlusVertexBuffersForVertexStage() > 0);
    return WGSL::vertexBufferIndexForBindGroup(groupIndex, maxBuffersPlusVertexBuffersForVertexStage() - 1);
}

id<MTLSharedEvent> Device::resolveTimestampsSharedEvent()
{
    return [m_device newSharedEvent];
}

Device::TimestampCoarseningParameters Device::ensureTimestampCoarseningParameters() const
{
    if (!m_timestampCoarseningParameters) {
        uint64_t origin = 0;
#if !PLATFORM(WATCHOS)
        if (m_capabilities.baseCapabilities.timestampCounterSet && [m_device respondsToSelector:@selector(sampleTimestamps:gpuTimestamp:)]) {
            MTLTimestamp cpuTimestamp = 0;
            MTLTimestamp gpuTimestamp = 0;
            [m_device sampleTimestamps:&cpuTimestamp gpuTimestamp:&gpuTimestamp];
            origin = gpuTimestamp;
        }
#endif
        if (!origin)
            origin = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);

        constexpr uint64_t maxRandomBaseQuanta = 1'000'000;
        uint64_t randomPhase = cryptographicallyRandomNumber<uint64_t>() % timestampQuantizationNanoseconds;
        uint64_t randomBase = (1 + (cryptographicallyRandomNumber<uint64_t>() % maxRandomBaseQuanta)) * timestampQuantizationNanoseconds;
        m_timestampCoarseningParameters = TimestampCoarseningParameters {
            .origin = origin,
            .randomPhase = randomPhase,
            .randomBase = randomBase,
        };
    }
    return *m_timestampCoarseningParameters;
}

id<MTLComputePipelineState> Device::coarsenTimestampsPipelineState() const
{
    if (m_coarsenTimestampsPipelineState || m_coarsenTimestampsPipelineCreationFailed)
        return m_coarsenTimestampsPipelineState;

    if (!m_device)
        return nil;

    NSError *error = nil;
    /* NOLINT */ id<MTLLibrary> library = [m_device newLibraryWithSource:@R"(#include <metal_stdlib>
using namespace metal;
struct WebKitCoarsenTimestampsArgs {
    ulong origin;
    ulong randomPhase;
    ulong randomBase;
    ulong quantization;
    uint count;
    uint padding;
};
[[kernel]] void csCoarsenTimestamps(device ulong* timestamps [[buffer(0)]], constant WebKitCoarsenTimestampsArgs& args [[buffer(1)]], uint threadIndex [[thread_position_in_grid]])
{
    if (threadIndex >= args.count)
        return;
    ulong raw = timestamps[threadIndex];
    if (raw == 0ul || raw == ~0ul) {
        timestamps[threadIndex] = 0ul;
        return;
    }
    ulong elapsed = raw >= args.origin ? raw - args.origin : 0ul;
    ulong shifted = elapsed <= (~0ul - args.randomPhase) ? elapsed + args.randomPhase : ~0ul;
    ulong quantized = (shifted / args.quantization) * args.quantization;
    timestamps[threadIndex] = quantized <= (~0ul - args.randomBase) ? args.randomBase + quantized : quantized;
})" /* NOLINT */ options:nil error:&error];
    if (error) {
        m_coarsenTimestampsPipelineCreationFailed = true;
        WTFLogAlways("WebGPU: coarsen-timestamps library creation failed (%@)", error); // NOLINT
        return nil;
    }

    id<MTLFunction> function = [library newFunctionWithName:@"csCoarsenTimestamps"];
    if (function)
        m_coarsenTimestampsPipelineState = [m_device newComputePipelineStateWithFunction:function error:&error];
    if (!m_coarsenTimestampsPipelineState) {
        m_coarsenTimestampsPipelineCreationFailed = true;
        WTFLogAlways("WebGPU: coarsen-timestamps compute pipeline creation failed (%@)", error); // NOLINT
    }

    return m_coarsenTimestampsPipelineState;
}

void Device::trackTimestampsBuffer(id<MTLCommandBuffer> commandBuffer, id<MTLCounterSampleBuffer> counterSampleBuffer)
{
    NSMutableArray<id<MTLCounterSampleBuffer>>* sampleBufferArray = [m_sampleCounterBuffers objectForKey:commandBuffer];
    if (!sampleBufferArray) {
        sampleBufferArray = [NSMutableArray array];
        [m_sampleCounterBuffers setObject:sampleBufferArray forKey:commandBuffer];
    }
    [sampleBufferArray addObject:counterSampleBuffer];
}

void Device::makeSubmitInvalidClearingEncoders(TrackedResourceContainer& commandEncoders)
{
    auto encoders = std::exchange(commandEncoders, { });
    for (auto commandEncoder : encoders) {
        if (RefPtr ptr = commandEncoderFromIdentifier(commandEncoder))
            ptr->makeSubmitInvalid();
    }
}

} // namespace WebGPU::Metal
