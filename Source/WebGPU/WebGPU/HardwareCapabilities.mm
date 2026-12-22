/*
 * Copyright (c) 2023 Apple Inc. All rights reserved.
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
#import "HardwareCapabilities.h"

#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WGSL.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif

#import <algorithm>
#import <atomic>
#import <limits>
#import <mutex>
#import <ranges>
#import <sys/sysctl.h>
#import <wtf/Lock.h>
#import <wtf/MathExtras.h>
#import <wtf/PageBlock.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

namespace WebGPU::Metal {

// FIXME: these two limits should be 30 and 30, but they fail the tests
// due to https://github.com/gpuweb/cts/issues/3376
static constexpr auto maxVertexBuffers = 12;
static constexpr uint32_t maxBindGroups = 11;

static constexpr auto tier2LimitForBuffersAndTextures = 4;
static constexpr auto tier2LimitForSamplers = 2;

NODELETE static constexpr auto multipleOf4(auto input)
{
    return input & (~3);
}
static uint64_t maxBufferSize(id<MTLDevice> device)
{
#if ENABLE(WEBGPU_SWIFT)
    if (device && isWebGPUSwiftEnabled())
        return WebGPU::hardwareCapabilitiesMaxBufferSize(device);
#endif
    constexpr auto maxBuffersToAllow = 3;
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    auto result = std::max<uint64_t>(std::min<uint64_t>(device.maxBufferLength, GB), std::min<uint64_t>(INT_MAX, device.maxBufferLength / maxBuffersToAllow));
#else
    auto result = std::max<uint64_t>(WebGPU::defaultLimits().maxBufferSize, std::min<uint64_t>(GB, device.maxBufferLength / maxBuffersToAllow));
#endif
    return multipleOf4(result);
}

NODELETE static constexpr uint32_t largeReasonableLimit()
{
    return USHRT_MAX;
}

NODELETE static constexpr auto workaroundCTSBindGroupLimit(auto valueToClamp)
{
    return valueToClamp > 1000 ? 1000 : valueToClamp;
}

#if CPU(X86_64)
static bool isIntel(id<MTLDevice> device)
{
    return [device.name localizedCaseInsensitiveContainsString:@"intel"];
}
#endif

bool supportsFamily(id<MTLDevice> device, MTLGPUFamily family)
{
#if ENABLE(WEBGPU_SWIFT)
    if (device && isWebGPUSwiftEnabled())
        return WebGPU::hardwareCapabilitiesSupportsFamily(device, family);
#endif
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    // iOS-family simulators on Apple Silicon advertise Apple2 support, but their Metal capabilities
    // are closer to Apple7.
    switch (family) {
    case MTLGPUFamilyApple1:
    case MTLGPUFamilyApple2:
    case MTLGPUFamilyApple3:
    case MTLGPUFamilyApple4:
    case MTLGPUFamilyApple5:
    case MTLGPUFamilyApple6:
    case MTLGPUFamilyApple7:
        return true;
    default:
        break;
    }
#endif
    return [device supportsFamily:family];
}

// https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf

static HardwareCapabilities::BaseCapabilities baseCapabilities(id<MTLDevice> device)
{
    id<MTLCounterSet> timestampCounterSet = nil;
    id<MTLCounterSet> statisticCounterSet = nil;

#if CPU(X86_64)
    if (!isIntel(device)) {
#endif
        if ([device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) {
            for (id<MTLCounterSet> counterSet in device.counterSets) {
                if ([counterSet.name isEqualToString:MTLCommonCounterSetTimestamp])
                    timestampCounterSet = counterSet;
                else if ([counterSet.name isEqualToString:MTLCommonCounterSetStatistic])
                    statisticCounterSet = counterSet;
            }
        }
#if CPU(X86_64)
    }
#endif

    return HardwareCapabilities::BaseCapabilities {
        .argumentBuffersTier = [device argumentBuffersSupport],
        .timestampCounterSet = timestampCounterSet,
        .statisticCounterSet = statisticCounterSet,
        .memoryBarrierLimit = std::numeric_limits<decltype(HardwareCapabilities::BaseCapabilities::memoryBarrierLimit)>::max(),
        .supportsNonPrivateDepthStencilTextures = false, // To be filled in by the caller.
        // MTLStorageModeMemoryless needs tile memory, which only Apple-family GPUs have, so a
        // transient attachment has to fall back to a private texture on an Intel or AMD GPU.
        .supportsMemorylessTextures = supportsFamily(device, MTLGPUFamilyApple1),
        .canPresentRGB10A2PixelFormats = false, // To be filled in by the caller.
        .supportsResidencySets = false,
    };
}

static Vector<WebGPU::FeatureName> baseFeatures(id<MTLDevice> device, const HardwareCapabilities::BaseCapabilities& baseCapabilities)
{
    Vector<WebGPU::FeatureName> features;

    features.append(WebGPU::FeatureName::CoreFeaturesAndLimits);
    features.append(WebGPU::FeatureName::Float16Renderable);
    features.append(WebGPU::FeatureName::Float32Renderable);
    features.append(WebGPU::FeatureName::Float32Blendable);

    features.append(WebGPU::FeatureName::ClipDistances);
    features.append(WebGPU::FeatureName::DualSourceBlending);
    features.append(WebGPU::FeatureName::DepthClipControl);
    features.append(WebGPU::FeatureName::Depth32floatStencil8);

    UNUSED_PARAM(baseCapabilities);

#if !PLATFORM(WATCHOS)
    if (device.supportsBCTextureCompression) {
        features.append(WebGPU::FeatureName::TextureCompressionBc);
        features.append(WebGPU::FeatureName::TextureCompressionBcSliced3d);
    }
#else
    UNUSED_PARAM(device);
#endif

    // WebGPU::FeatureName::TextureCompressionEtc2 and WebGPU::FeatureName::TextureCompressionAstc are to be filled in by the caller.

    features.append(WebGPU::FeatureName::IndirectFirstInstance);
    features.append(WebGPU::FeatureName::Rg11b10ufloatRenderable);
    features.append(WebGPU::FeatureName::ShaderF16);
    features.append(WebGPU::FeatureName::Bgra8unormStorage);
    features.append(WebGPU::FeatureName::TextureComponentSwizzle);
#if CPU(ARM64)
    features.append(WebGPU::FeatureName::TextureFormatsTier1);
    features.append(WebGPU::FeatureName::TextureFormatsTier2);
#endif
    if (device.supportsShaderBarycentricCoordinates)
        features.append(WebGPU::FeatureName::PrimitiveIndex);

    // Subgroup (SIMD-group) built-in functions are guaranteed across GPU vendors by the
    // Metal 3 feature set, which provides the full reduction, prefix-scan, shuffle, ballot,
    // and quad operation set that the WGSL 'subgroups' extension requires.
    if (supportsFamily(device, MTLGPUFamilyMetal3))
        features.append(WebGPU::FeatureName::Subgroups);

#if !PLATFORM(WATCHOS)
    if (device.supports32BitFloatFiltering)
        features.append(WebGPU::FeatureName::Float32Filterable);
#endif

#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    features.append(WebGPU::FeatureName::TimestampQuery);
#else
    if (baseCapabilities.timestampCounterSet)
        features.append(WebGPU::FeatureName::TimestampQuery);
#endif

    return features;
}

bool isShaderValidationEnabled(id<MTLDevice> device)
{
    if (!device)
        return false;

    bool result = false;
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        result = WebGPU::hardwareCapabilitiesIsShaderValidationEnabled(device);
    else
#endif
    {
        // Workaround for rdar://141660277
        NSString* deviceName = NSStringFromClass([device class]);
        result = [deviceName containsString:@"Debug"] || [deviceName containsString:@"LegacySV"] || [deviceName containsString:@"CaptureMTLDevice"];
    }
    if (result) {
        static std::once_flag onceFlag;
        std::call_once(onceFlag, [] {
            WTFLogAlways("WebGPU: Using DEBUG Metal device: retaining references"); // NOLINT
        });
    }
    return result;
}

#if ENABLE(WEBGPU_SWIFT) && !(defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER && defined(ASAN_ENABLED) && ASAN_ENABLED)
static std::optional<std::array<int, 4>> extractClangVersion()
{
    NSString* input = @(__clang_version__);
    NSError *error = nil;
    NSRegularExpression *regex = [NSRegularExpression
        regularExpressionWithPattern:@"clang-([0-9]+)\\.([0-9]+)\\.([0-9]+)\\.([0-9]+)"
        options:0
        error:&error];

    if (error)
        return std::nullopt;

    NSTextCheckingResult *match = [regex firstMatchInString:input options:0 range:NSMakeRange(0, input.length)];

    if (match && match.numberOfRanges > 1) {
        std::array<int, 4> result;
        for (int i = 0; i < 4; ++i) {
            NSRange clangRange = [match rangeAtIndex:i + 1];
            NSString* substring = [input substringWithRange:clangRange];
            result[i] = substring.intValue;
        }
        return result;
    }

    return std::nullopt;
}

static bool swiftCompilerSupportsWebGPU()
{
    static bool supported = [] {
        auto maybeClangVersion = extractClangVersion();
        if (!maybeClangVersion)
            return false;

        auto clangVersion = *maybeClangVersion;
        if (clangVersion[0] == 1700
            && clangVersion[1] >= 6
            && (clangVersion[1] > 6 || clangVersion[2] >= 1)
            && (clangVersion[1] > 6 || clangVersion[2] > 1 || clangVersion[3] >= 1))
            return true;

        if (clangVersion[0] == 2100
            && clangVersion[1] >= 0
            && (clangVersion[1] > 0 || clangVersion[2] >= 101)
            && (clangVersion[1] > 0 || clangVersion[2] > 101 || clangVersion[3] >= 15))
            return true;

        if (clangVersion[0] > 2100)
            return true;

        return false;
    }();
    return supported;
}

static std::optional<bool> readUserDefaultBool(NSString *key)
{
    id object = [[NSUserDefaults standardUserDefaults] objectForKey:key];
    if (auto *number = dynamic_objc_cast<NSNumber>(object))
        return number.boolValue;
    if (auto *string = dynamic_objc_cast<NSString>(object))
        return string.boolValue;
    return std::nullopt;
}

static Lock s_webGPUSwiftLock;
static std::atomic<int> s_webGPUSwiftEnabledOverride { -1 };
static std::atomic<int> s_lastLoggedBackend { -1 };

static void logWebGPUBackendIfChanged(bool enabled)
{
    int value = enabled ? 1 : 0;
    if (s_lastLoggedBackend.exchange(value, std::memory_order_relaxed) != value) {
        if (enabled)
            WTFLogAlways("WebGPU: using SWIFT backend"); // NOLINT
        else
            WTFLogAlways("WebGPU: using C++ backend"); // NOLINT
    }
}

static void applyWebGPUSwiftEnabled(bool enabled)
{
    bool effective = enabled && swiftCompilerSupportsWebGPU();
    {
        Locker locker { s_webGPUSwiftLock };
        WGSL::setSwiftEnabled(effective);
        s_webGPUSwiftEnabledOverride.store(effective ? 1 : 0, std::memory_order_release);
    }
    logWebGPUBackendIfChanged(effective);
}

static bool initializeDefaultWebGPUSwiftEnabled()
{
    bool effective = false;
    bool didInitialize = false;
    {
        Locker locker { s_webGPUSwiftLock };
        int current = s_webGPUSwiftEnabledOverride.load(std::memory_order_relaxed);
        if (current >= 0)
            return static_cast<bool>(current);

        bool requested = true;
        if (auto debugOverride = readUserDefaultBool(@"WebKitDebugWebGPUSwiftEnabled"))
            requested = *debugOverride;
        else if (auto defaultOverride = readUserDefaultBool(@"WebKitWebGPUSwiftEnabled"))
            requested = *defaultOverride;

        effective = requested && swiftCompilerSupportsWebGPU();
        WGSL::setSwiftEnabled(effective);
        s_webGPUSwiftEnabledOverride.store(effective ? 1 : 0, std::memory_order_release);
        didInitialize = true;
    }
    if (didInitialize)
        logWebGPUBackendIfChanged(effective);
    return effective;
}
#endif

void setWebGPUSwiftEnabled(bool enabled)
{
#if !ENABLE(WEBGPU_SWIFT)
    UNUSED_PARAM(enabled);
#elif defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER && defined(ASAN_ENABLED) && ASAN_ENABLED
    UNUSED_PARAM(enabled);
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        WGSL::setSwiftEnabled(true);
    });
#else
    if (auto debugOverride = readUserDefaultBool(@"WebKitDebugWebGPUSwiftEnabled")) {
        applyWebGPUSwiftEnabled(*debugOverride);
        return;
    }
    if (auto defaultOverride = readUserDefaultBool(@"WebKitWebGPUSwiftEnabled"); defaultOverride && !*defaultOverride) {
        applyWebGPUSwiftEnabled(false);
        return;
    }
    applyWebGPUSwiftEnabled(enabled);
#endif
}

bool isWebGPUSwiftEnabled()
{
#if !ENABLE(WEBGPU_SWIFT)
    return false;
#elif defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER && defined(ASAN_ENABLED) && ASAN_ENABLED
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        WGSL::setSwiftEnabled(true);
    });
    return true;
#else
    int overrideValue = s_webGPUSwiftEnabledOverride.load(std::memory_order_acquire);
    if (overrideValue >= 0)
        return static_cast<bool>(overrideValue);
    return initializeDefaultWebGPUSwiftEnabled();
#endif
}

static HardwareCapabilities apple4(id<MTLDevice> device)
{
    auto baseCapabilities = WebGPU::Metal::baseCapabilities(device);

    baseCapabilities.supportsNonPrivateDepthStencilTextures = true;
    baseCapabilities.canPresentRGB10A2PixelFormats = false;
    baseCapabilities.memoryBarrierLimit = isShaderValidationEnabled(device) ? 0u : std::numeric_limits<decltype(baseCapabilities.memoryBarrierLimit)>::max();

    auto features = WebGPU::Metal::baseFeatures(device, baseCapabilities);

    features.append(WebGPU::FeatureName::TextureCompressionEtc2);
    features.append(WebGPU::FeatureName::TextureCompressionAstc);
    features.append(WebGPU::FeatureName::TextureCompressionAstcSliced3d);

    std::ranges::sort(features);

    return {
        defaultLimits(),
        WTF::move(features),
        baseCapabilities,
    };
}

static HardwareCapabilities apple5(id<MTLDevice> device)
{
    auto baseCapabilities = WebGPU::Metal::baseCapabilities(device);

    baseCapabilities.supportsNonPrivateDepthStencilTextures = true;
    baseCapabilities.canPresentRGB10A2PixelFormats = false;

    auto features = WebGPU::Metal::baseFeatures(device, baseCapabilities);

    features.append(WebGPU::FeatureName::TextureCompressionEtc2);
    features.append(WebGPU::FeatureName::TextureCompressionAstc);
    features.append(WebGPU::FeatureName::TextureCompressionAstcSliced3d);

    std::ranges::sort(features);

    return {
        defaultLimits(),
        WTF::move(features),
        baseCapabilities,
    };
}

#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
static HardwareCapabilities apple6(id<MTLDevice> device)
{
    auto baseCapabilities = WebGPU::Metal::baseCapabilities(device);

    baseCapabilities.supportsNonPrivateDepthStencilTextures = true;
    baseCapabilities.canPresentRGB10A2PixelFormats = false;
    baseCapabilities.supportsResidencySets = false;

    auto features = WebGPU::Metal::baseFeatures(device, baseCapabilities);

    features.append(WebGPU::FeatureName::TextureCompressionEtc2);
    features.append(WebGPU::FeatureName::TextureCompressionAstc);
    features.append(WebGPU::FeatureName::TextureCompressionAstcSliced3d);

    std::ranges::sort(features);

    return {
        {
            .maxTextureDimension1D =    16384,
            .maxTextureDimension2D =    16384,
            .maxTextureDimension3D =    2048,
            .maxTextureArrayLayers =    2048,
            .maxBindGroups =    maxBindGroups,
            .maxBindGroupsPlusVertexBuffers = 29,
            .maxBindingsPerBindGroup =    largeReasonableLimit(),
            // A dynamic uniform buffer is still a uniform buffer binding, so advertising more of them
            // than a single stage can hold would let the two limits contradict each other.
            .maxDynamicUniformBuffersPerPipelineLayout =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxDynamicStorageBuffersPerPipelineLayout =    largeReasonableLimit(),
            .maxSampledTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxSamplersPerShaderStage =    maxBindGroups * tier2LimitForSamplers,
            .maxStorageBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBufferBindingSize =    0, // To be filled in by the caller.
            .maxStorageBufferBindingSize =    0, // To be filled in by the caller.
            .minUniformBufferOffsetAlignment =    32,
            .minStorageBufferOffsetAlignment =    32,
            .maxVertexBuffers =    maxVertexBuffers,
            .maxBufferSize = maxBufferSize(device),
            .maxVertexAttributes =    30,
            .maxVertexBufferArrayStride =    multipleOf4(largeReasonableLimit()),
            .maxInterStageShaderVariables = 31,
            .maxColorAttachments = 8,
            .maxColorAttachmentBytesPerSample = 64,
            .maxComputeWorkgroupStorageSize =    32 * KB,
            .maxComputeInvocationsPerWorkgroup =    1024,
            .maxComputeWorkgroupSizeX =    1024,
            .maxComputeWorkgroupSizeY =    1024,
            .maxComputeWorkgroupSizeZ =    1024,
            .maxComputeWorkgroupsPerDimension =    largeReasonableLimit(),
            .maxStorageBuffersInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageBuffersInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxImmediateSize = maxSupportedImmediateSize,
        },
        WTF::move(features),
        baseCapabilities,
    };
}

static HardwareCapabilities apple7(id<MTLDevice> device)
{
    auto baseCapabilities = WebGPU::Metal::baseCapabilities(device);

    baseCapabilities.supportsNonPrivateDepthStencilTextures = true;
    baseCapabilities.canPresentRGB10A2PixelFormats = false;
    baseCapabilities.supportsResidencySets = false;

    auto features = WebGPU::Metal::baseFeatures(device, baseCapabilities);

    features.append(WebGPU::FeatureName::TextureCompressionEtc2);
    features.append(WebGPU::FeatureName::TextureCompressionAstc);
    features.append(WebGPU::FeatureName::TextureCompressionAstcSliced3d);

    std::ranges::sort(features);

    return {
        {
            .maxTextureDimension1D =    16384,
            .maxTextureDimension2D =    16384,
            .maxTextureDimension3D =    2048,
            .maxTextureArrayLayers =    2048,
            .maxBindGroups =    maxBindGroups,
            .maxBindGroupsPlusVertexBuffers = 29,
            .maxBindingsPerBindGroup =    largeReasonableLimit(),
            // A dynamic uniform buffer is still a uniform buffer binding, so advertising more of them
            // than a single stage can hold would let the two limits contradict each other.
            .maxDynamicUniformBuffersPerPipelineLayout =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxDynamicStorageBuffersPerPipelineLayout =    largeReasonableLimit(),
            .maxSampledTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxSamplersPerShaderStage =    maxBindGroups * tier2LimitForSamplers,
            .maxStorageBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBufferBindingSize =    0, // To be filled in by the caller.
            .maxStorageBufferBindingSize =    0, // To be filled in by the caller.
            .minUniformBufferOffsetAlignment =    32,
            .minStorageBufferOffsetAlignment =    32,
            .maxVertexBuffers =    maxVertexBuffers,
            .maxBufferSize = maxBufferSize(device),
            .maxVertexAttributes =    30,
            .maxVertexBufferArrayStride =    multipleOf4(largeReasonableLimit()),
            .maxInterStageShaderVariables =    31,
            .maxColorAttachments = 8,
            .maxColorAttachmentBytesPerSample = 64,
            .maxComputeWorkgroupStorageSize =    32 * KB,
            .maxComputeInvocationsPerWorkgroup =    1024,
            .maxComputeWorkgroupSizeX =    1024,
            .maxComputeWorkgroupSizeY =    1024,
            .maxComputeWorkgroupSizeZ =    1024,
            .maxComputeWorkgroupsPerDimension =    largeReasonableLimit(),
            .maxStorageBuffersInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageBuffersInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxImmediateSize = maxSupportedImmediateSize,
        },
        WTF::move(features),
        baseCapabilities,
    };
}
#endif

static HardwareCapabilities mac2(id<MTLDevice> device)
{
    auto baseCapabilities = WebGPU::Metal::baseCapabilities(device);

    baseCapabilities.supportsNonPrivateDepthStencilTextures = false;
    baseCapabilities.canPresentRGB10A2PixelFormats = true;
    if (!supportsFamily(device, MTLGPUFamilyApple4))
        baseCapabilities.memoryBarrierLimit = 0;
    else if (!supportsFamily(device, MTLGPUFamilyApple8))
        baseCapabilities.memoryBarrierLimit = 512;

    auto features = WebGPU::Metal::baseFeatures(device, baseCapabilities);

    std::ranges::sort(features);

    return {
        {
            .maxTextureDimension1D =    16384,
            .maxTextureDimension2D =    16384,
            .maxTextureDimension3D =    2048,
            .maxTextureArrayLayers =    2048,
            .maxBindGroups =    maxBindGroups,
            .maxBindGroupsPlusVertexBuffers = 29,
            .maxBindingsPerBindGroup =  1000,
            // A dynamic uniform buffer is still a uniform buffer binding, so advertising more of them
            // than a single stage can hold would let the two limits contradict each other.
            .maxDynamicUniformBuffersPerPipelineLayout =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxDynamicStorageBuffersPerPipelineLayout =    largeReasonableLimit(),
            .maxSampledTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxSamplersPerShaderStage =    maxBindGroups * tier2LimitForSamplers,
            .maxStorageBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBuffersPerShaderStage =    maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxUniformBufferBindingSize =    0, // To be filled in by the caller.
            .maxStorageBufferBindingSize =    0, // To be filled in by the caller.
            .minUniformBufferOffsetAlignment =    256,
            .minStorageBufferOffsetAlignment =    256,
            .maxVertexBuffers =    maxVertexBuffers,
            .maxBufferSize =    maxBufferSize(device),
            .maxVertexAttributes =    30,
            .maxVertexBufferArrayStride =    multipleOf4(largeReasonableLimit()),
            .maxInterStageShaderVariables =    31,
            .maxColorAttachments =    8,
            .maxColorAttachmentBytesPerSample = 64,
            .maxComputeWorkgroupStorageSize =    32 * KB,
            .maxComputeInvocationsPerWorkgroup =    1024,
            .maxComputeWorkgroupSizeX =    1024,
            .maxComputeWorkgroupSizeY =    1024,
            .maxComputeWorkgroupSizeZ =    1024,
            .maxComputeWorkgroupsPerDimension =    largeReasonableLimit(),
            .maxStorageBuffersInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInFragmentStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageBuffersInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxStorageTexturesInVertexStage = maxBindGroups * tier2LimitForBuffersAndTextures,
            .maxImmediateSize = maxSupportedImmediateSize,
        },
        WTF::move(features),
        baseCapabilities,
    };
}

template <typename T>
static T mergeMaximum(T previous, T next)
{
    // https://gpuweb.github.io/gpuweb/#limit-class-maximum
    return std::max(previous, next);
};

template <typename T>
static T mergeAlignment(T previous, T next)
{
    // https://gpuweb.github.io/gpuweb/#limit-class-alignment
    return std::min(roundUpToPowerOfTwo(previous), roundUpToPowerOfTwo(next));
};

static Limits mergeLimits(const Limits& previous, const Limits& next)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::hardwareCapabilitiesMergeLimits(previous, next);
#endif
    return {
        .maxTextureDimension1D = mergeMaximum(previous.maxTextureDimension1D, next.maxTextureDimension1D),
        .maxTextureDimension2D = mergeMaximum(previous.maxTextureDimension2D, next.maxTextureDimension2D),
        .maxTextureDimension3D = mergeMaximum(previous.maxTextureDimension3D, next.maxTextureDimension3D),
        .maxTextureArrayLayers = mergeMaximum(previous.maxTextureArrayLayers, next.maxTextureArrayLayers),
        .maxBindGroups = mergeMaximum(previous.maxBindGroups, next.maxBindGroups),
        .maxBindGroupsPlusVertexBuffers = mergeMaximum(previous.maxBindGroupsPlusVertexBuffers, next.maxBindGroupsPlusVertexBuffers),
        .maxBindingsPerBindGroup = mergeMaximum(previous.maxBindingsPerBindGroup, next.maxBindingsPerBindGroup),
        .maxDynamicUniformBuffersPerPipelineLayout = mergeMaximum(previous.maxDynamicUniformBuffersPerPipelineLayout, next.maxDynamicUniformBuffersPerPipelineLayout),
        .maxDynamicStorageBuffersPerPipelineLayout = mergeMaximum(previous.maxDynamicStorageBuffersPerPipelineLayout, next.maxDynamicStorageBuffersPerPipelineLayout),
        .maxSampledTexturesPerShaderStage = workaroundCTSBindGroupLimit(mergeMaximum(previous.maxSampledTexturesPerShaderStage, next.maxSampledTexturesPerShaderStage)),
        .maxSamplersPerShaderStage = workaroundCTSBindGroupLimit(mergeMaximum(previous.maxSamplersPerShaderStage, next.maxSamplersPerShaderStage)),
        .maxStorageBuffersPerShaderStage = workaroundCTSBindGroupLimit(mergeMaximum(previous.maxStorageBuffersPerShaderStage, next.maxStorageBuffersPerShaderStage)),
        .maxStorageTexturesPerShaderStage = workaroundCTSBindGroupLimit(mergeMaximum(previous.maxStorageTexturesPerShaderStage, next.maxStorageTexturesPerShaderStage)),
        .maxUniformBuffersPerShaderStage = workaroundCTSBindGroupLimit(mergeMaximum(previous.maxUniformBuffersPerShaderStage, next.maxUniformBuffersPerShaderStage)),
        .maxUniformBufferBindingSize = mergeMaximum(previous.maxUniformBufferBindingSize, next.maxUniformBufferBindingSize),
        .maxStorageBufferBindingSize = mergeMaximum(previous.maxStorageBufferBindingSize, next.maxStorageBufferBindingSize),
        .minUniformBufferOffsetAlignment = mergeAlignment(previous.minUniformBufferOffsetAlignment, next.minUniformBufferOffsetAlignment),
        .minStorageBufferOffsetAlignment = mergeAlignment(previous.minStorageBufferOffsetAlignment, next.minStorageBufferOffsetAlignment),
        .maxVertexBuffers = mergeMaximum(previous.maxVertexBuffers, next.maxVertexBuffers),
        .maxBufferSize = mergeMaximum(previous.maxBufferSize, next.maxBufferSize),
        .maxVertexAttributes = mergeMaximum(previous.maxVertexAttributes, next.maxVertexAttributes),
        .maxVertexBufferArrayStride = mergeMaximum(previous.maxVertexBufferArrayStride, next.maxVertexBufferArrayStride),
        .maxInterStageShaderVariables = mergeMaximum(previous.maxInterStageShaderVariables, next.maxInterStageShaderVariables),
        .maxColorAttachments = mergeMaximum(previous.maxColorAttachments, next.maxColorAttachments),
        .maxColorAttachmentBytesPerSample = mergeMaximum(previous.maxColorAttachmentBytesPerSample, next.maxColorAttachmentBytesPerSample),
        .maxComputeWorkgroupStorageSize = mergeMaximum(previous.maxComputeWorkgroupStorageSize, next.maxComputeWorkgroupStorageSize),
        .maxComputeInvocationsPerWorkgroup = mergeMaximum(previous.maxComputeInvocationsPerWorkgroup, next.maxComputeInvocationsPerWorkgroup),
        .maxComputeWorkgroupSizeX = mergeMaximum(previous.maxComputeWorkgroupSizeX, next.maxComputeWorkgroupSizeX),
        .maxComputeWorkgroupSizeY = mergeMaximum(previous.maxComputeWorkgroupSizeY, next.maxComputeWorkgroupSizeY),
        .maxComputeWorkgroupSizeZ = mergeMaximum(previous.maxComputeWorkgroupSizeZ, next.maxComputeWorkgroupSizeZ),
        .maxComputeWorkgroupsPerDimension = mergeMaximum(previous.maxComputeWorkgroupsPerDimension, next.maxComputeWorkgroupsPerDimension),
        .maxStorageBuffersInFragmentStage = mergeMaximum(previous.maxStorageBuffersInFragmentStage, next.maxStorageBuffersInFragmentStage),
        .maxStorageTexturesInFragmentStage = mergeMaximum(previous.maxStorageTexturesInFragmentStage, next.maxStorageTexturesInFragmentStage),
        .maxStorageBuffersInVertexStage = mergeMaximum(previous.maxStorageBuffersInVertexStage, next.maxStorageBuffersInVertexStage),
        .maxStorageTexturesInVertexStage = mergeMaximum(previous.maxStorageTexturesInVertexStage, next.maxStorageTexturesInVertexStage),
        .maxImmediateSize = mergeMaximum(previous.maxImmediateSize, next.maxImmediateSize),
    };
};

static Vector<WebGPU::FeatureName> mergeFeatures(const Vector<WebGPU::FeatureName>& previous, const Vector<WebGPU::FeatureName>& next)
{
    ASSERT(std::ranges::is_sorted(previous));
    ASSERT(std::ranges::is_sorted(next));

    Vector<WebGPU::FeatureName> result(previous.size() + next.size());
    auto end = mergeDeduplicatedSorted(previous.begin(), previous.end(), next.begin(), next.end(), result.begin());
    result.shrink(end - result.begin());
    return result;
}

static HardwareCapabilities::BaseCapabilities mergeBaseCapabilities(const HardwareCapabilities::BaseCapabilities& previous, const HardwareCapabilities::BaseCapabilities& next)
{
    ASSERT(previous.argumentBuffersTier == next.argumentBuffersTier);
    ASSERT((!previous.timestampCounterSet && !next.timestampCounterSet) || [previous.timestampCounterSet isEqual:next.timestampCounterSet]);
    ASSERT(!previous.statisticCounterSet || [previous.statisticCounterSet isEqual:next.statisticCounterSet]);
    return HardwareCapabilities::BaseCapabilities {
        .argumentBuffersTier = previous.argumentBuffersTier,
        .timestampCounterSet = previous.timestampCounterSet,
        .statisticCounterSet = previous.statisticCounterSet,
        .memoryBarrierLimit = std::min(previous.memoryBarrierLimit, next.memoryBarrierLimit),
        .supportsNonPrivateDepthStencilTextures = previous.supportsNonPrivateDepthStencilTextures || next.supportsNonPrivateDepthStencilTextures,
        .supportsMemorylessTextures = previous.supportsMemorylessTextures || next.supportsMemorylessTextures,
        .canPresentRGB10A2PixelFormats = previous.canPresentRGB10A2PixelFormats || next.canPresentRGB10A2PixelFormats,
        .supportsResidencySets = previous.supportsResidencySets || next.supportsResidencySets,
    };
}

static bool isSupportedEnvironment()
{
#if PLATFORM(IOS_FAMILY_SIMULATOR) && !CPU(ARM64)
    return false;
#else
    static bool result = [] {
        uint32_t isVM = 0;
        size_t size = sizeof(isVM);
        if (!sysctlbyname("kern.hv_vmm_present", &isVM, &size, NULL, 0)) {
            if (isVM) {
                id value = [[NSUserDefaults standardUserDefaults] objectForKey:@"WebKitAllowWebGPUOnVMs"];
                return value ? static_cast<bool>([value boolValue]) : true;
            }
            return true;
        }
        return true;
    }();
    return result;
#endif
}

static std::optional<HardwareCapabilities> rawHardwareCapabilities(id<MTLDevice> device)
{
    if (!isSupportedEnvironment())
        return std::nullopt;

    std::optional<HardwareCapabilities> result;

    auto merge = [&](const HardwareCapabilities& capabilities) {
        if (!result) {
            result = capabilities;
            return;
        }

        result->limits = mergeLimits(result->limits, capabilities.limits);
        result->features = mergeFeatures(result->features, capabilities.features);
        result->baseCapabilities = mergeBaseCapabilities(result->baseCapabilities, capabilities.baseCapabilities);
    };

    if (supportsFamily(device, MTLGPUFamilyApple4))
        merge(apple4(device));
    if (supportsFamily(device, MTLGPUFamilyApple5))
        merge(apple5(device));
#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
    if (supportsFamily(device, MTLGPUFamilyApple6))
        merge(apple6(device));
    if (supportsFamily(device, MTLGPUFamilyApple7))
        merge(apple7(device));
#endif
    // MTLGPUFamilyMac1 is not supported (yet?).
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (supportsFamily(device, MTLGPUFamilyMac2))
        merge(mac2(device));
ALLOW_DEPRECATED_DECLARATIONS_END
    if (result) {
        auto maxBufferLength = maxBufferSize(device);
        result->limits.maxUniformBufferBindingSize = maxBufferLength;
        result->limits.maxStorageBufferBindingSize = maxBufferLength;
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
        // MTLSimDevice requires MTLStorageModePrivate for depth/stencil and MSAA textures,
        // and enforces 256-byte buffer offset alignment.
        result->baseCapabilities.supportsNonPrivateDepthStencilTextures = false;
        result->limits.minUniformBufferOffsetAlignment = 256;
        result->limits.minStorageBufferOffsetAlignment = 256;
#endif
    }

    return result;
}

bool anyLimitIsBetterThan(const Limits& target, const Limits& reference)
{
    if (target.maxTextureDimension1D > reference.maxTextureDimension1D)
        return true;
    if (target.maxTextureDimension2D > reference.maxTextureDimension2D)
        return true;
    if (target.maxTextureDimension3D > reference.maxTextureDimension3D)
        return true;
    if (target.maxTextureArrayLayers > reference.maxTextureArrayLayers)
        return true;
    if (target.maxBindGroups > reference.maxBindGroups)
        return true;
    if (target.maxBindGroupsPlusVertexBuffers > reference.maxBindGroupsPlusVertexBuffers)
        return true;
    if (target.maxBindingsPerBindGroup > reference.maxBindingsPerBindGroup)
        return true;
    if (target.maxDynamicUniformBuffersPerPipelineLayout > reference.maxDynamicUniformBuffersPerPipelineLayout)
        return true;
    if (target.maxDynamicStorageBuffersPerPipelineLayout > reference.maxDynamicStorageBuffersPerPipelineLayout)
        return true;
    if (target.maxSampledTexturesPerShaderStage > reference.maxSampledTexturesPerShaderStage)
        return true;
    if (target.maxSamplersPerShaderStage > reference.maxSamplersPerShaderStage)
        return true;
    if (target.maxStorageBuffersPerShaderStage > reference.maxStorageBuffersPerShaderStage)
        return true;
    if (target.maxStorageTexturesPerShaderStage > reference.maxStorageTexturesPerShaderStage)
        return true;
    if (target.maxUniformBuffersPerShaderStage > reference.maxUniformBuffersPerShaderStage)
        return true;
    if (target.maxUniformBufferBindingSize > reference.maxUniformBufferBindingSize)
        return true;
    if (target.maxStorageBufferBindingSize > reference.maxStorageBufferBindingSize)
        return true;
    if (target.minUniformBufferOffsetAlignment < reference.minUniformBufferOffsetAlignment)
        return true;
    if (target.minStorageBufferOffsetAlignment < reference.minStorageBufferOffsetAlignment)
        return true;
    if (target.maxVertexBuffers > reference.maxVertexBuffers)
        return true;
    if (target.maxBufferSize > reference.maxBufferSize)
        return true;
    if (target.maxVertexAttributes > reference.maxVertexAttributes)
        return true;
    if (target.maxVertexBufferArrayStride > reference.maxVertexBufferArrayStride)
        return true;
    if (target.maxInterStageShaderVariables > reference.maxInterStageShaderVariables)
        return true;
    if (target.maxColorAttachments > reference.maxColorAttachments)
        return true;
    if (target.maxColorAttachmentBytesPerSample > reference.maxColorAttachmentBytesPerSample)
        return true;
    if (target.maxComputeWorkgroupStorageSize > reference.maxComputeWorkgroupStorageSize)
        return true;
    if (target.maxComputeInvocationsPerWorkgroup > reference.maxComputeInvocationsPerWorkgroup)
        return true;
    if (target.maxComputeWorkgroupSizeX > reference.maxComputeWorkgroupSizeX)
        return true;
    if (target.maxComputeWorkgroupSizeY > reference.maxComputeWorkgroupSizeY)
        return true;
    if (target.maxComputeWorkgroupSizeZ > reference.maxComputeWorkgroupSizeZ)
        return true;
    if (target.maxComputeWorkgroupsPerDimension > reference.maxComputeWorkgroupsPerDimension)
        return true;
    if (target.maxStorageBuffersInFragmentStage > reference.maxStorageBuffersInFragmentStage)
        return true;
    if (target.maxStorageTexturesInFragmentStage > reference.maxStorageTexturesInFragmentStage)
        return true;
    if (target.maxStorageBuffersInVertexStage > reference.maxStorageBuffersInVertexStage)
        return true;
    if (target.maxStorageTexturesInVertexStage > reference.maxStorageTexturesInVertexStage)
        return true;
    if (target.maxImmediateSize > reference.maxImmediateSize)
        return true;

    return false;
}

bool includesUnsupportedFeatures(const Vector<WebGPU::FeatureName>& target, const Vector<WebGPU::FeatureName>& reference)
{
    ASSERT(std::ranges::is_sorted(reference));
    for (auto feature : target) {
        if (!std::ranges::binary_search(reference, feature))
            return true;
    }
    return false;
}

Limits defaultLimits()
{
    return WebGPU::defaultLimits();
}

std::optional<HardwareCapabilities> hardwareCapabilities(id<MTLDevice> device)
{
    auto result = rawHardwareCapabilities(device);

    if (!result)
        return std::nullopt;

    if (anyLimitIsBetterThan(defaultLimits(), result->limits))
        return std::nullopt;

    return result;
}

bool isValid(const Limits& limits)
{
    return isPowerOfTwo(limits.minUniformBufferOffsetAlignment) && isPowerOfTwo(limits.minStorageBufferOffsetAlignment);
}

} // namespace WebGPU::Metal

#pragma mark WGPU Stubs
