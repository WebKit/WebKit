// Copyright (C) 2021-2024 Apple Inc. All rights reserved.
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

private import CxxStdlib
internal import Foundation
internal import Metal
import WebGPU_Internal.Adapter
import WebGPU_Internal.BindGroup
import WebGPU_Internal.BindGroupLayout
import WebGPU_Internal.Buffer
import WebGPU_Internal.ComputePipeline
import WebGPU_Internal.Device
import WebGPU_Internal.ExternalTexture
import WebGPU_Internal.PipelineLayout
import WebGPU_Internal.PresentationContext
import WebGPU_Internal.Queue
import WebGPU_Internal.RenderBundle
import WebGPU_Internal.RenderBundleEncoder
import WebGPU_Internal.RenderPipeline
import WebGPU_Internal.Sampler
import WebGPU_Internal.ShaderModule
import WebGPU_Internal.XRBinding
import WebGPU_Internal.XRProjectionLayer
import WebGPU_Internal.XRSubImage
import WebGPU_Internal.XRView
import WebGPU_Private.CxxBridgingPublic
internal import WebGPU_Private.WebGPUCpp
import wtf

@_expose(Cxx)
func bufferValidateMappedRangeBounds(_ buffer: WebGPU.Metal.Buffer, offset: UInt, rangeSize: UInt) -> Bool {
    buffer.validateMappedRangeBoundsSwift(offset: offset, rangeSize: rangeSize)
}

@_expose(Cxx)
func bufferErrorValidatingMapAsync(
    _ buffer: WebGPU.Metal.Buffer,
    modeRaw: UInt8,
    offset: UInt,
    rangeSize: UInt
) -> NSString? {
    buffer.errorValidatingMapAsyncSwift(modeRaw: modeRaw, offset: offset, rangeSize: rangeSize)
}

@_expose(Cxx)
func bufferSetLabel(_ buffer: WebGPU.Metal.Buffer, label: NSString?) {
    buffer.setLabelSwift(label)
}

@_expose(Cxx)
func bufferMapState(_ buffer: WebGPU.Metal.Buffer) -> WebGPU.BufferMapState {
    buffer.mapStateSwift()
}

@_expose(Cxx)
func bufferNeedsIndexValidation(
    _ buffer: WebGPU.Metal.Buffer,
    maxUnsignedIndex: UInt32,
    maxUshortIndex: UInt16
) -> Bool {
    buffer.needsIndexValidationSwift(maxUnsignedIndex: maxUnsignedIndex, maxUshortIndex: maxUshortIndex)
}

@_expose(Cxx)
func bufferSnapshotRangeBeforeClear(
    _ buffer: WebGPU.Metal.Buffer,
    queue: WebGPU.Metal.Queue,
    offset: UInt,
    size: UInt
) -> (any MTLBuffer)? {
    buffer.snapshotRangeBeforeClearSwift(queue: queue, offset: offset, size: size)
}

@_expose(Cxx)
func bufferVerifyIndexData(
    _ mtlBuffer: (any MTLBuffer)?,
    firstIndex: UInt32,
    indexCount: UInt32,
    vertexCount: UInt32,
    primitiveRestart: UInt32,
    isUInt16: Bool
) -> Bool {
    guard let mtlBuffer else {
        return false
    }
    let elementStride = isUInt16 ? MemoryLayout<UInt16>.stride : MemoryLayout<UInt32>.stride
    let elementCount = UInt64(mtlBuffer.length / elementStride)
    let endIndex = UInt64(firstIndex) + UInt64(indexCount)
    guard endIndex <= elementCount else {
        return false
    }
    if indexCount == 0 {
        return true
    }
    guard mtlBuffer.storageMode != .private && mtlBuffer.storageMode != .memoryless else {
        return false
    }
    guard isUInt16 else {
        return mtlBuffer.withTypedContents(as: UInt32.self) { indices in
            guard Int(endIndex) <= indices.count else { return false }
            let bound = vertexCount &+ primitiveRestart
            for i in Int(firstIndex)..<Int(endIndex) {
                let vertexIndex = primitiveRestart &+ indices[i]
                if vertexIndex >= bound {
                    return false
                }
            }
            return true
        }
    }
    return mtlBuffer.withTypedContents(as: UInt16.self) { indices in
        guard Int(endIndex) <= indices.count else { return false }
        let bound = UInt32(vertexCount) &+ primitiveRestart
        for i in Int(firstIndex)..<Int(endIndex) {
            let vertexIndex = UInt16(truncatingIfNeeded: primitiveRestart) &+ indices[i]
            if UInt32(vertexIndex) >= bound {
                return false
            }
        }
        return true
    }
}

extension WebGPU.Metal.Buffer {
    func validateMappedRangeBoundsSwift(offset: UInt, rangeSize: UInt) -> Bool {
        if m_state == .Destroyed {
            return false
        }
        if m_state != .Mapped && m_state != .MappedAtCreation {
            return false
        }
        if (offset % 8) != 0 || (rangeSize % 4) != 0 {
            return false
        }
        if offset < m_mappingRange.beginOffset {
            return false
        }
        let (endOffset, overflow) = offset.addingReportingOverflow(rangeSize)
        if overflow || endOffset > m_mappingRange.endOffset {
            return false
        }
        return true
    }

    func errorValidatingMapAsyncSwift(modeRaw: UInt8, offset: UInt, rangeSize: UInt) -> NSString? {
        if !isValid() {
            return "GPUBuffer.mapAsync: Buffer is not valid"
        }
        if (offset % 8) != 0 {
            return "GPUBuffer.mapAsync: Offset is not divisible by 8"
        }
        if (rangeSize % 4) != 0 {
            return "GPUBuffer.mapAsync: range size is not divisible by 4"
        }
        let (end, overflow) = UInt64(offset).addingReportingOverflow(UInt64(rangeSize))
        if overflow || end > currentSize() {
            return "GPUBuffer.mapAsync: offset and rangeSize overflowed"
        }
        if m_state != .Unmapped {
            return "GPUBuffer.mapAsync: state != Unmapped"
        }
        let mapModeRead = WebGPU.MapMode.Read.rawValue
        let mapModeWrite = WebGPU.MapMode.Write.rawValue
        if modeRaw != mapModeRead && modeRaw != mapModeWrite {
            return "GPUBuffer.mapAsync: readWriteModeFlags != Read && readWriteModeFlags != Write"
        }
        let usageRaw = m_usage.toRaw()
        if (modeRaw & mapModeRead) != 0 && (usageRaw & WebGPU.BufferUsage.MapRead.rawValue) == 0 {
            return "GPUBuffer.mapAsync: (mode & Read) && !(usage & Read)"
        }
        if (modeRaw & mapModeWrite) != 0 && (usageRaw & WebGPU.BufferUsage.MapWrite.rawValue) == 0 {
            return "GPUBuffer.mapAsync: (mode & Write) && !(usage & Write)"
        }
        return nil
    }

    func setLabelSwift(_ label: NSString?) {
        m_buffer?.label = label as Swift.String?
    }

    func mapStateSwift() -> WebGPU.BufferMapState {
        switch m_state {
        case .Mapped, .MappedAtCreation:
            return .Mapped
        case .MappingPending:
            return .Pending
        case .Unmapped, .Destroyed:
            return .Unmapped
        @unknown default:
            return .Unmapped
        }
    }

    func needsIndexValidationSwift(maxUnsignedIndex: UInt32, maxUshortIndex: UInt16) -> Bool {
        if m_drawIndexedCache.isEmpty() {
            return true
        }
        return maxUnsignedIndex >= m_minValidatedVertexCount || UInt32(maxUshortIndex) >= m_minValidatedVertexCount
    }

    func snapshotRangeBeforeClearSwift(queue: WebGPU.Metal.Queue, offset: UInt, size: UInt) -> (any MTLBuffer)? {
        guard let mtlBuffer = m_buffer else { return nil }
        let bufLen = UInt(mtlBuffer.length)
        if offset >= bufLen {
            return nil
        }
        let clampedSize = min(size, bufLen - offset)
        if clampedSize == 0 {
            return nil
        }
        guard let snapshot = m_device.ptr().safeCreateBuffer(clampedSize, .private, false, .defaultCache, .default) else {
            return nil
        }
        queue.copyBuffer(mtlBuffer, UInt64(offset), snapshot, 0, UInt64(clampedSize))
        return snapshot
    }

    func copy(from source: Span<UInt8>, offset: Int) {
        // FIXME (rdar://161274084): Swift doesn't have a lifetime-safe way to return a borrowed value from a refcounted object yet.
        let bufferContents = unsafe MutableSpan(_unsafeCxxSpan: getBufferContents())

        var destination = bufferContents._consumingExtracting(droppingFirst: offset)
        destination.copyMemory(from: source)
    }
}

@_expose(Cxx)
func bufferCopyFrom(_ buffer: WebGPU.Metal.Buffer, from data: WebGPU.SpanConstUInt8, offset: Int) {
    buffer.copy(from: unsafe Span<UInt8>(_unsafeCxxSpan: data), offset: offset)
}

// The caller resolves a missing size to the rest of the buffer, so `rangeSize` is always a size.
@_expose(Cxx)
func bufferGetMappedRange(_ buffer: WebGPU.Metal.Buffer, offset: UInt, rangeSize: UInt) -> WebGPU.SpanUInt8 {
    unsafe buffer.getMappedRangeSpan(offset: offset, rangeSize: rangeSize)
}

extension WebGPU.SpanUInt8 {
    /// A default-constructed, zero-length span: a null base pointer that's never read through.
    ///
    /// Marked `@safe` because the empty case carries no risk.
    @safe
    fileprivate static var empty: WebGPU.SpanUInt8 {
        unsafe WebGPU.SpanUInt8()
    }
}

extension WebGPU.Metal.Buffer {
    func getMappedRangeSpan(offset: UInt, rangeSize: UInt) -> WebGPU.SpanUInt8 {
        if !isValid() {
            return .empty
        }

        guard let offset = Int(exactly: offset), let rangeSize = Int(exactly: rangeSize) else {
            return .empty
        }

        if !validateGetMappedRange(offset, rangeSize) {
            return .empty
        }

        m_mappedRanges.add(.init(UInt(offset), UInt(offset + rangeSize)))
        m_mappedRanges.compact()

        if m_buffer.storageMode == .private || m_buffer.storageMode == .memoryless || m_buffer.length == 0 {
            return .empty
        }

        return unsafe getBufferContents().subspan(offset, rangeSize)
    }
}
