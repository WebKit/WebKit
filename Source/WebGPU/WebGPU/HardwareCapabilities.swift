// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

internal import Foundation
internal import Metal
internal import WebGPU_Private.WebGPUCpp

private func roundUpToPowerOfTwo(_ value: UInt32) -> UInt32 {
    if value <= 1 { return 1 }
    var v = value - 1
    v |= v >> 1
    v |= v >> 2
    v |= v >> 4
    v |= v >> 8
    v |= v >> 16
    return v &+ 1
}

private func workaroundCTSBindGroupLimit(_ value: UInt32) -> UInt32 {
    value > 1000 ? 1000 : value
}

@_expose(Cxx)
func hardwareCapabilitiesSupportsFamily(_ device: (any MTLDevice)?, family: MTLGPUFamily) -> Bool {
    #if targetEnvironment(simulator) && arch(arm64)
    switch family {
    case .apple1, .apple2, .apple3, .apple4, .apple5, .apple6, .apple7:
        return true
    default:
        break
    }
    #endif
    return device?.supportsFamily(family) ?? false
}

@_expose(Cxx)
func hardwareCapabilitiesIsShaderValidationEnabled(_ device: (any MTLDevice)?) -> Bool {
    guard let device else {
        return false
    }
    let deviceName = NSStringFromClass(type(of: device))
    return deviceName.contains("Debug") || deviceName.contains("LegacySV") || deviceName.contains("CaptureMTLDevice")
}

@_expose(Cxx)
func hardwareCapabilitiesMaxBufferSize(_ device: (any MTLDevice)?) -> UInt64 {
    let maxBuffersToAllow: UInt64 = 3
    let gb: UInt64 = 1024 * 1024 * 1024
    let maxBufLen = UInt64(device?.maxBufferLength ?? 0)
    #if WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST
    let result = max(min(maxBufLen, gb), min(UInt64(Int32.max), maxBufLen / maxBuffersToAllow))
    #else
    let result = max(WebGPU.defaultLimits().maxBufferSize, min(gb, maxBufLen / maxBuffersToAllow))
    #endif
    return result & ~UInt64(3)
}

@_expose(Cxx)
func hardwareCapabilitiesMergeLimits(_ previous: WebGPU.Limits, next: WebGPU.Limits) -> WebGPU.Limits {
    var merged = previous
    merged.maxTextureDimension1D = max(previous.maxTextureDimension1D, next.maxTextureDimension1D)
    merged.maxTextureDimension2D = max(previous.maxTextureDimension2D, next.maxTextureDimension2D)
    merged.maxTextureDimension3D = max(previous.maxTextureDimension3D, next.maxTextureDimension3D)
    merged.maxTextureArrayLayers = max(previous.maxTextureArrayLayers, next.maxTextureArrayLayers)
    merged.maxBindGroups = max(previous.maxBindGroups, next.maxBindGroups)
    merged.maxBindGroupsPlusVertexBuffers = max(previous.maxBindGroupsPlusVertexBuffers, next.maxBindGroupsPlusVertexBuffers)
    merged.maxBindingsPerBindGroup = max(previous.maxBindingsPerBindGroup, next.maxBindingsPerBindGroup)
    merged.maxDynamicUniformBuffersPerPipelineLayout = max(
        previous.maxDynamicUniformBuffersPerPipelineLayout,
        next.maxDynamicUniformBuffersPerPipelineLayout
    )
    merged.maxDynamicStorageBuffersPerPipelineLayout = max(
        previous.maxDynamicStorageBuffersPerPipelineLayout,
        next.maxDynamicStorageBuffersPerPipelineLayout
    )
    merged.maxSampledTexturesPerShaderStage = workaroundCTSBindGroupLimit(
        max(previous.maxSampledTexturesPerShaderStage, next.maxSampledTexturesPerShaderStage)
    )
    merged.maxSamplersPerShaderStage = workaroundCTSBindGroupLimit(max(previous.maxSamplersPerShaderStage, next.maxSamplersPerShaderStage))
    merged.maxStorageBuffersPerShaderStage = workaroundCTSBindGroupLimit(
        max(previous.maxStorageBuffersPerShaderStage, next.maxStorageBuffersPerShaderStage)
    )
    merged.maxStorageTexturesPerShaderStage = workaroundCTSBindGroupLimit(
        max(previous.maxStorageTexturesPerShaderStage, next.maxStorageTexturesPerShaderStage)
    )
    merged.maxUniformBuffersPerShaderStage = workaroundCTSBindGroupLimit(
        max(previous.maxUniformBuffersPerShaderStage, next.maxUniformBuffersPerShaderStage)
    )
    merged.maxUniformBufferBindingSize = max(previous.maxUniformBufferBindingSize, next.maxUniformBufferBindingSize)
    merged.maxStorageBufferBindingSize = max(previous.maxStorageBufferBindingSize, next.maxStorageBufferBindingSize)
    merged.minUniformBufferOffsetAlignment = min(
        roundUpToPowerOfTwo(previous.minUniformBufferOffsetAlignment),
        roundUpToPowerOfTwo(next.minUniformBufferOffsetAlignment)
    )
    merged.minStorageBufferOffsetAlignment = min(
        roundUpToPowerOfTwo(previous.minStorageBufferOffsetAlignment),
        roundUpToPowerOfTwo(next.minStorageBufferOffsetAlignment)
    )
    merged.maxVertexBuffers = max(previous.maxVertexBuffers, next.maxVertexBuffers)
    merged.maxBufferSize = max(previous.maxBufferSize, next.maxBufferSize)
    merged.maxVertexAttributes = max(previous.maxVertexAttributes, next.maxVertexAttributes)
    merged.maxVertexBufferArrayStride = max(previous.maxVertexBufferArrayStride, next.maxVertexBufferArrayStride)
    merged.maxInterStageShaderVariables = max(previous.maxInterStageShaderVariables, next.maxInterStageShaderVariables)
    merged.maxColorAttachments = max(previous.maxColorAttachments, next.maxColorAttachments)
    merged.maxColorAttachmentBytesPerSample = max(previous.maxColorAttachmentBytesPerSample, next.maxColorAttachmentBytesPerSample)
    merged.maxComputeWorkgroupStorageSize = max(previous.maxComputeWorkgroupStorageSize, next.maxComputeWorkgroupStorageSize)
    merged.maxComputeInvocationsPerWorkgroup = max(previous.maxComputeInvocationsPerWorkgroup, next.maxComputeInvocationsPerWorkgroup)
    merged.maxComputeWorkgroupSizeX = max(previous.maxComputeWorkgroupSizeX, next.maxComputeWorkgroupSizeX)
    merged.maxComputeWorkgroupSizeY = max(previous.maxComputeWorkgroupSizeY, next.maxComputeWorkgroupSizeY)
    merged.maxComputeWorkgroupSizeZ = max(previous.maxComputeWorkgroupSizeZ, next.maxComputeWorkgroupSizeZ)
    merged.maxComputeWorkgroupsPerDimension = max(previous.maxComputeWorkgroupsPerDimension, next.maxComputeWorkgroupsPerDimension)
    merged.maxStorageBuffersInFragmentStage = max(previous.maxStorageBuffersInFragmentStage, next.maxStorageBuffersInFragmentStage)
    merged.maxStorageTexturesInFragmentStage = max(previous.maxStorageTexturesInFragmentStage, next.maxStorageTexturesInFragmentStage)
    merged.maxStorageBuffersInVertexStage = max(previous.maxStorageBuffersInVertexStage, next.maxStorageBuffersInVertexStage)
    merged.maxStorageTexturesInVertexStage = max(previous.maxStorageTexturesInVertexStage, next.maxStorageTexturesInVertexStage)
    merged.maxImmediateSize = max(previous.maxImmediateSize, next.maxImmediateSize)
    return merged
}
