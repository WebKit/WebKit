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

// WebGPU has no adapter on non-ARM64 simulators.
#if !PLATFORM(IOS_FAMILY_SIMULATOR) || CPU(ARM64)

#include <WebGPU/WebGPU.h>
#include <cstring>
#include <span>
#include <string>

namespace TestWebKitAPI {

static constexpr uint64_t waitTimeoutNanoseconds = 10'000'000'000;

static void waitFor(WGPUInstance instance, WGPUFuture future)
{
    WGPUFutureWaitInfo waitInfo = WGPU_FUTURE_WAIT_INFO_INIT;
    waitInfo.future = future;
    EXPECT_EQ(wgpuInstanceWaitAny(instance, 1, &waitInfo, waitTimeoutNanoseconds), WGPUWaitStatus_Success);
    EXPECT_TRUE(waitInfo.completed);
}

static WGPUAdapter requestAdapter(WGPUInstance instance)
{
    WGPUAdapter adapter = nullptr;
    WGPURequestAdapterCallbackInfo callbackInfo = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    callbackInfo.mode = WGPUCallbackMode_WaitAnyOnly;
    callbackInfo.callback = [](WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView, void* userdata1, void*) {
        EXPECT_EQ(status, WGPURequestAdapterStatus_Success);
        *static_cast<WGPUAdapter*>(userdata1) = adapter;
    };
    callbackInfo.userdata1 = &adapter;
    waitFor(instance, wgpuInstanceRequestAdapter(instance, nullptr, callbackInfo));
    return adapter;
}

static WGPUDevice requestDevice(WGPUInstance instance, WGPUAdapter adapter, std::span<const WGPUFeatureName> requiredFeatures = { })
{
    WGPUDeviceDescriptor descriptor = WGPU_DEVICE_DESCRIPTOR_INIT;
    descriptor.requiredFeatureCount = requiredFeatures.size();
    descriptor.requiredFeatures = requiredFeatures.data();

    WGPUDevice device = nullptr;
    WGPURequestDeviceCallbackInfo callbackInfo = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    callbackInfo.mode = WGPUCallbackMode_WaitAnyOnly;
    callbackInfo.callback = [](WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView, void* userdata1, void*) {
        EXPECT_EQ(status, WGPURequestDeviceStatus_Success);
        *static_cast<WGPUDevice*>(userdata1) = device;
    };
    callbackInfo.userdata1 = &device;
    waitFor(instance, wgpuAdapterRequestDevice(adapter, &descriptor, callbackInfo));
    return device;
}

static WGPUErrorType popErrorScope(WGPUInstance instance, WGPUDevice device, std::string* outMessage = nullptr)
{
    struct Result {
        WGPUErrorType type { WGPUErrorType_NoError };
        std::string* message { nullptr };
    } result { WGPUErrorType_NoError, outMessage };
    WGPUPopErrorScopeCallbackInfo callbackInfo = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    callbackInfo.mode = WGPUCallbackMode_WaitAnyOnly;
    callbackInfo.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void* userdata1, void*) {
        EXPECT_EQ(status, WGPUPopErrorScopeStatus_Success);
        auto* result = static_cast<Result*>(userdata1);
        result->type = type;
        if (result->message && message.data)
            result->message->assign(message.data, message.length);
    };
    callbackInfo.userdata1 = &result;
    waitFor(instance, wgpuDevicePopErrorScope(device, callbackInfo));
    return result.type;
}

static WGPUShaderModule createShaderModule(WGPUDevice device, const char* code)
{
    WGPUShaderSourceWGSL wgslSource = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgslSource.code = { code, std::strlen(code) };
    WGPUShaderModuleDescriptor descriptor = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    descriptor.nextInChain = &wgslSource.chain;
    return wgpuDeviceCreateShaderModule(device, &descriptor);
}

class WebGPUPipelineValidation : public testing::Test {
public:
    void SetUp() override
    {
        static constexpr auto timedWaitAny = WGPUInstanceFeatureName_TimedWaitAny;
        WGPUInstanceDescriptor instanceDescriptor = WGPU_INSTANCE_DESCRIPTOR_INIT;
        instanceDescriptor.requiredFeatureCount = 1;
        instanceDescriptor.requiredFeatures = &timedWaitAny;
        m_instance = wgpuCreateInstance(&instanceDescriptor);
        ASSERT_TRUE(m_instance);
        m_adapter = requestAdapter(m_instance);
        ASSERT_TRUE(m_adapter);
    }

    void TearDown() override
    {
        wgpuAdapterRelease(m_adapter);
        wgpuInstanceRelease(m_instance);
    }

protected:
    WGPUInstance m_instance { nullptr };
    WGPUAdapter m_adapter { nullptr };
};

// A shader module with a @vertex entry point using @builtin(clip_distances) populates
// m_usageInformationPerEntryPoint while leaving m_defaultFragmentEntryPoint null. Passing it
// as the fragment stage with an omitted entryPoint must produce a validation error rather than
// dereferencing nullptr in HashMap::find().
TEST_F(WebGPUPipelineValidation, RenderPipelineMissingFragmentEntryPointWithClipDistances)
{
    if (!wgpuAdapterHasFeature(m_adapter, WGPUFeatureName_ClipDistances))
        GTEST_SKIP() << "clip-distances feature not supported on this adapter";

    const WGPUFeatureName requiredFeatures[] = { WGPUFeatureName_ClipDistances };
    WGPUDevice device = requestDevice(m_instance, m_adapter, requiredFeatures);
    ASSERT_TRUE(device);

    static constexpr const char* vertexOnlyClipDistancesWGSL = R"(
        enable clip_distances;
        struct VSOut {
            @builtin(position) pos: vec4f,
            @builtin(clip_distances) clips: array<f32, 1>,
        }
        @vertex fn vsMain() -> VSOut {
            var out: VSOut;
            out.pos = vec4f(0.0, 0.0, 0.0, 1.0);
            out.clips[0] = 0.0;
            return out;
        }
    )";

    WGPUShaderModule vertexOnlyModule = createShaderModule(device, vertexOnlyClipDistancesWGSL);
    ASSERT_TRUE(vertexOnlyModule);

    WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
    colorTarget.format = WGPUTextureFormat_BGRA8Unorm;

    // 1. Omitted fragment entryPoint (WGPU_STRING_VIEW_INIT -> null StringImpl*).
    {
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = vertexOnlyModule;
        fragment.entryPoint = WGPU_STRING_VIEW_INIT;
        fragment.targetCount = 1;
        fragment.targets = &colorTarget;

        WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        descriptor.vertex.module = vertexOnlyModule;
        descriptor.vertex.entryPoint = WGPU_STRING_VIEW_INIT;
        descriptor.fragment = &fragment;

        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
        EXPECT_TRUE(pipeline);
        wgpuRenderPipelineRelease(pipeline);
        EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);
    }

    // 2. Explicit empty fragment entryPoint.
    {
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = vertexOnlyModule;
        fragment.entryPoint = { "", 0 };
        fragment.targetCount = 1;
        fragment.targets = &colorTarget;

        WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        descriptor.vertex.module = vertexOnlyModule;
        descriptor.vertex.entryPoint = WGPU_STRING_VIEW_INIT;
        descriptor.fragment = &fragment;

        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
        EXPECT_TRUE(pipeline);
        wgpuRenderPipelineRelease(pipeline);
        EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);
    }

    // 3. Valid render pipeline with clip_distances vertex + valid fragment still succeeds.
    {
        WGPUShaderModule fragmentModule = createShaderModule(device, "@fragment fn fsMain() -> @location(0) vec4f { return vec4f(1.0); }");
        ASSERT_TRUE(fragmentModule);

        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = fragmentModule;
        fragment.entryPoint = WGPU_STRING_VIEW_INIT;
        fragment.targetCount = 1;
        fragment.targets = &colorTarget;

        WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        descriptor.vertex.module = vertexOnlyModule;
        descriptor.vertex.entryPoint = WGPU_STRING_VIEW_INIT;
        descriptor.fragment = &fragment;

        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
        EXPECT_TRUE(pipeline);
        wgpuRenderPipelineRelease(pipeline);
        EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_NoError);

        wgpuShaderModuleRelease(fragmentModule);
    }

    wgpuShaderModuleRelease(vertexOnlyModule);
    wgpuDeviceRelease(device);
}

// Passing a WGPUConstantEntry with a null, invalid-UTF-8, or empty key to pipeline creation
// must produce a validation error rather than dereferencing nullptr in StringHash::hash().
TEST_F(WebGPUPipelineValidation, NullAndInvalidUTF8ConstantEntryKeys)
{
    WGPUDevice device = requestDevice(m_instance, m_adapter);
    ASSERT_TRUE(device);

    static constexpr const char* computeWGSL = R"(
        override k: u32 = 1u;
        override unusedOverride: u32 = 2u;
        @compute @workgroup_size(1) fn csMain() {
            let v = k;
            _ = v;
        }
    )";
    static constexpr const char* renderWGSL = R"(
        override vConst: f32 = 1.0;
        override fConst: f32 = 1.0;
        @vertex fn vsMain() -> @builtin(position) vec4f {
            return vec4f(vConst, 0.0, 0.0, 1.0);
        }
        @fragment fn fsMain() -> @location(0) vec4f {
            return vec4f(fConst, 0.0, 0.0, 1.0);
        }
    )";

    WGPUShaderModule computeModule = createShaderModule(device, computeWGSL);
    ASSERT_TRUE(computeModule);
    WGPUShaderModule renderModule = createShaderModule(device, renderWGSL);
    ASSERT_TRUE(renderModule);

    WGPUPipelineLayoutDescriptor emptyLayoutDescriptor = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    WGPUPipelineLayout emptyLayout = wgpuDeviceCreatePipelineLayout(device, &emptyLayoutDescriptor);
    ASSERT_TRUE(emptyLayout);

    static const char invalidUTF8[] = { '\xFF', '\xFE' };
    const WGPUStringView invalidKeys[] = {
        { nullptr, 0 },
        { nullptr, WGPU_STRLEN },
        { invalidUTF8, sizeof(invalidUTF8) },
        { "", 0 },
    };

    for (const auto& invalidKey : invalidKeys) {
        WGPUConstantEntry constant = WGPU_CONSTANT_ENTRY_INIT;
        constant.key = invalidKey;
        constant.value = 1.0;

        // Compute pipeline
        {
            WGPUComputePipelineDescriptor descriptor = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
            descriptor.layout = emptyLayout;
            descriptor.compute.module = computeModule;
            descriptor.compute.entryPoint = { "csMain", 6 };
            descriptor.compute.constantCount = 1;
            descriptor.compute.constants = &constant;

            wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
            WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(device, &descriptor);
            EXPECT_TRUE(pipeline);
            wgpuComputePipelineRelease(pipeline);
            EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);
        }

        // Render pipeline (vertex stage)
        {
            WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
            colorTarget.format = WGPUTextureFormat_BGRA8Unorm;

            WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
            fragment.module = renderModule;
            fragment.entryPoint = { "fsMain", 6 };
            fragment.targetCount = 1;
            fragment.targets = &colorTarget;

            WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
            descriptor.layout = emptyLayout;
            descriptor.vertex.module = renderModule;
            descriptor.vertex.entryPoint = { "vsMain", 6 };
            descriptor.vertex.constantCount = 1;
            descriptor.vertex.constants = &constant;
            descriptor.fragment = &fragment;

            wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
            WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
            EXPECT_TRUE(pipeline);
            wgpuRenderPipelineRelease(pipeline);
            EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);
        }

        // Render pipeline (fragment stage)
        {
            WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
            colorTarget.format = WGPUTextureFormat_BGRA8Unorm;

            WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
            fragment.module = renderModule;
            fragment.entryPoint = { "fsMain", 6 };
            fragment.constantCount = 1;
            fragment.constants = &constant;
            fragment.targetCount = 1;
            fragment.targets = &colorTarget;

            WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
            descriptor.layout = emptyLayout;
            descriptor.vertex.module = renderModule;
            descriptor.vertex.entryPoint = { "vsMain", 6 };
            descriptor.fragment = &fragment;

            wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
            WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
            EXPECT_TRUE(pipeline);
            wgpuRenderPipelineRelease(pipeline);
            EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);
        }
    }

    // Valid used + unused overrides still succeed for both compute and render pipelines.
    {
        const WGPUConstantEntry validConstants[] = {
            { nullptr, { "k", 1 }, 42.0 },
            { nullptr, { "unusedOverride", 14 }, 7.0 },
        };
        WGPUComputePipelineDescriptor descriptor = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        descriptor.layout = emptyLayout;
        descriptor.compute.module = computeModule;
        descriptor.compute.entryPoint = { "csMain", 6 };
        descriptor.compute.constantCount = 2;
        descriptor.compute.constants = validConstants;

        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(device, &descriptor);
        EXPECT_TRUE(pipeline);
        wgpuComputePipelineRelease(pipeline);
        std::string message;
        EXPECT_EQ(popErrorScope(m_instance, device, &message), WGPUErrorType_NoError) << message;
    }

    {
        const WGPUConstantEntry validVertexConstant = { nullptr, { "vConst", 6 }, 0.5 };
        const WGPUConstantEntry validFragmentConstant = { nullptr, { "fConst", 6 }, 0.25 };

        WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
        colorTarget.format = WGPUTextureFormat_BGRA8Unorm;

        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = renderModule;
        fragment.entryPoint = { "fsMain", 6 };
        fragment.constantCount = 1;
        fragment.constants = &validFragmentConstant;
        fragment.targetCount = 1;
        fragment.targets = &colorTarget;

        WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        descriptor.layout = emptyLayout;
        descriptor.vertex.module = renderModule;
        descriptor.vertex.entryPoint = { "vsMain", 6 };
        descriptor.vertex.constantCount = 1;
        descriptor.vertex.constants = &validVertexConstant;
        descriptor.fragment = &fragment;

        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &descriptor);
        EXPECT_TRUE(pipeline);
        wgpuRenderPipelineRelease(pipeline);
        std::string message;
        EXPECT_EQ(popErrorScope(m_instance, device, &message), WGPUErrorType_NoError) << message;
    }

    wgpuPipelineLayoutRelease(emptyLayout);
    wgpuShaderModuleRelease(renderModule);
    wgpuShaderModuleRelease(computeModule);
    wgpuDeviceRelease(device);
}

TEST_F(WebGPUPipelineValidation, DestroyResourcesReferencedByCommandEncoder)
{
    WGPUDevice device = requestDevice(m_instance, m_adapter);
    ASSERT_TRUE(device);

    WGPUBufferDescriptor bufferDescriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
    bufferDescriptor.size = 64;
    bufferDescriptor.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, &bufferDescriptor);
    ASSERT_TRUE(buffer);

    WGPUTextureDescriptor textureDescriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    textureDescriptor.size = { 4, 4, 1 };
    textureDescriptor.format = WGPUTextureFormat_RGBA8Unorm;
    textureDescriptor.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
    WGPUTexture texture = wgpuDeviceCreateTexture(device, &textureDescriptor);
    ASSERT_TRUE(texture);

    WGPUTextureView view = wgpuTextureCreateView(texture, nullptr);
    ASSERT_TRUE(view);

    WGPUQuerySetDescriptor querySetDescriptor = WGPU_QUERY_SET_DESCRIPTOR_INIT;
    querySetDescriptor.type = WGPUQueryType_Occlusion;
    querySetDescriptor.count = 1;
    WGPUQuerySet querySet = wgpuDeviceCreateQuerySet(device, &querySetDescriptor);
    ASSERT_TRUE(querySet);

    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
    ASSERT_TRUE(encoder);
    wgpuCommandEncoderClearBuffer(encoder, buffer, 0, 64);
    WGPUCommandBuffer commandBuffer = wgpuCommandEncoderFinish(encoder, nullptr);
    ASSERT_TRUE(commandBuffer);
    wgpuCommandEncoderRelease(encoder);

    // Destroying resources invalidates the finished command buffer and clears tracked encoders.
    wgpuBufferDestroy(buffer);
    wgpuTextureDestroy(texture);
    wgpuQuerySetDestroy(querySet);

    WGPUQueue queue = wgpuDeviceGetQueue(device);
    ASSERT_TRUE(queue);
    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    wgpuQueueSubmit(queue, 1, &commandBuffer);
    EXPECT_EQ(popErrorScope(m_instance, device), WGPUErrorType_Validation);

    wgpuQueueRelease(queue);
    wgpuCommandBufferRelease(commandBuffer);
    wgpuQuerySetRelease(querySet);
    wgpuTextureViewRelease(view);
    wgpuTextureRelease(texture);
    wgpuBufferRelease(buffer);
    wgpuDeviceRelease(device);
}

} // namespace TestWebKitAPI

#endif // !PLATFORM(IOS_FAMILY_SIMULATOR) || CPU(ARM64)
