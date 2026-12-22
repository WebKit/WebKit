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
internal import WebGPU_Internal.BindGroupLayout
internal import WebGPU_Internal.ComputePipeline
internal import WebGPU_Internal.CxxBridging
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.PipelineLayout
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func computePipelineGetBindGroupLayout(
    _ pipeline: WebGPU.Metal.ComputePipeline,
    groupIndex: UInt32
) -> CxxBridging.RefBindGroupLayout {
    pipeline.getBindGroupLayoutSwift(groupIndex: groupIndex)
}

@_expose(Cxx)
func computePipelineValidateLimits(
    _ device: WebGPU.Metal.Device,
    workgroupWidth: UInt64,
    workgroupHeight: UInt64,
    workgroupDepth: UInt64,
    sizeForWorkgroupVariables: UInt64,
    immediateSize: UInt32,
    allowedImmediateSize: UInt32,
    usesWorkgroupIndex: Bool,
    usesGlobalInvocationIndex: Bool,
    outMaxLinearIndexingWorkgroups: inout UInt64
) -> NSString? {
    let deviceLimits = device.limitsCopy()
    if sizeForWorkgroupVariables > UInt64(deviceLimits.maxComputeWorkgroupStorageSize) {
        return ""
    }

    if workgroupWidth == 0 || workgroupWidth > UInt64(deviceLimits.maxComputeWorkgroupSizeX)
        || workgroupHeight == 0 || workgroupHeight > UInt64(deviceLimits.maxComputeWorkgroupSizeY)
        || workgroupDepth == 0 || workgroupDepth > UInt64(deviceLimits.maxComputeWorkgroupSizeZ)
    {
        return ""
    }

    let (xy, overflowXY) = workgroupWidth.multipliedReportingOverflow(by: workgroupHeight)
    let (invocationsPerWorkgroup, overflowXYZ) = xy.multipliedReportingOverflow(by: workgroupDepth)
    if overflowXY || overflowXYZ || invocationsPerWorkgroup > UInt64(deviceLimits.maxComputeInvocationsPerWorkgroup) {
        return ""
    }

    if immediateSize > allowedImmediateSize {
        return "Compute shader immediate data size exceeds layout or device limit"
    }

    var maxLinear = UInt64.max
    if usesWorkgroupIndex {
        maxLinear = min(maxLinear, UInt64(UInt32.max))
    }
    if usesGlobalInvocationIndex && invocationsPerWorkgroup > 0 {
        maxLinear = min(maxLinear, UInt64(UInt32.max) / invocationsPerWorkgroup)
    }
    outMaxLinearIndexingWorkgroups = maxLinear
    return nil
}

extension WebGPU.Metal.ComputePipeline {
    func getBindGroupLayoutSwift(groupIndex: UInt32) -> CxxBridging.RefBindGroupLayout {
        let device = m_device.ptr()
        let pipelineLayout = m_pipelineLayout.ptr()

        if !isValid() {
            device.generateAValidationError(Swift.String("getBindGroupLayout: ComputePipeline is invalid"))
            pipelineLayout.makeInvalid()
            return WebGPU.Metal.BindGroupLayout.createInvalid(device)
        }

        if UInt(groupIndex) >= pipelineLayout.numberOfBindGroupLayouts() {
            let maxBindGroups = device.limitsCopy().maxBindGroups
            if groupIndex >= maxBindGroups {
                device.generateAValidationError(Swift.String("getBindGroupLayout: groupIndex is out of range"))
                pipelineLayout.makeInvalid()
            }
            return WebGPU.Metal.BindGroupLayout.createInvalid(device)
        }

        return CxxBridging.RefBindGroupLayout(pipelineLayout.bindGroupLayout(Int(groupIndex)))
    }
}
