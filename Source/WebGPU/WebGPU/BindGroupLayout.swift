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
internal import WebGPU_Internal.BindGroup
internal import WebGPU_Internal.BindGroupLayout
internal import WebGPU_Internal.CxxBridging
internal import WebGPU_Internal.Device
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func bindGroupLayoutSetLabel(_ layout: WebGPU.Metal.BindGroupLayout, label: NSString?) {
    layout.setLabelSwift(label)
}

@_expose(Cxx)
func bindGroupLayoutEncodedLength(_ layout: WebGPU.Metal.BindGroupLayout, stage: WebGPU.Metal.ShaderStage) -> UInt {
    layout.encodedLengthSwift(stage)
}

@_expose(Cxx)
func bindGroupLayoutErrorValidatingDynamicOffsets(
    _ layout: WebGPU.Metal.BindGroupLayout,
    dynamicOffsets: borrowing CxxBridging.DynamicOffsetVector,
    group: WebGPU.Metal.BindGroup,
    maxOffset: inout UInt32
) -> NSString? {
    layout.errorValidatingDynamicOffsetsSwift(
        dynamicOffsets: dynamicOffsets,
        group: group,
        maxOffset: &maxOffset
    )
}

extension WebGPU.Metal.BindGroupLayout {
    func setLabelSwift(_ label: NSString?) {
        let labelString = label as Swift.String?
        m_vertexArgumentEncoder?.label = labelString
        m_fragmentArgumentEncoder?.label = labelString
        m_computeArgumentEncoder?.label = labelString
    }

    func encodedLengthSwift(_ stage: WebGPU.Metal.ShaderStage) -> UInt {
        switch stage {
        case .Vertex:
            return UInt(m_vertexArgumentEncoder?.encodedLength ?? 0)
        case .Fragment:
            return UInt(m_fragmentArgumentEncoder?.encodedLength ?? 0)
        case .Compute:
            return UInt(m_computeArgumentEncoder?.encodedLength ?? 0)
        case .Undefined:
            return 0
        @unknown default:
            return 0
        }
    }

    func errorValidatingDynamicOffsetsSwift(
        dynamicOffsets: borrowing CxxBridging.DynamicOffsetVector,
        group: WebGPU.Metal.BindGroup,
        maxOffset: inout UInt32
    ) -> NSString? {
        let dynamicOffsetCount = CxxBridging.dynamicOffsetCount(dynamicOffsets)
        let bufferCount = dynamicBufferCount()
        if dynamicOffsetCount != Int(bufferCount) {
            return
                "dynamicOffsetCount(\(dynamicOffsetCount)) in setBindGroupCall does not equal the dynamicBufferCount(\(bufferCount)) in bind group layout"
                as NSString
        }

        let deviceLimits = m_device.ptr().limitsCopy()
        let minUniformAlign = deviceLimits.minUniformBufferOffsetAlignment
        let minStorageAlign = deviceLimits.minStorageBufferOffsetAlignment

        for i in 0..<dynamicOffsetCount {
            let dynamicOffset = CxxBridging.dynamicOffsetAt(dynamicOffsets, i)
            maxOffset = max(maxOffset, dynamicOffset)
            guard let buffer = group.dynamicBufferCopy(UInt32(i)).value else {
                return "dynamicBuffer(\(i)) is nil" as NSString
            }
            let (endOffset, overflow) = UInt64(dynamicOffset).addingReportingOverflow(buffer.bindingSize)
            if overflow || endOffset > buffer.bufferSize {
                return
                    "dynamicBuffer(\(i)): dynamicOffset(\(dynamicOffset)) + buffer->bindingSize(\(buffer.bindingSize)) > buffer->bufferSize(\(buffer.bufferSize))"
                    as NSString
            }

            let isUniform = buffer.type == WebGPU.Metal.BindGroupLayout.BufferBindingType.Uniform
            let alignment = isUniform ? minUniformAlign : minStorageAlign
            if alignment != 0 && (dynamicOffset % alignment) != 0 {
                let kindName = isUniform ? "uniform" : "storage"
                return
                    "dynamicBuffer(\(i)): dynamicOffset(\(dynamicOffset)) is not divisible by the \(kindName) buffer alignment(\(alignment))"
                    as NSString
            }
        }

        return nil
    }
}
