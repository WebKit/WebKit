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
internal import WebGPU_Internal.Buffer
internal import WebGPU_Internal.CommandEncoder
internal import WebGPU_Internal.ComputePassEncoder
internal import WebGPU_Internal.ComputePipeline
internal import WebGPU_Internal.Device
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func computePassEncoderSetLabel(_ encoder: WebGPU.Metal.ComputePassEncoder, label: NSString?) {
    encoder.setLabelSwift(label)
}

@_expose(Cxx)
func computePassEncoderInsertDebugMarker(_ encoder: WebGPU.Metal.ComputePassEncoder, markerLabel: NSString?) {
    encoder.insertDebugMarkerSwift(markerLabel)
}

@_expose(Cxx)
func computePassEncoderPopDebugGroup(_ encoder: WebGPU.Metal.ComputePassEncoder) {
    encoder.popDebugGroupSwift()
}

@_expose(Cxx)
func computePassEncoderPushDebugGroup(_ encoder: WebGPU.Metal.ComputePassEncoder, groupLabel: NSString?) {
    encoder.pushDebugGroupSwift(groupLabel)
}

@_expose(Cxx)
func computePassEncoderValidateDispatchWorkgroups(
    _ encoder: WebGPU.Metal.ComputePassEncoder,
    x: UInt32,
    y: UInt32,
    z: UInt32
) -> NSString? {
    encoder.validateDispatchWorkgroupsSwift(x: x, y: y, z: z)
}

@_expose(Cxx)
func computePassEncoderValidateDispatchIndirect(
    _ encoder: WebGPU.Metal.ComputePassEncoder,
    indirectBuffer: WebGPU.Metal.Buffer,
    indirectOffset: UInt64
) -> NSString? {
    encoder.validateDispatchIndirectSwift(indirectBuffer: indirectBuffer, indirectOffset: indirectOffset)
}

@_expose(Cxx)
func computePassEncoderValidateSetImmediates(
    _ encoder: WebGPU.Metal.ComputePassEncoder,
    rangeOffset: UInt32,
    dataSize: UInt
) -> NSString? {
    encoder.validateSetImmediatesSwift(rangeOffset: rangeOffset, dataSize: dataSize)
}

extension WebGPU.Metal.ComputePassEncoder {
    private func checkNotFinished(_ functionName: Swift.String) -> Bool {
        let parent = m_parentEncoder.ptr()
        if !parent.isLocked() || parent.isFinished() {
            m_device.ptr().generateAValidationError(Swift.String("\(functionName): failed as encoding has finished"))
            m_computeCommandEncoder = nil
            return false
        }
        if m_computeCommandEncoder == nil || !parent.isValid() || !parent.encoderIsCurrent(m_computeCommandEncoder) {
            m_computeCommandEncoder = nil
            return false
        }
        return true
    }

    func setLabelSwift(_ label: NSString?) {
        m_computeCommandEncoder?.label = label as Swift.String?
    }

    func insertDebugMarkerSwift(_ markerLabel: NSString?) {
        guard checkNotFinished("ComputePassEncoder::insertDebugMarker") else { return }
        flushDeferredStateToMetalEncoder()
        guard let mtlEncoder = m_computeCommandEncoder else { return }
        if !prepareTheEncoderState() {
            return
        }
        mtlEncoder.insertDebugSignpost((markerLabel as Swift.String?) ?? "")
    }

    func popDebugGroupSwift() {
        guard checkNotFinished("ComputePassEncoder::popDebugGroup") else { return }
        flushDeferredStateToMetalEncoder()
        guard let mtlEncoder = m_computeCommandEncoder else { return }
        if !prepareTheEncoderState() {
            return
        }
        if !validatePopDebugGroup() {
            makeInvalid(nil)
            return
        }
        m_debugGroupStackSize -= 1
        mtlEncoder.popDebugGroup()
    }

    func pushDebugGroupSwift(_ groupLabel: NSString?) {
        guard checkNotFinished("ComputePassEncoder::pushDebugGroup") else { return }
        flushDeferredStateToMetalEncoder()
        guard let mtlEncoder = m_computeCommandEncoder else { return }
        if !prepareTheEncoderState() {
            return
        }
        m_debugGroupStackSize += 1
        mtlEncoder.pushDebugGroup((groupLabel as Swift.String?) ?? "")
    }

    func validateDispatchWorkgroupsSwift(x: UInt32, y: UInt32, z: UInt32) -> NSString? {
        let dimensionMax = m_device.ptr().limitsCopy().maxComputeWorkgroupsPerDimension
        let maxLinearWorkgroups: UInt64 = m_pipeline.get()?.maxLinearIndexingWorkgroups() ?? UInt64.max
        let (xy, overflowXY) = UInt64(x).multipliedReportingOverflow(by: UInt64(y))
        let (totalWorkgroups, overflowXYZ) = xy.multipliedReportingOverflow(by: UInt64(z))
        if x > dimensionMax || y > dimensionMax || z > dimensionMax || overflowXY || overflowXYZ || totalWorkgroups > maxLinearWorkgroups {
            return
                "dispatchWorkgroups(\(x), \(y), \(z)) exceeds maxComputeWorkgroupsPerDimension(\(dimensionMax)) or linear indexing workgroup limit(\(maxLinearWorkgroups))"
                as NSString
        }
        return nil
    }

    func validateDispatchIndirectSwift(indirectBuffer: WebGPU.Metal.Buffer, indirectOffset: UInt64) -> NSString? {
        let indirectUsageBit = WebGPU.BufferUsage.Indirect.rawValue
        let (endOffset, overflow) = indirectOffset.addingReportingOverflow(UInt64(3 * MemoryLayout<UInt32>.size))
        let usageRaw = indirectBuffer.usage().toRaw()
        if (indirectOffset % 4) != 0
            || (usageRaw & indirectUsageBit) == 0
            || overflow
            || endOffset > indirectBuffer.initialSize()
        {
            return
                "GPUComputePassEncoder.dispatchIndirect: (indirectOffset(\(indirectOffset)) mod 4) || !(indirectBuffer.usage(\(usageRaw)) & BufferUsage::Indirect(\(indirectUsageBit))) || indirectOffsetSum.hasOverflowed(\(overflow ? 1 : 0)) || (indirectOffsetSum(\(overflow ? 0 : endOffset)) > indirectBuffer.initialSize(\(indirectBuffer.initialSize())))"
                as NSString
        }
        return nil
    }

    func validateSetImmediatesSwift(rangeOffset: UInt32, dataSize: UInt) -> NSString? {
        let (endOffset, overflow) = UInt64(rangeOffset).addingReportingOverflow(UInt64(dataSize))
        let maxImmediateSize = m_device.ptr().limitsCopy().maxImmediateSize
        if (rangeOffset % 4) != 0 || (dataSize % 4) != 0 || overflow || endOffset > UInt64(maxImmediateSize) {
            return "GPUComputePassEncoder.setImmediates: invalid rangeOffset or contentSize"
        }
        return nil
    }
}
