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
internal import WebGPU_Internal.Adapter
internal import WebGPU_Internal.HardwareCapabilities
internal import WebGPU_Private.WebGPUCpp
internal import wtf

private func adapterSubgroupSize(_ device: any MTLDevice) -> UInt32 {
    // Apple Silicon GPUs have a fixed SIMD-group width of 32.
    if WebGPU.Metal.supportsFamily(device, .apple4) {
        return 32
    }

    let source = "#include <metal_stdlib>\nusing namespace metal;\nkernel void _webgpu_subgroup_size_probe() { }"
    guard let library = try? device.makeLibrary(source: source, options: nil),
        let function = library.makeFunction(name: "_webgpu_subgroup_size_probe"),
        let pipelineState = try? device.makeComputePipelineState(function: function)
    else {
        return 32
    }
    return UInt32(pipelineState.threadExecutionWidth)
}

@_expose(Cxx)
func adapterHasFeature(_ adapter: WebGPU.Metal.Adapter, feature: WebGPU.FeatureName) -> Bool {
    adapter.hasFeatureSwift(feature)
}

@_expose(Cxx)
func adapterComputeSubgroupSizeRange(
    _ adapter: WebGPU.Metal.Adapter,
    outMinSize: inout UInt32,
    outMaxSize: inout UInt32
) {
    adapter.computeSubgroupSizeRangeSwift(outMinSize: &outMinSize, outMaxSize: &outMaxSize)
}

@_expose(Cxx)
func adapterValidateRequestDevice(
    _ adapter: WebGPU.Metal.Adapter,
    hasRequiredLimits: Bool,
    requiredLimits: WebGPU.Limits,
    outEffectiveLimits: inout WebGPU.Limits,
    outShouldMakeInvalid: inout Bool
) -> NSString? {
    adapter.validateRequestDeviceSwift(
        hasRequiredLimits: hasRequiredLimits,
        requiredLimits: requiredLimits,
        outEffectiveLimits: &outEffectiveLimits,
        outShouldMakeInvalid: &outShouldMakeInvalid
    )
}

extension WebGPU.Metal.Adapter {
    func hasFeatureSwift(_ feature: WebGPU.FeatureName) -> Bool {
        capabilitiesContainFeature(feature)
    }

    func computeSubgroupSizeRangeSwift(
        outMinSize: inout UInt32,
        outMaxSize: inout UInt32
    ) {
        if hasFeatureSwift(.Subgroups) {
            let size = m_device.map(adapterSubgroupSize) ?? 32
            outMinSize = size
            outMaxSize = size
        } else {
            // Spec defaults when the feature is unsupported: https://github.com/gpuweb/gpuweb/pull/4963
            outMinSize = 4
            outMaxSize = 128
        }
    }

    func validateRequestDeviceSwift(
        hasRequiredLimits: Bool,
        requiredLimits: WebGPU.Limits,
        outEffectiveLimits: inout WebGPU.Limits,
        outShouldMakeInvalid: inout Bool
    ) -> NSString? {
        outShouldMakeInvalid = false
        if m_deviceRequested {
            outShouldMakeInvalid = true
            return "Adapter can only request one device"
        }

        if hasRequiredLimits {
            if !WebGPU.Metal.isValid(requiredLimits) {
                return "Device does not support requested limits"
            }
            if WebGPU.Metal.anyLimitIsBetterThan(WebGPU.Metal.defaultLimits(), requiredLimits) {
                return "Requested limits are worse than the WebGPU default limits"
            }
            if WebGPU.Metal.anyLimitIsBetterThan(requiredLimits, limitsCopy()) {
                return "Device does not support requested limits"
            }
            outEffectiveLimits = requiredLimits
        } else {
            outEffectiveLimits = WebGPU.Metal.defaultLimits()
        }

        return nil
    }
}
