// Copyright (c) 2026 Apple Inc. All rights reserved.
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
// THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

// swift-format-ignore-file: AllPublicDeclarationsHaveDocumentation

internal import Foundation
public import IOSurface
internal import Metal
internal import QuartzCore

// MARK: - SwiftWebGPUCommandBuffer

public final class SwiftWebGPUCommandBuffer {
    weak var deviceRef: SwiftWebGPUDevice?
    let mtlCommandBuffer: (any MTLCommandBuffer)?
    private var preCommitHandlers: [() -> Bool]
    private var postCommitHandlers: [@Sendable () -> Void]
    private(set) var lastErrorMessage: String?
    private(set) var isSubmitted: Bool = false
    public private(set) var isValid: Bool

    init(
        device: SwiftWebGPUDevice?,
        mtlCommandBuffer: (any MTLCommandBuffer)?,
        preCommitHandlers: [() -> Bool],
        postCommitHandlers: [@Sendable () -> Void],
        lastError: String?,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.mtlCommandBuffer = mtlCommandBuffer
        self.preCommitHandlers = preCommitHandlers
        self.postCommitHandlers = postCommitHandlers
        self.lastErrorMessage = lastError
        self.isValid = isValid
    }

    deinit {
        for h in postCommitHandlers {
            h()
        }
    }

    static func createInvalid(device: SwiftWebGPUDevice?, error: String? = nil) -> SwiftWebGPUCommandBuffer {
        SwiftWebGPUCommandBuffer(
            device: device,
            mtlCommandBuffer: nil,
            preCommitHandlers: [],
            postCommitHandlers: [],
            lastError: error,
            isValid: false
        )
    }

    func markSubmitted() {
        isSubmitted = true
    }

    func runPreCommitHandlers() -> Bool {
        var ok = true
        for h in preCommitHandlers {
            ok = h() && ok
        }
        preCommitHandlers.removeAll()
        return ok
    }

    func takePostCommitHandlers() -> [@Sendable () -> Void] {
        let handlers = postCommitHandlers
        postCommitHandlers.removeAll()
        return handlers
    }

    func runPostCommitHandlers() {
        for h in takePostCommitHandlers() {
            h()
        }
    }

    public func setLabel(_ label: String) {
        mtlCommandBuffer?.label = label
    }
}

// MARK: - SwiftWebGPUCommandEncoder

public final class SwiftWebGPUCommandEncoder {
    enum State {
        case open
        case locked
        case ended
    }

    weak var deviceRef: SwiftWebGPUDevice?
    private var mtlCommandBuffer: (any MTLCommandBuffer)?
    private var blitEncoder: (any MTLBlitCommandEncoder)?
    private var state: State
    private var debugGroupDepth: Int = 0
    private var lastError: String?
    private var preCommitHandlers: [() -> Bool] = []
    private var postCommitHandlers: [@Sendable () -> Void] = []
    private var leasedImmediateSlabs: Set<UInt64> = []
    public private(set) var isValid: Bool

    init(device: SwiftWebGPUDevice, mtlCommandBuffer: (any MTLCommandBuffer)?, label: String, isValid: Bool) {
        self.deviceRef = device
        self.mtlCommandBuffer = mtlCommandBuffer
        self.state = isValid ? .open : .ended
        self.isValid = isValid
        if !label.isEmpty {
            mtlCommandBuffer?.label = label
        }
    }

    deinit {
        for h in postCommitHandlers {
            h()
        }
    }

    func allocateImmediateSlot(bytes: [UInt8], byteCount: Int) -> (buffer: any MTLBuffer, offset: Int)? {
        guard let device = deviceRef, byteCount > 0, byteCount <= SwiftImmediateBufferPool.slotStride else { return nil }
        let pool = device.immediateBufferPool
        guard let alloc = pool.allocate(mtlDevice: device.mtlDevice, alreadyLeasedByEncoder: &leasedImmediateSlabs) else {
            return nil
        }
        if alloc.acquiredNewLease {
            let slabID = alloc.slabID
            postCommitHandlers.append {
                pool.releaseLease(slabID: slabID)
            }
        }
        alloc.buffer.copyFromBytes(bytes, offset: alloc.offset, sourceOffset: 0, byteCount: byteCount)
        return (alloc.buffer, alloc.offset)
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUCommandEncoder {
        SwiftWebGPUCommandEncoder(device: device, mtlCommandBuffer: nil, label: "", isValid: false)
    }

    static func create(device: SwiftWebGPUDevice, label: String) -> SwiftWebGPUCommandEncoder {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        guard let cb = device.defaultQueue.makeCommandBuffer() else {
            device.generateInternalError("GPUCommandEncoder: failed to create Metal command buffer")
            return createInvalid(device: device)
        }
        return SwiftWebGPUCommandEncoder(device: device, mtlCommandBuffer: cb, label: label, isValid: true)
    }

    func endBlitEncoderIfNeeded() {
        if let blit = blitEncoder {
            blit.endEncoding()
            blitEncoder = nil
        }
    }

    func ensureBlitEncoder() -> (any MTLBlitCommandEncoder)? {
        if let blit = blitEncoder { return blit }
        guard let cb = mtlCommandBuffer else { return nil }
        let blit = cb.makeBlitCommandEncoder()
        blitEncoder = blit
        return blit
    }

    func clearMTLBuffer(_ buffer: any MTLBuffer, range: Range<Int>) {
        guard !range.isEmpty, let blit = ensureBlitEncoder() else { return }
        #if WTF_PLATFORM_WATCHOS
        blit.__fill(buffer, range: NSRange(location: range.lowerBound, length: range.count), value: 0)
        #else
        blit.fill(buffer: buffer, range: range, value: 0)
        #endif
    }

    func unlock(error: String?) {
        if state == .locked {
            state = .open
        }
        if let error {
            makeInvalid(error)
        }
    }

    public func setLabel(_ label: String) {
        mtlCommandBuffer?.label = label
    }

    public func makeInvalid(_ error: String) {
        if lastError == nil {
            lastError = error
        }
        isValid = false
        endBlitEncoderIfNeeded()
    }

    public func pushDebugGroup(_ label: String) {
        guard isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.pushDebugGroup: encoder not open")
            return
        }
        debugGroupDepth += 1
        mtlCommandBuffer?.pushDebugGroup(label)
    }

    public func popDebugGroup() {
        guard isValid, state == .open, debugGroupDepth > 0 else {
            makeInvalid("GPUCommandEncoder.popDebugGroup: unmatched popDebugGroup")
            return
        }
        debugGroupDepth -= 1
        mtlCommandBuffer?.popDebugGroup()
    }

    public func insertDebugMarker(_ label: String) {
        guard isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.insertDebugMarker: encoder not open")
            return
        }
        _ = label
    }

    public func copyBufferToBuffer(
        source: SwiftWebGPUBuffer,
        sourceOffset: UInt64,
        destination: SwiftWebGPUBuffer,
        destinationOffset: UInt64,
        size: UInt64
    ) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.copyBufferToBuffer: encoder not open")
            return
        }
        guard source.isValid, destination.isValid, source.deviceRef === device, destination.deviceRef === device,
            source !== destination, !source.isDestroyed, !destination.isDestroyed,
            source.usage.contains(.copySource), destination.usage.contains(.copyDestination),
            (sourceOffset % 4) == 0, (destinationOffset % 4) == 0, (size % 4) == 0,
            sourceOffset <= source.size, size <= source.size - sourceOffset,
            destinationOffset <= destination.size, size <= destination.size - destinationOffset
        else {
            makeInvalid("GPUCommandEncoder.copyBufferToBuffer: validation failed")
            return
        }
        if size == 0 { return }
        source.ensureInitialized(on: self)
        destination.ensureInitialized(on: self)
        guard let srcMTL = source.mtlBuffer, let dstMTL = destination.mtlBuffer, let blit = ensureBlitEncoder() else {
            return
        }
        blit.copy(from: srcMTL, sourceOffset: Int(sourceOffset), to: dstMTL, destinationOffset: Int(destinationOffset), size: Int(size))
    }

    public func copyBufferToTexture(
        sourceBuffer: SwiftWebGPUBuffer,
        sourceOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        destinationTexture: SwiftWebGPUTexture,
        mipLevel: UInt32,
        originX: UInt32,
        originY: UInt32,
        originZ: UInt32,
        aspectRaw: UInt8,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.copyBufferToTexture: encoder not open")
            return
        }
        guard sourceBuffer.isValid, destinationTexture.isValid,
            sourceBuffer.deviceRef === device, destinationTexture.deviceRef === device,
            !sourceBuffer.isDestroyed, !destinationTexture.isDestroyed,
            sourceBuffer.usage.contains(.copySource), destinationTexture.usage.contains(.copyDestination),
            mipLevel < destinationTexture.mipLevelCount
        else {
            makeInvalid("GPUCommandEncoder.copyBufferToTexture: validation failed")
            return
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 { return }
        sourceBuffer.ensureInitialized(on: self)
        let block = SwiftWebGPUMetal.blockDimensions(destinationTexture.format)
        let blocksW = (width + block.width - 1) / block.width
        let blocksH = (height + block.height - 1) / block.height
        let bpr = hasBytesPerRow ? UInt64(bytesPerRow) : UInt64(blocksW) * UInt64(block.byteSize)
        let rpi = hasRowsPerImage ? UInt64(rowsPerImage) : UInt64(blocksH)
        guard let srcMTL = sourceBuffer.mtlBuffer, let dstMTL = destinationTexture.mtlTexture, let blit = ensureBlitEncoder() else {
            return
        }
        let aspect = SwiftTextureAspect(rawValue: aspectRaw) ?? .all
        var options: MTLBlitOption = []
        if aspect == .depthOnly { options = .depthFromDepthStencil }
        if aspect == .stencilOnly { options = .stencilFromDepthStencil }
        let bpi = bpr * rpi
        if destinationTexture.dimension == .d3 {
            blit.copy(
                from: srcMTL,
                sourceOffset: Int(sourceOffset),
                sourceBytesPerRow: Int(bpr),
                sourceBytesPerImage: Int(bpi),
                sourceSize: MTLSize(width: Int(width), height: Int(height), depth: Int(depthOrArrayLayers)),
                to: dstMTL,
                destinationSlice: 0,
                destinationLevel: Int(mipLevel),
                destinationOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: Int(originZ)),
                options: options
            )
        } else {
            for layer in 0..<Int(depthOrArrayLayers) {
                blit.copy(
                    from: srcMTL,
                    sourceOffset: Int(sourceOffset) + layer * Int(bpi),
                    sourceBytesPerRow: Int(bpr),
                    sourceBytesPerImage: Int(bpi),
                    sourceSize: MTLSize(width: Int(width), height: Int(height), depth: 1),
                    to: dstMTL,
                    destinationSlice: Int(originZ) + layer,
                    destinationLevel: Int(mipLevel),
                    destinationOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: 0),
                    options: options
                )
            }
        }
        destinationTexture.markInitialized(mipLevel: mipLevel, baseSlice: originZ, sliceCount: depthOrArrayLayers)
    }

    public func copyTextureToBuffer(
        sourceTexture: SwiftWebGPUTexture,
        mipLevel: UInt32,
        originX: UInt32,
        originY: UInt32,
        originZ: UInt32,
        aspectRaw: UInt8,
        destinationBuffer: SwiftWebGPUBuffer,
        destinationOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.copyTextureToBuffer: encoder not open")
            return
        }
        guard sourceTexture.isValid, destinationBuffer.isValid,
            sourceTexture.deviceRef === device, destinationBuffer.deviceRef === device,
            !sourceTexture.isDestroyed, !destinationBuffer.isDestroyed,
            sourceTexture.usage.contains(.copySource), destinationBuffer.usage.contains(.copyDestination),
            mipLevel < sourceTexture.mipLevelCount
        else {
            makeInvalid("GPUCommandEncoder.copyTextureToBuffer: validation failed")
            return
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 { return }
        destinationBuffer.ensureInitialized(on: self)
        let block = SwiftWebGPUMetal.blockDimensions(sourceTexture.format)
        let blocksW = (width + block.width - 1) / block.width
        let blocksH = (height + block.height - 1) / block.height
        let bpr = hasBytesPerRow ? UInt64(bytesPerRow) : UInt64(blocksW) * UInt64(block.byteSize)
        let rpi = hasRowsPerImage ? UInt64(rowsPerImage) : UInt64(blocksH)
        let bpi = bpr * rpi
        guard let srcMTL = sourceTexture.mtlTexture, let dstMTL = destinationBuffer.mtlBuffer, let blit = ensureBlitEncoder() else {
            return
        }
        let aspect = SwiftTextureAspect(rawValue: aspectRaw) ?? .all
        var options: MTLBlitOption = []
        if aspect == .depthOnly { options = .depthFromDepthStencil }
        if aspect == .stencilOnly { options = .stencilFromDepthStencil }
        if sourceTexture.dimension == .d3 {
            blit.copy(
                from: srcMTL,
                sourceSlice: 0,
                sourceLevel: Int(mipLevel),
                sourceOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: Int(originZ)),
                sourceSize: MTLSize(width: Int(width), height: Int(height), depth: Int(depthOrArrayLayers)),
                to: dstMTL,
                destinationOffset: Int(destinationOffset),
                destinationBytesPerRow: Int(bpr),
                destinationBytesPerImage: Int(bpi),
                options: options
            )
        } else {
            for layer in 0..<Int(depthOrArrayLayers) {
                blit.copy(
                    from: srcMTL,
                    sourceSlice: Int(originZ) + layer,
                    sourceLevel: Int(mipLevel),
                    sourceOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: 0),
                    sourceSize: MTLSize(width: Int(width), height: Int(height), depth: 1),
                    to: dstMTL,
                    destinationOffset: Int(destinationOffset) + layer * Int(bpi),
                    destinationBytesPerRow: Int(bpr),
                    destinationBytesPerImage: Int(bpi),
                    options: options
                )
            }
        }
    }

    public func copyTextureToTexture(
        sourceTexture: SwiftWebGPUTexture,
        sourceMipLevel: UInt32,
        sourceOriginX: UInt32,
        sourceOriginY: UInt32,
        sourceOriginZ: UInt32,
        destinationTexture: SwiftWebGPUTexture,
        destinationMipLevel: UInt32,
        destinationOriginX: UInt32,
        destinationOriginY: UInt32,
        destinationOriginZ: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.copyTextureToTexture: encoder not open")
            return
        }
        guard sourceTexture.isValid, destinationTexture.isValid,
            sourceTexture.deviceRef === device, destinationTexture.deviceRef === device,
            !sourceTexture.isDestroyed, !destinationTexture.isDestroyed,
            sourceTexture.usage.contains(.copySource), destinationTexture.usage.contains(.copyDestination)
        else {
            makeInvalid("GPUCommandEncoder.copyTextureToTexture: validation failed")
            return
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 { return }
        guard let srcMTL = sourceTexture.mtlTexture, let dstMTL = destinationTexture.mtlTexture, let blit = ensureBlitEncoder() else {
            return
        }
        if sourceTexture.dimension == .d3 || destinationTexture.dimension == .d3 {
            blit.copy(
                from: srcMTL,
                sourceSlice: sourceTexture.dimension == .d3 ? 0 : Int(sourceOriginZ),
                sourceLevel: Int(sourceMipLevel),
                sourceOrigin: MTLOrigin(
                    x: Int(sourceOriginX),
                    y: Int(sourceOriginY),
                    z: sourceTexture.dimension == .d3 ? Int(sourceOriginZ) : 0
                ),
                sourceSize: MTLSize(width: Int(width), height: Int(height), depth: Int(depthOrArrayLayers)),
                to: dstMTL,
                destinationSlice: destinationTexture.dimension == .d3 ? 0 : Int(destinationOriginZ),
                destinationLevel: Int(destinationMipLevel),
                destinationOrigin: MTLOrigin(
                    x: Int(destinationOriginX),
                    y: Int(destinationOriginY),
                    z: destinationTexture.dimension == .d3 ? Int(destinationOriginZ) : 0
                )
            )
        } else {
            for layer in 0..<Int(depthOrArrayLayers) {
                blit.copy(
                    from: srcMTL,
                    sourceSlice: Int(sourceOriginZ) + layer,
                    sourceLevel: Int(sourceMipLevel),
                    sourceOrigin: MTLOrigin(x: Int(sourceOriginX), y: Int(sourceOriginY), z: 0),
                    sourceSize: MTLSize(width: Int(width), height: Int(height), depth: 1),
                    to: dstMTL,
                    destinationSlice: Int(destinationOriginZ) + layer,
                    destinationLevel: Int(destinationMipLevel),
                    destinationOrigin: MTLOrigin(x: Int(destinationOriginX), y: Int(destinationOriginY), z: 0)
                )
            }
        }
        destinationTexture.markInitialized(mipLevel: destinationMipLevel, baseSlice: destinationOriginZ, sliceCount: depthOrArrayLayers)
    }

    public func clearBuffer(_ buffer: SwiftWebGPUBuffer, offset: UInt64, hasSize: Bool, size reqSize: UInt64) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.clearBuffer: encoder not open")
            return
        }
        let resolvedSize = hasSize ? reqSize : (offset <= buffer.size ? buffer.size - offset : 0)
        guard buffer.isValid, buffer.deviceRef === device, !buffer.isDestroyed,
            buffer.usage.contains(.copyDestination),
            (offset % 4) == 0, (resolvedSize % 4) == 0,
            offset <= buffer.size, resolvedSize <= buffer.size - offset
        else {
            makeInvalid("GPUCommandEncoder.clearBuffer: validation failed")
            return
        }
        if resolvedSize == 0 { return }
        guard let mtlBuf = buffer.mtlBuffer else { return }
        clearMTLBuffer(mtlBuf, range: Int(offset)..<Int(offset + resolvedSize))
        if offset == 0 && resolvedSize == buffer.size {
            buffer.markInitialized()
        }
    }

    public func writeTimestamp(querySet: SwiftWebGPUQuerySet, queryIndex: UInt32) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.writeTimestamp: encoder not open")
            return
        }
        guard querySet.isValid, querySet.deviceRef === device, !querySet.isDestroyed,
            querySet.queryType == .timestamp, queryIndex < querySet.count
        else {
            makeInvalid("GPUCommandEncoder.writeTimestamp: invalid querySet or index")
            return
        }
        if let sampleBuf = querySet.counterSampleBuffer, let blit = ensureBlitEncoder() {
            blit.sampleCounters(sampleBuffer: sampleBuf, sampleIndex: Int(queryIndex), barrier: true)
            querySet.markSlotWritten(queryIndex)
        }
    }

    public func resolveQuerySet(
        querySet: SwiftWebGPUQuerySet,
        firstQuery: UInt32,
        queryCount: UInt32,
        destination: SwiftWebGPUBuffer,
        destinationOffset: UInt64
    ) {
        guard let device = deviceRef, isValid, state == .open else {
            makeInvalid("GPUCommandEncoder.resolveQuerySet: encoder not open")
            return
        }
        guard querySet.isValid, destination.isValid,
            querySet.deviceRef === device, destination.deviceRef === device,
            !querySet.isDestroyed, !destination.isDestroyed,
            destination.usage.contains(.queryResolve),
            (destinationOffset % 256) == 0,
            UInt64(firstQuery) + UInt64(queryCount) <= UInt64(querySet.count),
            destinationOffset + UInt64(queryCount) * 8 <= destination.size
        else {
            makeInvalid("GPUCommandEncoder.resolveQuerySet: validation failed")
            return
        }
        if queryCount == 0 { return }
        guard let dstMTL = destination.mtlBuffer, let blit = ensureBlitEncoder() else { return }
        switch querySet.queryType {
        case .occlusion:
            if let visBuf = querySet.visibilityBuffer {
                blit.copy(
                    from: visBuf,
                    sourceOffset: Int(firstQuery) * 8,
                    to: dstMTL,
                    destinationOffset: Int(destinationOffset),
                    size: Int(queryCount) * 8
                )
            }
        case .timestamp:
            if let sampleBuf = querySet.counterSampleBuffer {
                let range = Int(firstQuery)..<Int(firstQuery + queryCount)
                #if WTF_PLATFORM_WATCHOS
                blit.__resolveCounters(
                    sampleBuf,
                    in: NSRange(location: range.lowerBound, length: range.count),
                    destinationBuffer: dstMTL,
                    destinationOffset: Int(destinationOffset)
                )
                #else
                blit.resolveCounters(sampleBuf, range: range, destinationBuffer: dstMTL, destinationOffset: Int(destinationOffset))
                #endif
            }
        case nil:
            break
        }
    }

    public func beginComputePass(
        label: String,
        timestampQuerySet: SwiftWebGPUQuerySet?,
        hasBeginningIndex: Bool,
        beginningIndex: UInt32,
        hasEndIndex: Bool,
        endIndex: UInt32
    ) -> SwiftWebGPUComputePassEncoder {
        guard let device = deviceRef else {
            return SwiftWebGPUComputePassEncoder.createInvalid(device: nil, parent: self)
        }
        guard isValid, state == .open, let cb = mtlCommandBuffer else {
            makeInvalid("GPUCommandEncoder.beginComputePass: encoder not open")
            return SwiftWebGPUComputePassEncoder.createInvalid(device: device, parent: self)
        }
        endBlitEncoderIfNeeded()
        let desc = MTLComputePassDescriptor()
        if let qs = timestampQuerySet {
            guard qs.isValid, qs.deviceRef === device, !qs.isDestroyed, qs.queryType == .timestamp else {
                makeInvalid("GPUCommandEncoder.beginComputePass: invalid timestampWrites")
                return SwiftWebGPUComputePassEncoder.createInvalid(device: device, parent: self)
            }
            if let sampleBuf = qs.counterSampleBuffer {
                let att = desc.sampleBufferAttachments[0]
                att?.sampleBuffer = sampleBuf
                if hasBeginningIndex && beginningIndex < qs.count {
                    att?.startOfEncoderSampleIndex = Int(beginningIndex)
                    qs.markSlotWritten(beginningIndex)
                }
                if hasEndIndex && endIndex < qs.count {
                    att?.endOfEncoderSampleIndex = Int(endIndex)
                    qs.markSlotWritten(endIndex)
                }
            }
        }
        guard let mtlEnc = cb.makeComputeCommandEncoder(descriptor: desc) else {
            makeInvalid("GPUCommandEncoder.beginComputePass: failed to create Metal compute encoder")
            return SwiftWebGPUComputePassEncoder.createInvalid(device: device, parent: self)
        }
        if !label.isEmpty { mtlEnc.label = label }
        state = .locked
        return SwiftWebGPUComputePassEncoder(device: device, parent: self, mtlEncoder: mtlEnc, isValid: true)
    }

    public func beginInvalidComputePass(_ error: String) -> SwiftWebGPUComputePassEncoder {
        makeInvalid(error)
        return SwiftWebGPUComputePassEncoder.createInvalid(device: deviceRef, parent: self)
    }

    public func beginRenderPass(
        label: String,
        colorAttachments: [SwiftWebGPURenderPassColorAttachmentDesc],
        depthStencilAttachment: SwiftWebGPURenderPassDepthStencilAttachmentDesc?,
        occlusionQuerySet: SwiftWebGPUQuerySet?,
        timestampQuerySet: SwiftWebGPUQuerySet?,
        hasBeginningIndex: Bool,
        beginningIndex: UInt32,
        hasEndIndex: Bool,
        endIndex: UInt32,
        maxDrawCount: UInt64
    ) -> SwiftWebGPURenderPassEncoder {
        guard let device = deviceRef else {
            return SwiftWebGPURenderPassEncoder.createInvalid(device: nil, parent: self)
        }
        guard isValid, state == .open, let cb = mtlCommandBuffer else {
            makeInvalid("GPUCommandEncoder.beginRenderPass: encoder not open")
            return SwiftWebGPURenderPassEncoder.createInvalid(device: device, parent: self)
        }
        endBlitEncoderIfNeeded()

        let rpd = MTLRenderPassDescriptor()
        var targetWidth: UInt32 = 0
        var targetHeight: UInt32 = 0
        var colorFormats: [SwiftTextureFormat?] = []
        colorFormats.reserveCapacity(colorAttachments.count)

        for (idx, ca) in colorAttachments.enumerated() {
            if !ca.present {
                colorFormats.append(nil)
                continue
            }
            let view = ca.view ?? ca.texture?.defaultView()
            guard let view, view.isValid, view.deviceRef === device, let mtlTex = view.mtlTexture else {
                makeInvalid("GPUCommandEncoder.beginRenderPass: invalid color attachment view")
                return SwiftWebGPURenderPassEncoder.createInvalid(device: device, parent: self)
            }
            colorFormats.append(view.format)
            if targetWidth == 0 {
                targetWidth = view.width
                targetHeight = view.height
            }
            let att = rpd.colorAttachments[idx]
            att?.texture = mtlTex
            if ca.hasDepthSlice {
                att?.depthPlane = Int(ca.depthSlice)
            }
            att?.loadAction = (SwiftLoadOp(rawValue: ca.loadOpRaw) == .clear) ? .clear : .load
            att?.clearColor = MTLClearColor(red: ca.clearR, green: ca.clearG, blue: ca.clearB, alpha: ca.clearA)
            let storeOp = SwiftStoreOp(rawValue: ca.storeOpRaw) ?? .store
            if let resolveView = ca.resolveView ?? ca.resolveTexture?.defaultView(), let resolveMTL = resolveView.mtlTexture {
                att?.resolveTexture = resolveMTL
                att?.storeAction = storeOp == .store ? .storeAndMultisampleResolve : .multisampleResolve
            } else {
                att?.storeAction = storeOp == .store ? .store : .dontCare
            }
        }

        var dsFormat: SwiftTextureFormat? = nil
        var depthReadOnly = false
        var stencilReadOnly = false
        if let dsa = depthStencilAttachment {
            let view = dsa.view ?? dsa.texture?.defaultView()
            guard let view, view.isValid, view.deviceRef === device, let mtlTex = view.mtlTexture else {
                makeInvalid("GPUCommandEncoder.beginRenderPass: invalid depth-stencil attachment")
                return SwiftWebGPURenderPassEncoder.createInvalid(device: device, parent: self)
            }
            dsFormat = view.format
            depthReadOnly = dsa.depthReadOnly
            stencilReadOnly = dsa.stencilReadOnly
            if targetWidth == 0 {
                targetWidth = view.width
                targetHeight = view.height
            }
            if SwiftWebGPUMetal.isDepthFormat(view.format) {
                rpd.depthAttachment.texture = mtlTex
                rpd.depthAttachment.clearDepth = Double(dsa.depthClearValue)
                rpd.depthAttachment.loadAction =
                    (dsa.hasDepthLoadOp && SwiftLoadOp(rawValue: dsa.depthLoadOpRaw) == .clear) ? .clear : .load
                rpd.depthAttachment.storeAction =
                    (dsa.hasDepthStoreOp && SwiftStoreOp(rawValue: dsa.depthStoreOpRaw) == .discard) ? .dontCare : .store
            }
            if SwiftWebGPUMetal.isStencilFormat(view.format) {
                rpd.stencilAttachment.texture = mtlTex
                rpd.stencilAttachment.clearStencil = dsa.stencilClearValue
                rpd.stencilAttachment.loadAction =
                    (dsa.hasStencilLoadOp && SwiftLoadOp(rawValue: dsa.stencilLoadOpRaw) == .clear) ? .clear : .load
                rpd.stencilAttachment.storeAction =
                    (dsa.hasStencilStoreOp && SwiftStoreOp(rawValue: dsa.stencilStoreOpRaw) == .discard) ? .dontCare : .store
            }
        }

        if let oqs = occlusionQuerySet {
            guard oqs.isValid, oqs.deviceRef === device, !oqs.isDestroyed, oqs.queryType == .occlusion else {
                makeInvalid("GPUCommandEncoder.beginRenderPass: invalid occlusionQuerySet")
                return SwiftWebGPURenderPassEncoder.createInvalid(device: device, parent: self)
            }
            rpd.visibilityResultBuffer = oqs.visibilityBuffer
        }

        if let tqs = timestampQuerySet, tqs.isValid, tqs.queryType == .timestamp, let sampleBuf = tqs.counterSampleBuffer {
            let att = rpd.sampleBufferAttachments[0]
            att?.sampleBuffer = sampleBuf
            if hasBeginningIndex && beginningIndex < tqs.count {
                att?.startOfVertexSampleIndex = Int(beginningIndex)
                tqs.markSlotWritten(beginningIndex)
            }
            if hasEndIndex && endIndex < tqs.count {
                att?.endOfFragmentSampleIndex = Int(endIndex)
                tqs.markSlotWritten(endIndex)
            }
        }

        guard let mtlEnc = cb.makeRenderCommandEncoder(descriptor: rpd) else {
            makeInvalid("GPUCommandEncoder.beginRenderPass: failed to create Metal render encoder")
            return SwiftWebGPURenderPassEncoder.createInvalid(device: device, parent: self)
        }
        if !label.isEmpty { mtlEnc.label = label }
        state = .locked
        return SwiftWebGPURenderPassEncoder(
            device: device,
            parent: self,
            mtlEncoder: mtlEnc,
            targetWidth: max(targetWidth, 1),
            targetHeight: max(targetHeight, 1),
            colorFormats: colorFormats,
            depthStencilFormat: dsFormat,
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly,
            occlusionQuerySet: occlusionQuerySet,
            maxDrawCount: maxDrawCount,
            isValid: true
        )
    }

    public func beginInvalidRenderPass(_ error: String) -> SwiftWebGPURenderPassEncoder {
        makeInvalid(error)
        return SwiftWebGPURenderPassEncoder.createInvalid(device: deviceRef, parent: self)
    }

    public func finish(label: String) -> SwiftWebGPUCommandBuffer {
        guard let device = deviceRef else {
            return SwiftWebGPUCommandBuffer.createInvalid(device: nil, error: "Missing device")
        }
        endBlitEncoderIfNeeded()
        if !isValid || state != .open || debugGroupDepth != 0 {
            let err = lastError ?? (state == .locked ? "Command encoder has an unfinished pass" : "Invalid command encoder")
            state = .ended
            isValid = false
            mtlCommandBuffer = nil
            let post = postCommitHandlers
            postCommitHandlers.removeAll()
            for h in post {
                h()
            }
            device.generateValidationError("GPUCommandEncoder.finish: \(err)")
            return SwiftWebGPUCommandBuffer.createInvalid(device: device, error: err)
        }
        state = .ended
        let cb = mtlCommandBuffer
        mtlCommandBuffer = nil
        if !label.isEmpty {
            cb?.label = label
        }
        let pre = preCommitHandlers
        let post = postCommitHandlers
        preCommitHandlers.removeAll()
        postCommitHandlers.removeAll()
        return SwiftWebGPUCommandBuffer(
            device: device,
            mtlCommandBuffer: cb,
            preCommitHandlers: pre,
            postCommitHandlers: post,
            lastError: nil,
            isValid: cb != nil
        )
    }
}

// MARK: - SwiftWebGPUComputePassEncoder

public final class SwiftWebGPUComputePassEncoder {
    weak var deviceRef: SwiftWebGPUDevice?
    weak var parentEncoder: SwiftWebGPUCommandEncoder?
    private var mtlEncoder: (any MTLComputeCommandEncoder)?
    private var pipeline: SwiftWebGPUComputePipeline?
    private var bindGroups: [UInt32: (SwiftWebGPUBindGroup, [UInt32])] = [:]
    private var immediateData = [UInt8](repeating: 0, count: 64)
    private var immediateDirty: Bool = true
    private var cachedImmediateSlot: (buffer: any MTLBuffer, offset: Int, size: UInt32)?
    private var debugGroupDepth: Int = 0
    private var ended: Bool = false
    private var lastError: String?
    public private(set) var isValid: Bool

    init(device: SwiftWebGPUDevice?, parent: SwiftWebGPUCommandEncoder?, mtlEncoder: (any MTLComputeCommandEncoder)?, isValid: Bool) {
        self.deviceRef = device
        self.parentEncoder = parent
        self.mtlEncoder = mtlEncoder
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?, parent: SwiftWebGPUCommandEncoder?) -> SwiftWebGPUComputePassEncoder {
        SwiftWebGPUComputePassEncoder(device: device, parent: parent, mtlEncoder: nil, isValid: false)
    }

    private func fail(_ msg: String) {
        if lastError == nil { lastError = msg }
        isValid = false
    }

    public func setPipeline(_ pipeline: SwiftWebGPUComputePipeline) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard pipeline.isValid, pipeline.deviceRef === device, let pso = pipeline.mtlPipelineState else {
            fail("GPUComputePassEncoder.setPipeline: invalid compute pipeline")
            return
        }
        self.pipeline = pipeline
        mtlEncoder?.setComputePipelineState(pso)
    }

    public func setBindGroup(index: UInt32, bindGroup: SwiftWebGPUBindGroup?, dynamicOffsets: [UInt32]) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard index < device.limitsValue.maxBindGroups else {
            fail("GPUComputePassEncoder.setBindGroup: index out of range")
            return
        }
        guard let bindGroup else {
            bindGroups.removeValue(forKey: index)
            return
        }
        guard bindGroup.isValid, bindGroup.deviceRef === device else {
            fail("GPUComputePassEncoder.setBindGroup: invalid bind group")
            return
        }
        bindGroups[index] = (bindGroup, dynamicOffsets)
        if let argBuf = bindGroup.computeArgumentBuffer {
            mtlEncoder?.setBuffer(argBuf, offset: 0, index: Int(index))
        }
        for res in bindGroup.resources {
            mtlEncoder?.useResource(res.resource, usage: res.usage)
        }
    }

    public func setImmediates(rangeOffset: UInt32, bytes: [UInt8]) {
        guard let device = deviceRef, isValid, !ended else { return }
        let byteCount = bytes.count
        guard (rangeOffset % 4) == 0, (byteCount % 4) == 0,
            UInt64(rangeOffset) + UInt64(byteCount) <= UInt64(device.limitsValue.maxImmediateSize)
        else {
            fail("GPUComputePassEncoder.setImmediates: range out of bounds")
            return
        }
        for (i, byte) in bytes.enumerated() {
            immediateData[Int(rangeOffset) &+ i] = byte
        }
        immediateDirty = true
    }

    private func flushImmediatesIfNeeded(
        device: SwiftWebGPUDevice,
        pipeline: SwiftWebGPUComputePipeline,
        enc: any MTLComputeCommandEncoder
    ) {
        guard pipeline.immediateSize > 0 else { return }
        if immediateDirty || (cachedImmediateSlot?.size ?? 0) < pipeline.immediateSize {
            guard let slot = parentEncoder?.allocateImmediateSlot(bytes: immediateData, byteCount: Int(pipeline.immediateSize)) else {
                return
            }
            cachedImmediateSlot = (slot.buffer, slot.offset, pipeline.immediateSize)
            immediateDirty = false
        }
        if let slot = cachedImmediateSlot {
            enc.setBuffer(slot.buffer, offset: slot.offset, index: Int(device.limitsValue.maxBindGroups))
        }
    }

    public func dispatch(x: UInt32, y: UInt32, z: UInt32) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard let pipeline, let enc = mtlEncoder else {
            fail("GPUComputePassEncoder.dispatch: no pipeline set")
            return
        }
        let maxDim = device.limitsValue.maxComputeWorkgroupsPerDimension
        guard x <= maxDim && y <= maxDim && z <= maxDim else {
            fail("GPUComputePassEncoder.dispatch: workgroup count exceeds device limits")
            return
        }
        if x == 0 || y == 0 || z == 0 { return }
        flushImmediatesIfNeeded(device: device, pipeline: pipeline, enc: enc)
        enc.dispatchThreadgroups(
            MTLSize(width: Int(x), height: Int(y), depth: Int(z)),
            threadsPerThreadgroup: pipeline.threadsPerThreadgroup
        )
    }

    public func dispatchIndirect(indirectBuffer: SwiftWebGPUBuffer, indirectOffset: UInt64) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard let pipeline, let enc = mtlEncoder,
            indirectBuffer.isValid, indirectBuffer.deviceRef === device, !indirectBuffer.isDestroyed,
            indirectBuffer.usage.contains(.indirect),
            (indirectOffset % 4) == 0, indirectOffset + 12 <= indirectBuffer.size,
            let mtlBuf = indirectBuffer.mtlBuffer
        else {
            fail("GPUComputePassEncoder.dispatchIndirect: validation failed")
            return
        }
        flushImmediatesIfNeeded(device: device, pipeline: pipeline, enc: enc)
        enc.dispatchThreadgroups(
            indirectBuffer: mtlBuf,
            indirectBufferOffset: Int(indirectOffset),
            threadsPerThreadgroup: pipeline.threadsPerThreadgroup
        )
    }

    public func pushDebugGroup(_ label: String) {
        guard isValid, !ended else { return }
        debugGroupDepth += 1
        mtlEncoder?.pushDebugGroup(label)
    }

    public func popDebugGroup() {
        guard isValid, !ended, debugGroupDepth > 0 else {
            fail("GPUComputePassEncoder.popDebugGroup: unmatched pop")
            return
        }
        debugGroupDepth -= 1
        mtlEncoder?.popDebugGroup()
    }

    public func insertDebugMarker(_ label: String) {
        guard isValid, !ended else { return }
        mtlEncoder?.insertDebugSignpost(label)
    }

    public func setLabel(_ label: String) {
        mtlEncoder?.label = label
    }

    public func end() {
        guard !ended else {
            deviceRef?.generateValidationError("GPUComputePassEncoder.end: already ended")
            return
        }
        ended = true
        mtlEncoder?.endEncoding()
        mtlEncoder = nil
        if debugGroupDepth != 0 {
            fail("GPUComputePassEncoder.end: unbalanced debug groups")
        }
        parentEncoder?.unlock(error: lastError)
    }
}

// MARK: - SwiftWebGPURenderPassEncoder

public final class SwiftWebGPURenderPassEncoder {
    weak var deviceRef: SwiftWebGPUDevice?
    weak var parentEncoder: SwiftWebGPUCommandEncoder?
    private var mtlEncoder: (any MTLRenderCommandEncoder)?
    let targetWidth: UInt32
    let targetHeight: UInt32
    let colorFormats: [SwiftTextureFormat?]
    let depthStencilFormat: SwiftTextureFormat?
    let depthReadOnly: Bool
    let stencilReadOnly: Bool
    let occlusionQuerySet: SwiftWebGPUQuerySet?
    let maxDrawCount: UInt64
    private var drawCount: UInt64 = 0
    private var pipeline: SwiftWebGPURenderPipeline?
    private var indexBuffer: (buffer: SwiftWebGPUBuffer, format: SwiftIndexFormat, offset: UInt64, size: UInt64)?
    private var immediateData = [UInt8](repeating: 0, count: 64)
    private var immediateDirty: Bool = true
    private var cachedImmediateSlot: (buffer: any MTLBuffer, offset: Int, size: UInt32)?
    private var debugGroupDepth: Int = 0
    private var occlusionActive: Bool = false
    private var ended: Bool = false
    private var lastError: String?
    public private(set) var isValid: Bool

    init(
        device: SwiftWebGPUDevice?,
        parent: SwiftWebGPUCommandEncoder?,
        mtlEncoder: (any MTLRenderCommandEncoder)?,
        targetWidth: UInt32,
        targetHeight: UInt32,
        colorFormats: [SwiftTextureFormat?],
        depthStencilFormat: SwiftTextureFormat?,
        depthReadOnly: Bool,
        stencilReadOnly: Bool,
        occlusionQuerySet: SwiftWebGPUQuerySet?,
        maxDrawCount: UInt64,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.parentEncoder = parent
        self.mtlEncoder = mtlEncoder
        self.targetWidth = targetWidth
        self.targetHeight = targetHeight
        self.colorFormats = colorFormats
        self.depthStencilFormat = depthStencilFormat
        self.depthReadOnly = depthReadOnly
        self.stencilReadOnly = stencilReadOnly
        self.occlusionQuerySet = occlusionQuerySet
        self.maxDrawCount = maxDrawCount
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?, parent: SwiftWebGPUCommandEncoder?) -> SwiftWebGPURenderPassEncoder {
        SwiftWebGPURenderPassEncoder(
            device: device,
            parent: parent,
            mtlEncoder: nil,
            targetWidth: 1,
            targetHeight: 1,
            colorFormats: [],
            depthStencilFormat: nil,
            depthReadOnly: false,
            stencilReadOnly: false,
            occlusionQuerySet: nil,
            maxDrawCount: 0,
            isValid: false
        )
    }

    public func makeInvalid(_ error: String) {
        if lastError == nil { lastError = error }
        isValid = false
    }

    public func setPipeline(_ pipeline: SwiftWebGPURenderPipeline) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard pipeline.isValid, pipeline.deviceRef === device, let rps = pipeline.mtlPipelineState, let enc = mtlEncoder else {
            makeInvalid("GPURenderPassEncoder.setPipeline: invalid render pipeline")
            return
        }
        self.pipeline = pipeline
        enc.setRenderPipelineState(rps)
        if let dss = pipeline.mtlDepthStencilState {
            enc.setDepthStencilState(dss)
        }
        enc.setCullMode(pipeline.cullMode)
        enc.setFrontFacing(pipeline.frontFacingWinding)
        enc.setDepthClipMode(pipeline.depthClipMode)
        enc.setDepthBias(pipeline.depthBias, slopeScale: pipeline.depthBiasSlopeScale, clamp: pipeline.depthBiasClamp)
    }

    public func setIndexBuffer(_ buffer: SwiftWebGPUBuffer, formatRaw: UInt8, offset: UInt64, hasSize: Bool, size reqSize: UInt64) {
        guard let device = deviceRef, isValid, !ended else { return }
        let fmt = SwiftIndexFormat(rawValue: formatRaw) ?? .uint16
        let resolvedSize = hasSize ? reqSize : (offset <= buffer.size ? buffer.size - offset : 0)
        guard buffer.isValid, buffer.deviceRef === device, !buffer.isDestroyed,
            buffer.usage.contains(.index),
            offset <= buffer.size, resolvedSize <= buffer.size - offset
        else {
            makeInvalid("GPURenderPassEncoder.setIndexBuffer: validation failed")
            return
        }
        indexBuffer = (buffer, fmt, offset, resolvedSize)
    }

    public func setVertexBuffer(slot: UInt32, buffer: SwiftWebGPUBuffer?, offset: UInt64, hasSize: Bool, size reqSize: UInt64) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard slot < device.limitsValue.maxVertexBuffers else {
            makeInvalid("GPURenderPassEncoder.setVertexBuffer: slot out of range")
            return
        }
        let metalSlot = Int(device.limitsValue.maxBindGroups) + Int(slot)
        guard let buffer else {
            mtlEncoder?.setVertexBuffer(nil, offset: 0, index: metalSlot)
            return
        }
        let resolvedSize = hasSize ? reqSize : (offset <= buffer.size ? buffer.size - offset : 0)
        guard buffer.isValid, buffer.deviceRef === device, !buffer.isDestroyed,
            buffer.usage.contains(.vertex), (offset % 4) == 0,
            offset <= buffer.size, resolvedSize <= buffer.size - offset,
            let mtlBuf = buffer.mtlBuffer
        else {
            makeInvalid("GPURenderPassEncoder.setVertexBuffer: validation failed")
            return
        }
        mtlEncoder?.setVertexBuffer(mtlBuf, offset: Int(offset), index: metalSlot)
    }

    public func setBindGroup(index: UInt32, bindGroup: SwiftWebGPUBindGroup?, dynamicOffsets: [UInt32]) {
        setBindGroupNative(index: index, bindGroup: bindGroup, dynamicOffsets: dynamicOffsets)
    }

    func setBindGroupNative(index: UInt32, bindGroup: SwiftWebGPUBindGroup?, dynamicOffsets: [UInt32]) {
        _ = dynamicOffsets
        guard let device = deviceRef, isValid, !ended else { return }
        guard index < device.limitsValue.maxBindGroups else {
            makeInvalid("GPURenderPassEncoder.setBindGroup: index out of range")
            return
        }
        guard let bindGroup else { return }
        guard bindGroup.isValid, bindGroup.deviceRef === device else {
            makeInvalid("GPURenderPassEncoder.setBindGroup: invalid bind group")
            return
        }
        if let vBuf = bindGroup.vertexArgumentBuffer {
            mtlEncoder?.setVertexBuffer(vBuf, offset: 0, index: Int(index))
        }
        if let fBuf = bindGroup.fragmentArgumentBuffer {
            mtlEncoder?.setFragmentBuffer(fBuf, offset: 0, index: Int(index))
        }
        for res in bindGroup.resources {
            mtlEncoder?.useResource(res.resource, usage: res.usage, stages: res.stages)
        }
    }

    public func setImmediatesBytes(rangeOffset: UInt32, bytes: [UInt8]) {
        guard let device = deviceRef, isValid, !ended else { return }
        guard (rangeOffset % 4) == 0, (bytes.count % 4) == 0,
            UInt64(rangeOffset) + UInt64(bytes.count) <= UInt64(device.limitsValue.maxImmediateSize)
        else {
            makeInvalid("GPURenderPassEncoder.setImmediates: out of bounds")
            return
        }
        for (i, byte) in bytes.enumerated() {
            immediateData[Int(rangeOffset) + i] = byte
        }
        immediateDirty = true
    }

    public func setViewport(x: Float, y: Float, width: Float, height: Float, minDepth: Float, maxDepth: Float) {
        guard isValid, !ended else { return }
        guard x.isFinite, y.isFinite, width.isFinite, height.isFinite, minDepth.isFinite, maxDepth.isFinite,
            x >= 0, y >= 0, width >= 0, height >= 0,
            minDepth >= 0, minDepth <= 1, maxDepth >= 0, maxDepth <= 1, minDepth <= maxDepth
        else {
            makeInvalid("GPURenderPassEncoder.setViewport: invalid viewport parameters")
            return
        }
        mtlEncoder?
            .setViewport(
                MTLViewport(
                    originX: Double(x),
                    originY: Double(y),
                    width: Double(width),
                    height: Double(height),
                    znear: Double(minDepth),
                    zfar: Double(maxDepth)
                )
            )
    }

    public func setScissorRect(x: UInt32, y: UInt32, width: UInt32, height: UInt32) {
        guard isValid, !ended else { return }
        guard UInt64(x) + UInt64(width) <= UInt64(targetWidth),
            UInt64(y) + UInt64(height) <= UInt64(targetHeight)
        else {
            makeInvalid("GPURenderPassEncoder.setScissorRect: rect exceeds attachment bounds")
            return
        }
        mtlEncoder?.setScissorRect(MTLScissorRect(x: Int(x), y: Int(y), width: Int(width), height: Int(height)))
    }

    public func setBlendConstant(r: Double, g: Double, b: Double, a: Double) {
        guard isValid, !ended else { return }
        mtlEncoder?.setBlendColor(red: Float(r), green: Float(g), blue: Float(b), alpha: Float(a))
    }

    public func setStencilReference(_ reference: UInt32) {
        guard isValid, !ended else { return }
        mtlEncoder?.setStencilReferenceValue(reference)
    }

    public func beginOcclusionQuery(_ queryIndex: UInt32) {
        guard isValid, !ended, !occlusionActive, let oqs = occlusionQuerySet, queryIndex < oqs.count else {
            makeInvalid("GPURenderPassEncoder.beginOcclusionQuery: invalid state or query index")
            return
        }
        occlusionActive = true
        mtlEncoder?.setVisibilityResultMode(.boolean, offset: Int(queryIndex) * 8)
    }

    public func endOcclusionQuery() {
        guard isValid, !ended, occlusionActive else {
            makeInvalid("GPURenderPassEncoder.endOcclusionQuery: no active occlusion query")
            return
        }
        occlusionActive = false
        mtlEncoder?.setVisibilityResultMode(.disabled, offset: 0)
    }

    private func flushImmediatesIfNeeded() {
        guard let pipeline, pipeline.immediateSize > 0, let enc = mtlEncoder, let device = deviceRef else { return }
        if immediateDirty || (cachedImmediateSlot?.size ?? 0) < pipeline.immediateSize {
            guard let slot = parentEncoder?.allocateImmediateSlot(bytes: immediateData, byteCount: Int(pipeline.immediateSize)) else {
                return
            }
            cachedImmediateSlot = (slot.buffer, slot.offset, pipeline.immediateSize)
            immediateDirty = false
        }
        guard let slot = cachedImmediateSlot else { return }
        let bindingSlot = Int(device.limitsValue.maxBindGroups) + Int(device.limitsValue.maxVertexBuffers)
        enc.setVertexBuffer(slot.buffer, offset: slot.offset, index: bindingSlot)
        enc.setFragmentBuffer(slot.buffer, offset: slot.offset, index: bindingSlot)
    }

    public func draw(vertexCount: UInt32, instanceCount: UInt32, firstVertex: UInt32, firstInstance: UInt32) {
        guard isValid, !ended, let pipeline, let enc = mtlEncoder else {
            makeInvalid("GPURenderPassEncoder.draw: no pipeline set")
            return
        }
        drawCount &+= 1
        if maxDrawCount > 0 && drawCount > maxDrawCount {
            makeInvalid("GPURenderPassEncoder.draw: exceeded maxDrawCount")
            return
        }
        if vertexCount == 0 || instanceCount == 0 { return }
        flushImmediatesIfNeeded()
        enc.drawPrimitives(
            type: pipeline.primitiveType,
            vertexStart: Int(firstVertex),
            vertexCount: Int(vertexCount),
            instanceCount: Int(instanceCount),
            baseInstance: Int(firstInstance)
        )
    }

    public func drawIndexed(indexCount: UInt32, instanceCount: UInt32, firstIndex: UInt32, baseVertex: Int32, firstInstance: UInt32) {
        guard isValid, !ended, let pipeline, let enc = mtlEncoder, let ib = indexBuffer, let mtlIdxBuf = ib.buffer.mtlBuffer else {
            makeInvalid("GPURenderPassEncoder.drawIndexed: missing pipeline or index buffer")
            return
        }
        drawCount &+= 1
        if maxDrawCount > 0 && drawCount > maxDrawCount {
            makeInvalid("GPURenderPassEncoder.drawIndexed: exceeded maxDrawCount")
            return
        }
        if indexCount == 0 || instanceCount == 0 { return }
        let stride: UInt64 = ib.format == .uint16 ? 2 : 4
        let byteOffset = ib.offset + UInt64(firstIndex) * stride
        guard byteOffset + UInt64(indexCount) * stride <= ib.buffer.size else {
            makeInvalid("GPURenderPassEncoder.drawIndexed: index range out of bounds")
            return
        }
        flushImmediatesIfNeeded()
        enc.drawIndexedPrimitives(
            type: pipeline.primitiveType,
            indexCount: Int(indexCount),
            indexType: ib.format == .uint16 ? .uint16 : .uint32,
            indexBuffer: mtlIdxBuf,
            indexBufferOffset: Int(byteOffset),
            instanceCount: Int(instanceCount),
            baseVertex: Int(baseVertex),
            baseInstance: Int(firstInstance)
        )
    }

    public func drawIndirect(indirectBuffer: SwiftWebGPUBuffer, indirectOffset: UInt64) {
        guard let device = deviceRef, isValid, !ended, let pipeline, let enc = mtlEncoder,
            indirectBuffer.isValid, indirectBuffer.deviceRef === device, !indirectBuffer.isDestroyed,
            indirectBuffer.usage.contains(.indirect),
            (indirectOffset % 4) == 0, indirectOffset + 16 <= indirectBuffer.size,
            let mtlBuf = indirectBuffer.mtlBuffer
        else {
            makeInvalid("GPURenderPassEncoder.drawIndirect: validation failed")
            return
        }
        flushImmediatesIfNeeded()
        enc.drawPrimitives(type: pipeline.primitiveType, indirectBuffer: mtlBuf, indirectBufferOffset: Int(indirectOffset))
    }

    public func drawIndexedIndirect(indirectBuffer: SwiftWebGPUBuffer, indirectOffset: UInt64) {
        guard let device = deviceRef, isValid, !ended, let pipeline, let enc = mtlEncoder,
            let ib = indexBuffer, let mtlIdxBuf = ib.buffer.mtlBuffer,
            indirectBuffer.isValid, indirectBuffer.deviceRef === device, !indirectBuffer.isDestroyed,
            indirectBuffer.usage.contains(.indirect),
            (indirectOffset % 4) == 0, indirectOffset + 20 <= indirectBuffer.size,
            let mtlIndBuf = indirectBuffer.mtlBuffer
        else {
            makeInvalid("GPURenderPassEncoder.drawIndexedIndirect: validation failed")
            return
        }
        flushImmediatesIfNeeded()
        enc.drawIndexedPrimitives(
            type: pipeline.primitiveType,
            indexType: ib.format == .uint16 ? .uint16 : .uint32,
            indexBuffer: mtlIdxBuf,
            indexBufferOffset: Int(ib.offset),
            indirectBuffer: mtlIndBuf,
            indirectBufferOffset: Int(indirectOffset)
        )
    }

    public func executeBundles(_ bundles: [SwiftWebGPURenderBundle]) {
        guard let device = deviceRef, isValid, !ended else { return }
        for bundle in bundles {
            guard bundle.isValid, bundle.deviceRef === device else {
                makeInvalid("GPURenderPassEncoder.executeBundles: invalid render bundle")
                return
            }
            bundle.replay(onto: self)
        }
    }

    public func pushDebugGroup(_ label: String) {
        guard isValid, !ended else { return }
        debugGroupDepth += 1
        mtlEncoder?.pushDebugGroup(label)
    }

    public func popDebugGroup() {
        guard isValid, !ended, debugGroupDepth > 0 else {
            makeInvalid("GPURenderPassEncoder.popDebugGroup: unmatched pop")
            return
        }
        debugGroupDepth -= 1
        mtlEncoder?.popDebugGroup()
    }

    public func insertDebugMarker(_ label: String) {
        guard isValid, !ended else { return }
        mtlEncoder?.insertDebugSignpost(label)
    }

    public func setLabel(_ label: String) {
        mtlEncoder?.label = label
    }

    public func end() {
        guard !ended else {
            deviceRef?.generateValidationError("GPURenderPassEncoder.end: already ended")
            return
        }
        ended = true
        mtlEncoder?.endEncoding()
        mtlEncoder = nil
        if debugGroupDepth != 0 || occlusionActive {
            makeInvalid("GPURenderPassEncoder.end: unbalanced debug groups or active occlusion query")
        }
        parentEncoder?.unlock(error: lastError)
    }
}

// MARK: - SwiftWebGPURenderBundle & SwiftWebGPURenderBundleEncoder

private enum SwiftRenderBundleCommand {
    case setPipeline(SwiftWebGPURenderPipeline)
    case setIndexBuffer(SwiftWebGPUBuffer, UInt8, UInt64, Bool, UInt64)
    case setVertexBuffer(UInt32, SwiftWebGPUBuffer?, UInt64, Bool, UInt64)
    case setBindGroup(UInt32, SwiftWebGPUBindGroup?, [UInt32])
    case setImmediates(UInt32, [UInt8])
    case draw(UInt32, UInt32, UInt32, UInt32)
    case drawIndexed(UInt32, UInt32, UInt32, Int32, UInt32)
    case drawIndirect(SwiftWebGPUBuffer, UInt64)
    case drawIndexedIndirect(SwiftWebGPUBuffer, UInt64)
    case pushDebugGroup(String)
    case popDebugGroup
    case insertDebugMarker(String)
}

public final class SwiftWebGPURenderBundle {
    weak var deviceRef: SwiftWebGPUDevice?
    private let commands: [SwiftRenderBundleCommand]
    let colorFormats: [SwiftTextureFormat?]
    let depthStencilFormat: SwiftTextureFormat?
    let sampleCount: UInt32
    let depthReadOnly: Bool
    let stencilReadOnly: Bool
    public let isValid: Bool
    private var labelStorage: String = ""

    fileprivate init(
        device: SwiftWebGPUDevice?,
        commands: [SwiftRenderBundleCommand],
        colorFormats: [SwiftTextureFormat?],
        depthStencilFormat: SwiftTextureFormat?,
        sampleCount: UInt32,
        depthReadOnly: Bool,
        stencilReadOnly: Bool,
        label: String,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.commands = commands
        self.colorFormats = colorFormats
        self.depthStencilFormat = depthStencilFormat
        self.sampleCount = sampleCount
        self.depthReadOnly = depthReadOnly
        self.stencilReadOnly = stencilReadOnly
        self.labelStorage = label
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?) -> SwiftWebGPURenderBundle {
        SwiftWebGPURenderBundle(
            device: device,
            commands: [],
            colorFormats: [],
            depthStencilFormat: nil,
            sampleCount: 1,
            depthReadOnly: false,
            stencilReadOnly: false,
            label: "",
            isValid: false
        )
    }

    func replay(onto encoder: SwiftWebGPURenderPassEncoder) {
        for cmd in commands {
            switch cmd {
            case .setPipeline(let p): encoder.setPipeline(p)
            case .setIndexBuffer(let b, let f, let o, let hs, let s):
                encoder.setIndexBuffer(b, formatRaw: f, offset: o, hasSize: hs, size: s)
            case .setVertexBuffer(let slot, let b, let o, let hs, let s):
                encoder.setVertexBuffer(slot: slot, buffer: b, offset: o, hasSize: hs, size: s)
            case .setBindGroup(let idx, let bg, let offs): encoder.setBindGroupNative(index: idx, bindGroup: bg, dynamicOffsets: offs)
            case .setImmediates(let off, let bytes): encoder.setImmediatesBytes(rangeOffset: off, bytes: bytes)
            case .draw(let vc, let ic, let fv, let fi): encoder.draw(vertexCount: vc, instanceCount: ic, firstVertex: fv, firstInstance: fi)
            case .drawIndexed(let ic, let inst, let fi, let bv, let finst):
                encoder.drawIndexed(indexCount: ic, instanceCount: inst, firstIndex: fi, baseVertex: bv, firstInstance: finst)
            case .drawIndirect(let b, let o): encoder.drawIndirect(indirectBuffer: b, indirectOffset: o)
            case .drawIndexedIndirect(let b, let o): encoder.drawIndexedIndirect(indirectBuffer: b, indirectOffset: o)
            case .pushDebugGroup(let l): encoder.pushDebugGroup(l)
            case .popDebugGroup: encoder.popDebugGroup()
            case .insertDebugMarker(let l): encoder.insertDebugMarker(l)
            }
        }
    }

    public func setLabel(_ label: String) {
        labelStorage = label
    }
}

public final class SwiftWebGPURenderBundleEncoder {
    weak var deviceRef: SwiftWebGPUDevice?
    private let colorFormats: [SwiftTextureFormat?]
    private let depthStencilFormat: SwiftTextureFormat?
    private let sampleCount: UInt32
    private let depthReadOnly: Bool
    private let stencilReadOnly: Bool
    private var commands: [SwiftRenderBundleCommand] = []
    private var finished: Bool = false
    private var lastError: String?
    private var labelStorage: String = ""
    public private(set) var isValid: Bool

    init(
        device: SwiftWebGPUDevice?,
        colorFormats: [SwiftTextureFormat?],
        depthStencilFormat: SwiftTextureFormat?,
        sampleCount: UInt32,
        depthReadOnly: Bool,
        stencilReadOnly: Bool,
        label: String,
        error: String?,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.colorFormats = colorFormats
        self.depthStencilFormat = depthStencilFormat
        self.sampleCount = sampleCount
        self.depthReadOnly = depthReadOnly
        self.stencilReadOnly = stencilReadOnly
        self.labelStorage = label
        self.lastError = error
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?, error: String) -> SwiftWebGPURenderBundleEncoder {
        SwiftWebGPURenderBundleEncoder(
            device: device,
            colorFormats: [],
            depthStencilFormat: nil,
            sampleCount: 1,
            depthReadOnly: false,
            stencilReadOnly: false,
            label: "",
            error: error,
            isValid: false
        )
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        colorFormats: [SwiftTextureFormat?],
        depthStencilFormat: SwiftTextureFormat?,
        sampleCount: UInt32,
        depthReadOnly: Bool,
        stencilReadOnly: Bool
    ) -> SwiftWebGPURenderBundleEncoder {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device, error: "Device is lost")
        }
        return SwiftWebGPURenderBundleEncoder(
            device: device,
            colorFormats: colorFormats,
            depthStencilFormat: depthStencilFormat,
            sampleCount: max(sampleCount, 1),
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly,
            label: label,
            error: nil,
            isValid: true
        )
    }

    public func makeInvalid(_ error: String) {
        if lastError == nil { lastError = error }
        isValid = false
    }

    public func setLabel(_ label: String) { labelStorage = label }
    public func setPipeline(_ pipeline: SwiftWebGPURenderPipeline) { if isValid && !finished { commands.append(.setPipeline(pipeline)) } }
    public func setIndexBuffer(_ buffer: SwiftWebGPUBuffer, formatRaw: UInt8, offset: UInt64, hasSize: Bool, size: UInt64) {
        if isValid && !finished { commands.append(.setIndexBuffer(buffer, formatRaw, offset, hasSize, size)) }
    }
    public func setVertexBuffer(slot: UInt32, buffer: SwiftWebGPUBuffer?, offset: UInt64, hasSize: Bool, size: UInt64) {
        if isValid && !finished { commands.append(.setVertexBuffer(slot, buffer, offset, hasSize, size)) }
    }
    public func setBindGroup(index: UInt32, bindGroup: SwiftWebGPUBindGroup?, dynamicOffsets: [UInt32]) {
        if isValid && !finished {
            commands.append(.setBindGroup(index, bindGroup, dynamicOffsets))
        }
    }
    public func setImmediates(rangeOffset: UInt32, bytes: [UInt8]) {
        if isValid && !finished {
            commands.append(.setImmediates(rangeOffset, bytes))
        }
    }
    public func draw(vertexCount: UInt32, instanceCount: UInt32, firstVertex: UInt32, firstInstance: UInt32) {
        if isValid && !finished { commands.append(.draw(vertexCount, instanceCount, firstVertex, firstInstance)) }
    }
    public func drawIndexed(indexCount: UInt32, instanceCount: UInt32, firstIndex: UInt32, baseVertex: Int32, firstInstance: UInt32) {
        if isValid && !finished { commands.append(.drawIndexed(indexCount, instanceCount, firstIndex, baseVertex, firstInstance)) }
    }
    public func drawIndirect(indirectBuffer: SwiftWebGPUBuffer, indirectOffset: UInt64) {
        if isValid && !finished { commands.append(.drawIndirect(indirectBuffer, indirectOffset)) }
    }
    public func drawIndexedIndirect(indirectBuffer: SwiftWebGPUBuffer, indirectOffset: UInt64) {
        if isValid && !finished { commands.append(.drawIndexedIndirect(indirectBuffer, indirectOffset)) }
    }
    public func pushDebugGroup(_ label: String) { if isValid && !finished { commands.append(.pushDebugGroup(label)) } }
    public func popDebugGroup() { if isValid && !finished { commands.append(.popDebugGroup) } }
    public func insertDebugMarker(_ label: String) { if isValid && !finished { commands.append(.insertDebugMarker(label)) } }

    public func finish(label: String) -> SwiftWebGPURenderBundle {
        finished = true
        guard isValid else {
            deviceRef?.generateValidationError(lastError ?? "GPURenderBundleEncoder.finish: invalid encoder")
            return SwiftWebGPURenderBundle.createInvalid(device: deviceRef)
        }
        return SwiftWebGPURenderBundle(
            device: deviceRef,
            commands: commands,
            colorFormats: colorFormats,
            depthStencilFormat: depthStencilFormat,
            sampleCount: sampleCount,
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly,
            label: label,
            isValid: true
        )
    }
}

// MARK: - SwiftWebGPUPresentationContext

public final class SwiftWebGPUPresentationContext {
    weak var instanceRef: SwiftWebGPUInstance?
    private weak var configuredDevice: SwiftWebGPUDevice?
    private var layer: CAMetalLayer?
    private var currentDrawable: (any CAMetalDrawable)?
    private var ioSurfaces: [IOSurfaceRef] = []
    private var renderBufferTextures: [SwiftWebGPUTexture] = []
    private var configuredFormat: SwiftTextureFormat = .bgra8unorm
    private var configuredUsage: SwiftTextureUsage = .renderAttachment
    private var configuredWidth: UInt32 = 0
    private var configuredHeight: UInt32 = 0
    private var labelStorage: String = ""
    public let isValid: Bool = true

    init(instance: SwiftWebGPUInstance) {
        self.instanceRef = instance
    }

    init(instance: SwiftWebGPUInstance, layer: CAMetalLayer?) {
        self.instanceRef = instance
        self.layer = layer
    }

    public func beginUpdatingIOSurfaces(capacity: Int) {
        ioSurfaces.removeAll(keepingCapacity: true)
        ioSurfaces.reserveCapacity(capacity)
    }

    public func appendIOSurface(_ surface: IOSurfaceRef) {
        ioSurfaces.append(surface)
    }

    public func finishUpdatingIOSurfaces() {
        rebuildIOSurfaceTextures()
    }

    public func waitForSubmittedWork(_ done: @escaping @Sendable () -> Void) {
        if let device = configuredDevice {
            device.defaultQueue.onSubmittedWorkDone { _ in done() }
        } else {
            done()
        }
    }

    public func replaceIOSurface(at idx: UInt32, surface: IOSurfaceRef) {
        guard Int(idx) < ioSurfaces.count else { return }
        ioSurfaces[Int(idx)] = surface
        rebuildIOSurfaceTexture(at: Int(idx))
    }

    private func rebuildIOSurfaceTextures() {
        renderBufferTextures.removeAll()
        for i in 0..<ioSurfaces.count {
            rebuildIOSurfaceTexture(at: i)
        }
    }

    private func rebuildIOSurfaceTexture(at idx: Int) {
        guard let device = configuredDevice, idx < ioSurfaces.count else { return }
        let surface = ioSurfaces[idx]
        let w = max(IOSurfaceGetWidth(surface), 1)
        let h = max(IOSurfaceGetHeight(surface), 1)
        let desc = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: SwiftWebGPUMetal.pixelFormat(configuredFormat),
            width: w,
            height: h,
            mipmapped: false
        )
        desc.usage = SwiftWebGPUMetal.textureUsage(configuredUsage, isDepthOrStencil: false)
        let mtlTex = device.mtlDevice.makeTexture(descriptor: desc, iosurface: surface, plane: 0)
        let tex = SwiftWebGPUTexture(
            device: device,
            mtlTexture: mtlTex,
            format: configuredFormat,
            dimension: .d2,
            usage: configuredUsage,
            width: UInt32(w),
            height: UInt32(h),
            depthOrArrayLayers: 1,
            mipLevelCount: 1,
            sampleCount: 1,
            viewFormats: [],
            isValid: mtlTex != nil
        )
        if idx < renderBufferTextures.count {
            renderBufferTextures[idx] = tex
        } else {
            renderBufferTextures.append(tex)
        }
    }

    public func configure(
        device: SwiftWebGPUDevice,
        formatRaw: UInt8,
        usageRaw: UInt8,
        width: UInt32,
        height: UInt32,
        reportValidationErrors: Bool
    ) {
        let fmt = SwiftTextureFormat(rawValue: formatRaw) ?? .bgra8unorm
        let usage = SwiftTextureUsage(rawValue: usageRaw)
        switch fmt {
        case .bgra8unorm, .bgra8unormSRGB, .rgba16float, .rgb10a2unorm:
            break
        default:
            if reportValidationErrors {
                device.generateValidationError("GPUPresentationContext.configure: unsupported presentation format")
            }
            return
        }
        configuredDevice = device
        configuredFormat = fmt
        configuredUsage = usage
        configuredWidth = width
        configuredHeight = height
        if let layer {
            layer.device = device.mtlDevice
            layer.pixelFormat = SwiftWebGPUMetal.pixelFormat(fmt)
            layer.framebufferOnly = (usage == .renderAttachment)
            if width > 0 && height > 0 {
                layer.drawableSize = CGSize(width: CGFloat(width), height: CGFloat(height))
            }
        }
        rebuildIOSurfaceTextures()
    }

    public func unconfigure() {
        configuredDevice = nil
        currentDrawable = nil
        renderBufferTextures.removeAll()
    }

    public func getCurrentTexture(frameIndex: UInt32) -> SwiftWebGPUTexture? {
        guard let device = configuredDevice else { return nil }
        if let layer {
            guard let drawable = layer.nextDrawable() else { return nil }
            currentDrawable = drawable
            let mtlTex = drawable.texture
            return SwiftWebGPUTexture(
                device: device,
                mtlTexture: mtlTex,
                format: configuredFormat,
                dimension: .d2,
                usage: configuredUsage,
                width: UInt32(mtlTex.width),
                height: UInt32(mtlTex.height),
                depthOrArrayLayers: 1,
                mipLevelCount: 1,
                sampleCount: 1,
                viewFormats: [],
                isValid: true
            )
        }
        let idx = Int(frameIndex)
        guard idx < renderBufferTextures.count else { return nil }
        return renderBufferTextures[idx]
    }

    public func present(frameIndex: UInt32) {
        _ = frameIndex
        if let drawable = currentDrawable, let cb = configuredDevice?.defaultQueue.makeCommandBuffer() {
            currentDrawable = nil
            cb.present(drawable)
            configuredDevice?.defaultQueue.commitMTLCommandBuffer(cb)
        }
    }

    public func renderBufferWasReplaced(frameIndex: UInt32) {
        rebuildIOSurfaceTexture(at: Int(frameIndex))
    }

    public func lastFrameGPUCostSeconds() -> Double { 0 }
    public func lastFramePresentStallSeconds() -> Double { 0 }

    public func copyRenderBuffer(bufferIndex: UInt32, destination: IOSurfaceRef) -> Bool {
        guard let device = configuredDevice, Int(bufferIndex) < renderBufferTextures.count,
            let srcTex = renderBufferTextures[Int(bufferIndex)].mtlTexture
        else {
            return false
        }
        let dstDesc = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: srcTex.pixelFormat,
            width: max(IOSurfaceGetWidth(destination), 1),
            height: max(IOSurfaceGetHeight(destination), 1),
            mipmapped: false
        )
        dstDesc.usage = [.shaderWrite, .renderTarget]
        guard let dstTex = device.mtlDevice.makeTexture(descriptor: dstDesc, iosurface: destination, plane: 0),
            let cb = device.defaultQueue.makeCommandBuffer(),
            let blit = cb.makeBlitCommandEncoder()
        else {
            return false
        }
        let w = min(srcTex.width, dstTex.width)
        let h = min(srcTex.height, dstTex.height)
        blit.copy(
            from: srcTex,
            sourceSlice: 0,
            sourceLevel: 0,
            sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
            sourceSize: MTLSize(width: w, height: h, depth: 1),
            to: dstTex,
            destinationSlice: 0,
            destinationLevel: 0,
            destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0)
        )
        blit.endEncoding()
        device.defaultQueue.commitMTLCommandBuffer(cb)
        return true
    }

    public func setLabel(_ label: String) {
        labelStorage = label
    }
}

// MARK: - XR Support

public final class SwiftWebGPUXRView {
    public let isValid: Bool = true
    private var labelStorage: String = ""
    public func setLabel(_ label: String) { labelStorage = label }
}

public final class SwiftWebGPUXRSubImage {
    private let colorTex: SwiftWebGPUTexture?
    private let depthTex: SwiftWebGPUTexture?
    public let isValid: Bool
    private var labelStorage: String = ""

    init(colorTexture: SwiftWebGPUTexture?, depthTexture: SwiftWebGPUTexture?, isValid: Bool) {
        self.colorTex = colorTexture
        self.depthTex = depthTexture
        self.isValid = isValid
    }

    public func colorTexture() -> SwiftWebGPUTexture? { colorTex }
    public func depthStencilTexture() -> SwiftWebGPUTexture? { depthTex }
    public func setLabel(_ label: String) { labelStorage = label }
}

public final class SwiftWebGPUXRProjectionLayer {
    weak var deviceRef: SwiftWebGPUDevice?
    let colorFormat: SwiftTextureFormat
    let depthStencilFormat: SwiftTextureFormat?
    let usage: SwiftTextureUsage
    private var currentColor: SwiftWebGPUTexture?
    private var currentDepth: SwiftWebGPUTexture?
    public private(set) var isValid: Bool = true
    private var labelStorage: String = ""

    init(device: SwiftWebGPUDevice, colorFormat: SwiftTextureFormat, depthStencilFormat: SwiftTextureFormat?, usage: SwiftTextureUsage) {
        self.deviceRef = device
        self.colorFormat = colorFormat
        self.depthStencilFormat = depthStencilFormat
        self.usage = usage
    }

    public func startFrame(colorSurface: IOSurfaceRef?, depthSurface: IOSurfaceRef?) {
        guard let device = deviceRef else { return }
        if let colorSurface {
            let w = max(IOSurfaceGetWidth(colorSurface), 1)
            let h = max(IOSurfaceGetHeight(colorSurface), 1)
            let desc = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: SwiftWebGPUMetal.pixelFormat(colorFormat),
                width: w,
                height: h,
                mipmapped: false
            )
            desc.usage = SwiftWebGPUMetal.textureUsage(usage, isDepthOrStencil: false)
            let mtlTex = device.mtlDevice.makeTexture(descriptor: desc, iosurface: colorSurface, plane: 0)
            currentColor = SwiftWebGPUTexture(
                device: device,
                mtlTexture: mtlTex,
                format: colorFormat,
                dimension: .d2,
                usage: usage,
                width: UInt32(w),
                height: UInt32(h),
                depthOrArrayLayers: 1,
                mipLevelCount: 1,
                sampleCount: 1,
                viewFormats: [],
                isValid: mtlTex != nil
            )
        }
        if let depthSurface, let dsFmt = depthStencilFormat {
            let w = max(IOSurfaceGetWidth(depthSurface), 1)
            let h = max(IOSurfaceGetHeight(depthSurface), 1)
            let desc = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: SwiftWebGPUMetal.pixelFormat(dsFmt),
                width: w,
                height: h,
                mipmapped: false
            )
            desc.usage = SwiftWebGPUMetal.textureUsage(usage, isDepthOrStencil: true)
            let mtlTex = device.mtlDevice.makeTexture(descriptor: desc, iosurface: depthSurface, plane: 0)
            currentDepth = SwiftWebGPUTexture(
                device: device,
                mtlTexture: mtlTex,
                format: dsFmt,
                dimension: .d2,
                usage: usage,
                width: UInt32(w),
                height: UInt32(h),
                depthOrArrayLayers: 1,
                mipLevelCount: 1,
                sampleCount: 1,
                viewFormats: [],
                isValid: mtlTex != nil
            )
        }
    }

    public func makeSubImage() -> SwiftWebGPUXRSubImage {
        SwiftWebGPUXRSubImage(colorTexture: currentColor, depthTexture: currentDepth, isValid: isValid && currentColor != nil)
    }

    public func endFrame() {
        currentColor = nil
        currentDepth = nil
    }

    public func destroy() {
        isValid = false
        currentColor = nil
        currentDepth = nil
    }

    public func setLabel(_ label: String) { labelStorage = label }
}

public final class SwiftWebGPUXRBinding {
    weak var deviceRef: SwiftWebGPUDevice?
    public let isValid: Bool = true
    private var labelStorage: String = ""

    init(device: SwiftWebGPUDevice) {
        self.deviceRef = device
    }

    public func createProjectionLayer(
        colorFormatRaw: UInt8,
        hasDepthStencilFormat: Bool,
        depthStencilFormatRaw: UInt8,
        usageRaw: UInt8
    ) -> SwiftWebGPUXRProjectionLayer? {
        guard let device = deviceRef else { return nil }
        return SwiftWebGPUXRProjectionLayer(
            device: device,
            colorFormat: SwiftTextureFormat(rawValue: colorFormatRaw) ?? .bgra8unorm,
            depthStencilFormat: hasDepthStencilFormat ? SwiftTextureFormat(rawValue: depthStencilFormatRaw) : nil,
            usage: SwiftTextureUsage(rawValue: usageRaw)
        )
    }

    public func getViewSubImage(_ layer: SwiftWebGPUXRProjectionLayer) -> SwiftWebGPUXRSubImage {
        layer.makeSubImage()
    }

    public func setLabel(_ label: String) { labelStorage = label }
}
