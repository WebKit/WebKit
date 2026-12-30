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
import Metal
import WebGPU_Internal.Adapter
import WebGPU_Internal.BindGroup
import WebGPU_Internal.BindGroupLayout
import WebGPU_Internal.Buffer
import WebGPU_Internal.CommandEncoder
import WebGPU_Internal.ComputePipeline
import WebGPU_Internal.CxxBridging
import WebGPU_Internal.ExternalTexture
import WebGPU_Internal.PipelineLayout
import WebGPU_Internal.PresentationContext
import WebGPU_Internal.QuerySet
import WebGPU_Internal.RenderBundle
import WebGPU_Internal.RenderBundleEncoder
import WebGPU_Internal.RenderPipeline
import WebGPU_Internal.Sampler
import WebGPU_Internal.ShaderModule
import WebGPU_Internal.TextureOrTextureView
import WebGPU_Internal.XRBinding
import WebGPU_Internal.XRProjectionLayer
import WebGPU_Internal.XRSubImage
import WebGPU_Internal.XRView
import WebGPU_Private.WebGPU
import wtf

typealias String = Swift.String

@_expose(Cxx)
func commandEncoderClearBuffer(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    buffer: WebGPU.Metal.Buffer,
    offset: UInt64,
    size: inout UInt64
) {
    commandEncoder.clearBuffer(buffer: buffer, offset: offset, size: &size)
}

@_expose(Cxx)
func commandEncoderResolveQuerySet(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    querySet: WebGPU.Metal.QuerySet,
    firstQuery: UInt32,
    queryCount: UInt32,
    destination: WebGPU.Metal.Buffer,
    destinationOffset: UInt64
) -> Bool {
    commandEncoder.resolveQuerySet(
        querySet,
        firstQuery: firstQuery,
        queryCount: queryCount,
        destination: destination,
        destinationOffset: destinationOffset
    )
}

@_expose(Cxx)
func commandEncoderCopyBufferToTexture(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    source: WebGPU.TexelCopyBufferInfo,
    destination: WebGPU.TexelCopyTextureInfo,
    copySize: WebGPU.Extent3D
) {
    commandEncoder.copyBufferToTexture(source: source, destination: destination, copySize: copySize)
}

@_expose(Cxx)
func commandEncoderCopyTextureToBuffer(
    commandEncoder: WebGPU.Metal.CommandEncoder,
    source: WebGPU.TexelCopyTextureInfo,
    destination: WebGPU.TexelCopyBufferInfo,
    copySize: WebGPU.Extent3D
) {
    commandEncoder.copyTextureToBuffer(source: source, destination: destination, copySize: copySize)
}

@_expose(Cxx)
func commandEncoderCopyTextureToTexture(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    source: WebGPU.TexelCopyTextureInfo,
    destination: WebGPU.TexelCopyTextureInfo,
    copySize: WebGPU.Extent3D
) {
    commandEncoder.copyTextureToTexture(source: source, destination: destination, copySize: copySize)
}

@_expose(Cxx)
func commandEncoderCopyBufferToBuffer(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    source: WebGPU.Metal.Buffer,
    sourceOffset: UInt64,
    destination: WebGPU.Metal.Buffer,
    destinationOffset: UInt64,
    size: UInt64
) {
    commandEncoder.copyBufferToBuffer(
        source: source,
        sourceOffset: sourceOffset,
        destination: destination,
        destinationOffset: destinationOffset,
        size: size
    )
}

@_expose(Cxx)
func commandEncoderBeginRenderPass(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    descriptor: borrowing WebGPU.RenderPassDescriptor,
) -> CxxBridging.RefRenderPassEncoder {
    commandEncoder.beginRenderPass(descriptor: descriptor)
}

@_expose(Cxx)
func commandEncoderBeginComputePass(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    descriptor: WebGPU.ComputePassDescriptor,
) -> CxxBridging.RefComputePassEncoder {
    commandEncoder.beginComputePass(descriptor: descriptor)
}

@_expose(Cxx)
func commandEncoderRunClearEncoder(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    attachmentsToClear: NSMutableDictionary,
    depthStencilAttachmentToClear: inout (any MTLTexture)?,
    depthAttachmentToClear: Bool,
    stencilAttachmentToClear: Bool,
    depthClearValue: Double,
    stencilClearValue: UInt32,
    existingEncoder: (any MTLRenderCommandEncoder)?
) {
    guard let dInput = attachmentsToClear as? [NSNumber: TextureAndClearColor] else {
        preconditionFailure("Dictionary not convertible")
    }

    return commandEncoder.runClearEncoder(
        attachmentsToClear: dInput,
        depthStencilAttachmentToClear: &depthStencilAttachmentToClear,
        depthAttachmentToClear: depthAttachmentToClear,
        stencilAttachmentToClear: stencilAttachmentToClear,
        depthClearValue: depthClearValue,
        stencilClearValue: stencilClearValue,
        existingEncoder: existingEncoder
    )
}

@_expose(Cxx)
func commandEncoderClearTextureIfNeeded(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    destination: WebGPU.TexelCopyTextureInfo,
    slice: UInt
) {
    commandEncoder.clearTextureIfNeeded(destination: destination, slice: slice)
}

@_expose(Cxx)
func commandEncoderFinish(
    _ commandEncoder: WebGPU.Metal.CommandEncoder,
    descriptor: WebGPU.CommandBufferDescriptor
) -> CxxBridging.RefCommandBuffer {
    commandEncoder.finish(descriptor: descriptor)
}

extension WebGPU.Metal.CommandEncoder {
    private func validateFinishError() -> String? {
        if !isValid() {
            return "GPUCommandEncoder.finish: encoder is not valid"
        }

        if getEncoderState() != WebGPU.Metal.CommandsMixin.EncoderState.Open {
            return "GPUCommandEncoder.finish: encoder state is '\(encoderStateName() ?? "")', expected 'Open'"
        }

        if m_debugGroupStackSize != 0 {
            return "GPUCommandEncoder.finish: encoder stack size '\(m_debugGroupStackSize)'"
        }

        // FIXME: "Every usage scope contained in this must satisfy the usage scope validation."

        return nil
    }

    func finish(descriptor: WebGPU.CommandBufferDescriptor) -> CxxBridging.RefCommandBuffer {
        if !isValid() || (m_existingCommandEncoder != nil && m_existingCommandEncoder !== m_blitCommandEncoder) {
            setEncoderState(WebGPU.Metal.CommandsMixin.EncoderState.Ended)
            discardCommandBuffer()
            m_device.ptr()
                .generateAValidationError(m_lastErrorString != nil ? m_lastErrorString! as String : String("Invalid CommandEncoder"))
            return WebGPU.Metal.CommandBuffer.createInvalid(m_device.ptr())
        }

        // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-finish
        let validationFailedError = validateFinishError()

        _ = getEncoderState()

        setEncoderState(WebGPU.Metal.CommandsMixin.EncoderState.Ended)
        if validationFailedError != nil {
            discardCommandBuffer()
            m_device.ptr()
                .generateAValidationError(m_lastErrorString != nil ? m_lastErrorString! as String : validationFailedError)
            return WebGPU.Metal.CommandBuffer.createInvalid(m_device.ptr())
        }

        finalizeBlitCommandEncoder()

        let commandBuffer = m_commandBuffer
        m_commandBuffer = nil
        m_existingCommandEncoder = nil

        commandBuffer?.label = CxxBridging.convertStringImplToNSString(descriptor.label.get())

        #if arch(x86_64) && (WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST)
        if (m_managedBuffers?.count ?? 0) != 0 || (m_managedTextures?.count ?? 0) != 0 {
            let blitCommandEncoder = commandBuffer?.makeBlitCommandEncoder()

            // swift-format-ignore: AlwaysUseLowerCamelCase
            if let m_managedBuffers {
                for buffer in m_managedBuffers {
                    // FIXME: `NSSet` should not be used, and then this cast will not be needed.
                    // This is safe because `m_managedBuffers` is a `NSMutableSet<id<MTLBuffer>>`.
                    // swift-format-ignore: NeverForceUnwrap
                    blitCommandEncoder?.synchronize(resource: buffer as! any MTLBuffer)
                }
            }

            // swift-format-ignore: AlwaysUseLowerCamelCase
            if let m_managedTextures {
                for texture in m_managedTextures {
                    // FIXME: `NSSet` should not be used, and then this cast will not be needed.
                    // This is safe because `m_managedTextures` is a `NSMutableSet<id<MTLTexture>>`.
                    // swift-format-ignore: NeverForceUnwrap
                    blitCommandEncoder?.synchronize(resource: texture as! any MTLTexture)
                }
            }

            blitCommandEncoder?.endEncoding()
        }
        #endif // arch(x86_64) && (WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST)

        let result = createCommandBuffer(commandBuffer, m_device.ptr(), m_sharedEvent, m_sharedEventSignalValue)
        m_sharedEvent = nil
        m_cachedCommandBuffer = CxxBridging.commandBufferThreadSafeWeakPtr(result.ptr())
        result.ptr().setBufferMapCount(m_bufferMapCount)
        if m_makeSubmitInvalid {
            result.ptr().makeInvalid(m_lastErrorString as? String ?? "Invalid CommandEncoder")
        }

        return result
    }

    fileprivate func clearTextureIfNeeded(destination: WebGPU.TexelCopyTextureInfo, slice: UInt) {
        WebGPU.Metal.CommandEncoder.clearTextureIfNeeded(destination, slice, m_device.ptr(), m_blitCommandEncoder, self)
    }

    private func clearTextureIfNeeded(
        destination: WebGPU.TexelCopyTextureInfo,
        slice: UInt,
        device: WebGPU.Metal.Device,
        blitCommandEncoder: (any MTLBlitCommandEncoder)?
    ) {
        let texture = WebGPU.Metal.metal(destination.texture)
        let mipLevel = UInt(destination.mipLevel)
        clearTextureIfNeeded(texture, mipLevel, slice, device, blitCommandEncoder)
    }

    private func clearTextureIfNeeded(
        _ texture: WebGPU.Metal.Texture,
        _ mipLevel: UInt,
        _ slice: UInt,
        _ device: WebGPU.Metal.Device,
        _ blitCommandEncoder: (any MTLBlitCommandEncoder)?
    ) {
        if blitCommandEncoder == nil || texture.previouslyCleared(UInt32(mipLevel), UInt32(slice)) {
            return
        }

        // A transient texture is memoryless, so it cannot be the destination of a blit. Its contents
        // never exist outside of the render pass which produces them, and every render pass using it
        // has to clear it, so there is nothing to lazily initialize here.
        if texture.usage().contains(WebGPU.TextureUsage.Transient) {
            return
        }

        let logicalExtent = texture.logicalMiplevelSpecificTextureExtent(UInt32(mipLevel))
        if logicalExtent.width == 0 {
            return
        }
        if texture.dimension() != WebGPU.TextureDimension._1d && logicalExtent.height == 0 {
            return
        }
        if texture.dimension() == WebGPU.TextureDimension._3d && logicalExtent.depthOrArrayLayers == 0 {
            return
        }

        guard let mtlTexture = texture.texture() else {
            return
        }

        var textureFormat = texture.format()
        if mtlTexture.pixelFormat == .depth32Float_stencil8 || mtlTexture.pixelFormat == .x32_stencil8 {
            textureFormat = WebGPU.TextureFormat.Depth32float
        }

        let physicalExtent = WebGPU.Metal.Texture.physicalTextureExtent(texture.dimension(), textureFormat, logicalExtent)
        var sourceBytesPerRow = WebGPU.Metal.Texture.bytesPerRow(textureFormat, physicalExtent.width, texture.sampleCount())
        let depth = UInt(texture.dimension() == WebGPU.TextureDimension._3d ? physicalExtent.depthOrArrayLayers : 1)
        var didOverflow = false
        var checkedBytesPerImage = sourceBytesPerRow
        (checkedBytesPerImage, didOverflow) = sourceBytesPerRow.multipliedReportingOverflow(by: UInt(physicalExtent.height))
        if didOverflow {
            return
        }
        let bytesPerImage = checkedBytesPerImage
        var bufferLength = bytesPerImage
        (bufferLength, didOverflow) = bufferLength.multipliedReportingOverflow(by: depth)
        if didOverflow {
            return
        }
        if bufferLength == 0 {
            return
        }

        guard let temporaryBuffer = device.zeroBuffer(bufferLength) else {
            return
        }

        var sourceSize: MTLSize
        var sourceBytesPerImage: UInt = 0
        var mutableSlice = slice
        switch texture.dimension() {
        case WebGPU.TextureDimension._1d:
            sourceSize = MTLSize(width: Int(logicalExtent.width), height: 1, depth: 1)
        case WebGPU.TextureDimension._2d:
            sourceSize = MTLSize(width: Int(logicalExtent.width), height: Int(logicalExtent.height), depth: 1)
        case WebGPU.TextureDimension._3d:
            sourceSize = MTLSize(
                width: Int(logicalExtent.width),
                height: Int(logicalExtent.height),
                depth: Int(logicalExtent.depthOrArrayLayers)
            )
            sourceBytesPerImage = bytesPerImage
            mutableSlice = 0
        default:
            fatalError()
        }

        var options: MTLBlitOption = []
        if mtlTexture.pixelFormat == .depth32Float_stencil8 {
            options = .depthFromDepthStencil
        }

        if mutableSlice >= mtlTexture.arrayLength {
            return
        }

        texture.setProvisionallyCleared(UInt32(mipLevel), UInt32(mutableSlice), self)
        blitCommandEncoder?
            .copy(
                from: temporaryBuffer,
                sourceOffset: 0,
                sourceBytesPerRow: Int(sourceBytesPerRow),
                sourceBytesPerImage: Int(sourceBytesPerImage),
                sourceSize: sourceSize,
                to: mtlTexture,
                destinationSlice: Int(mutableSlice),
                destinationLevel: Int(mipLevel),
                destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0),
                options: options,
            )

        if !options.isEmpty {
            // FIXME:  maybe it needs to be another value that is not sizeof.
            sourceBytesPerRow /= UInt(MemoryLayout<Float>.stride)
            sourceBytesPerImage /= UInt(MemoryLayout<Float>.stride)

            blitCommandEncoder?
                .copy(
                    from: temporaryBuffer,
                    sourceOffset: 0,
                    sourceBytesPerRow: Int(sourceBytesPerRow),
                    sourceBytesPerImage: Int(sourceBytesPerImage),
                    sourceSize: sourceSize,
                    to: mtlTexture,
                    destinationSlice: Int(mutableSlice),
                    destinationLevel: Int(mipLevel),
                    destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0),
                    options: .stencilFromDepthStencil
                )
        }
    }

    func runClearEncoder(
        attachmentsToClear: [NSNumber: TextureAndClearColor],
        depthStencilAttachmentToClear: inout (any MTLTexture)?,
        depthAttachmentToClear: Bool,
        stencilAttachmentToClear: Bool,
        depthClearValue: Double,
        stencilClearValue: UInt32,
        existingEncoder: (any MTLRenderCommandEncoder)?
    ) {
        func createSimplePso(
            attachmentsToClear: [NSNumber: TextureAndClearColor],
            depthStencilAttachmentToClear: (any MTLTexture)?,
            depthAttachmentToClear: Bool,
            stencilAttachmentToClear: Bool,
            device: WebGPU.Metal.Device
        ) -> ((any MTLRenderPipelineState)?, (any MTLDepthStencilState)?) {
            var sampleCount: UInt = 0
            var c0: MTLPixelFormat = .invalid
            var c1: MTLPixelFormat = .invalid
            var c2: MTLPixelFormat = .invalid
            var c3: MTLPixelFormat = .invalid
            var c4: MTLPixelFormat = .invalid
            var c5: MTLPixelFormat = .invalid
            var c6: MTLPixelFormat = .invalid
            var c7: MTLPixelFormat = .invalid

            for (key, textureAndClearColor) in attachmentsToClear {
                let t = textureAndClearColor.texture
                sampleCount = UInt(t.sampleCount)
                switch key.intValue {
                case 0: c0 = t.pixelFormat
                case 1: c1 = t.pixelFormat
                case 2: c2 = t.pixelFormat
                case 3: c3 = t.pixelFormat
                case 4: c4 = t.pixelFormat
                case 5: c5 = t.pixelFormat
                case 6: c6 = t.pixelFormat
                case 7: c7 = t.pixelFormat
                default: break
                }
            }

            var depthFormat: MTLPixelFormat = .invalid
            var stencilFormat: MTLPixelFormat = .invalid
            var depthStencil: (any MTLDepthStencilState)? = nil
            if let depthStencilAttachmentToClear {
                sampleCount = UInt(depthStencilAttachmentToClear.sampleCount)
                depthFormat =
                    (!depthAttachmentToClear || WebGPU.Metal.Device.isStencilOnlyFormat(depthStencilAttachmentToClear.pixelFormat))
                    ? .invalid : depthStencilAttachmentToClear.pixelFormat

                // The clear pass has the stencil attachment also when it clears only the depth: it loads the stencil.
                if (stencilAttachmentToClear || depthAttachmentToClear)
                    && (depthStencilAttachmentToClear.pixelFormat == .depth32Float_stencil8
                        || depthStencilAttachmentToClear.pixelFormat == .stencil8
                        || depthStencilAttachmentToClear.pixelFormat == .x32_stencil8)
                {
                    stencilFormat = depthStencilAttachmentToClear.pixelFormat
                }
                depthStencil = device.clearDepthStencilState()
            }

            precondition(sampleCount != 0, "sampleCount must be non-zero")
            let pso = device.clearRenderPipelineState(sampleCount, c0, c1, c2, c3, c4, c5, c6, c7, depthFormat, stencilFormat)
            return (pso, depthStencil)
        }

        if attachmentsToClear.isEmpty && !depthAttachmentToClear && !stencilAttachmentToClear {
            return endEncoding(existingEncoder)
        }
        if !stencilAttachmentToClear && !depthAttachmentToClear {
            depthStencilAttachmentToClear = nil
        }

        let device = m_device.ptr().device()
        guard device != nil else {
            return endEncoding(existingEncoder)
        }
        var clearRenderCommandEncoder = existingEncoder
        if clearRenderCommandEncoder == nil {
            let clearDescriptor = MTLRenderPassDescriptor()
            if depthAttachmentToClear {
                clearDescriptor.depthAttachment.loadAction = .clear
                clearDescriptor.depthAttachment.storeAction = .store
                clearDescriptor.depthAttachment.clearDepth = depthClearValue
                clearDescriptor.depthAttachment.texture = depthStencilAttachmentToClear
            }

            if stencilAttachmentToClear {
                clearDescriptor.stencilAttachment.loadAction = .clear
                clearDescriptor.stencilAttachment.storeAction = .store
                clearDescriptor.stencilAttachment.clearStencil = stencilClearValue
                clearDescriptor.stencilAttachment.texture = depthStencilAttachmentToClear
            } else if depthAttachmentToClear, let dsTexture = depthStencilAttachmentToClear {
                // Depth is being pre-cleared but stencil has valid data (previously cleared).
                // Load the stencil to preserve it — without this, the pre-clear pass uses
                // MTLLoadActionDontCare for stencil, silently discarding what was written.
                let fmt = dsTexture.pixelFormat
                let hasStencil =
                    (fmt == .depth32Float_stencil8
                        || fmt == .x32_stencil8
                        || fmt == .stencil8)
                if hasStencil {
                    clearDescriptor.stencilAttachment.loadAction = .load
                    clearDescriptor.stencilAttachment.storeAction = .store
                    clearDescriptor.stencilAttachment.texture = depthStencilAttachmentToClear
                }
            }

            if attachmentsToClear.count == 0 {
                guard let depthStencilAttachmentToClear else {
                    fatalError()
                }
                clearDescriptor.defaultRasterSampleCount = depthStencilAttachmentToClear.sampleCount
                clearDescriptor.renderTargetWidth = depthStencilAttachmentToClear.width
                clearDescriptor.renderTargetHeight = depthStencilAttachmentToClear.height
            }
            for (key, textureAndClearColor) in attachmentsToClear {
                let t = textureAndClearColor.texture
                let mtlAttachment = clearDescriptor.colorAttachments[key.intValue]
                mtlAttachment?.loadAction = .clear
                mtlAttachment?.storeAction = .store
                mtlAttachment?.clearColor = textureAndClearColor.clearColor
                mtlAttachment?.texture = t
                mtlAttachment?.level = 0
                mtlAttachment?.slice = 0
                mtlAttachment?.depthPlane = Int(textureAndClearColor.depthPlane)
            }
            clearRenderCommandEncoder = m_commandBuffer?.makeRenderCommandEncoder(descriptor: clearDescriptor)
            setExistingEncoder(clearRenderCommandEncoder)
            didCreateRenderCommandEncoder()
        }

        let (pso, depthStencil) = createSimplePso(
            attachmentsToClear: attachmentsToClear,
            depthStencilAttachmentToClear: depthStencilAttachmentToClear,
            depthAttachmentToClear: depthAttachmentToClear,
            stencilAttachmentToClear: stencilAttachmentToClear,
            device: m_device.ptr()
        )

        guard let pso else {
            fatalError("pso should not be nil")
        }

        clearRenderCommandEncoder?.setRenderPipelineState(pso)
        if let depthStencil {
            clearRenderCommandEncoder?.setDepthStencilState(depthStencil)
        }
        clearRenderCommandEncoder?.setCullMode(.none)
        clearRenderCommandEncoder?.drawPrimitives(type: .point, vertexStart: 0, vertexCount: 1, instanceCount: 1, baseInstance: 0)
        m_device.ptr().getQueue().ptr().endEncoding(clearRenderCommandEncoder, m_commandBuffer)
        setExistingEncoder(nil)
    }

    private func timestampWriteIndex(writeIndex: UInt32) -> Int {
        writeIndex == WGPU_QUERY_SET_INDEX_UNDEFINED ? 0 : Int(UInt(writeIndex))
    }

    private func timestampWriteIndex(
        writeIndex: UInt32,
        defaultValue: Int,
        offset: UInt32
    ) -> Int {
        writeIndex == WGPU_QUERY_SET_INDEX_UNDEFINED ? defaultValue : Int(UInt(writeIndex + offset))
    }

    private func errorValidatingCopyBufferToBuffer(
        source: WebGPU.Metal.Buffer,
        sourceOffset: UInt64,
        destination: WebGPU.Metal.Buffer,
        destinationOffset: UInt64,
        size: UInt64
    ) -> String? {
        func errorString(_ format: String) -> String {
            "GPUCommandEncoder.copyBufferToBuffer: \(format)"
        }
        if !source.isDestroyed() && !CxxBridging.isValidToUseWithBufferCommandEncoder(source, self) {
            return errorString("source buffer is not valid")
        }

        if !destination.isDestroyed() && !CxxBridging.isValidToUseWithBufferCommandEncoder(destination, self) {
            return errorString("destination buffer is not valid")
        }

        if !source.usage().contains(WebGPU.BufferUsage.CopySource) {
            return errorString("source usage does not have COPY_SRC")
        }

        if !destination.usage().contains(WebGPU.BufferUsage.CopyDestination) {
            return errorString("destination usage does not have COPY_DST")
        }

        if destination.state() == WebGPU.Metal.Buffer.State.MappingPending || source.state() == WebGPU.Metal.Buffer.State.MappingPending {
            return errorString("destination state is not unmapped or source state is not unmapped")
        }

        if size % 4 != 0 {
            return errorString("size is not a multiple of 4")
        }

        if sourceOffset % 4 != 0 {
            return errorString("source offset is not a multiple of 4")
        }

        if destinationOffset % 4 != 0 {
            return errorString("destination offset is not a multiple of 4")
        }
        var sourceEnd = sourceOffset
        var didOverflow = false
        (sourceEnd, didOverflow) = sourceEnd.addingReportingOverflow(size)
        if didOverflow {
            return errorString("source size + offset overflows")
        }
        var destinationEnd = destinationOffset
        (destinationEnd, didOverflow) = destinationEnd.addingReportingOverflow(size)
        if didOverflow {
            return errorString("destination size + offset overflows")
        }

        if source.initialSize() < sourceEnd {
            return errorString("source size + offset overflows")
        }

        if destination.initialSize() < destinationEnd {
            return errorString("destination size + offset overflows")
        }
        // FIXME: rdar://138415945
        if CxxBridging.areBuffersEqual(source, destination) {
            return errorString("source equals destination not valid")
        }

        return nil
    }

    private func areCopyCompatible(format1: WebGPU.TextureFormat, format2: WebGPU.TextureFormat) -> Bool {
        // https://gpuweb.github.io/gpuweb/#copy-compatible
        format1 == format2 ? true : WebGPU.Metal.Texture.removeSRGBSuffix(format1) == WebGPU.Metal.Texture.removeSRGBSuffix(format2)
    }

    private func errorValidatingCopyTextureToTexture(
        source: WebGPU.TexelCopyTextureInfo,
        destination: WebGPU.TexelCopyTextureInfo,
        copySize: WebGPU.Extent3D
    ) -> String? {
        func refersToAllAspects(format: WebGPU.TextureFormat, aspect: WebGPU.TextureAspect) -> Bool {
            switch aspect {
            case WebGPU.TextureAspect.All:
                return true
            case WebGPU.TextureAspect.StencilOnly:
                return WebGPU.Metal.Texture.containsStencilAspect(format) && !WebGPU.Metal.Texture.containsDepthAspect(format)
            case WebGPU.TextureAspect.DepthOnly:
                return WebGPU.Metal.Texture.containsDepthAspect(format) && !WebGPU.Metal.Texture.containsStencilAspect(format)
            default:
                assertionFailure()
                return false
            }
        }
        func errorString(_ error: String) -> String {
            "GPUCommandEncoder.copyTextureToTexture: \(error)"
        }
        let sourceTexture = WebGPU.Metal.metal(source.texture)
        if !CxxBridging.isValidToUseWithTextureCommandEncoder(sourceTexture, self) {
            return errorString("source texture is not valid to use with this GPUCommandEncoder")
        }

        let destinationTexture = WebGPU.Metal.metal(destination.texture)
        if !CxxBridging.isValidToUseWithTextureCommandEncoder(destinationTexture, self) {
            return errorString("destination texture is not valid to use with this GPUCommandEncoder")
        }

        if let error = WebGPU.Metal.Texture.errorValidatingImageCopyTexture(source, copySize) {
            return errorString(error)
        }

        if !sourceTexture.usage().contains(WebGPU.TextureUsage.CopySource) {
            return errorString("source texture usage does not contain CopySrc")
        }

        if let error = WebGPU.Metal.Texture.errorValidatingImageCopyTexture(destination, copySize) {
            return errorString(error)
        }

        if !destinationTexture.usage().contains(WebGPU.TextureUsage.CopyDestination) {
            return errorString("destination texture usage does not contain CopyDst")
        }

        if sourceTexture.sampleCount() != destinationTexture.sampleCount() {
            return errorString("destination texture sample count does not equal source texture sample count")
        }

        if !areCopyCompatible(format1: sourceTexture.format(), format2: destinationTexture.format()) {
            return errorString("destination texture and source texture are not copy compatible")
        }

        let srcIsDepthOrStencil = WebGPU.Metal.Texture.isDepthOrStencilFormat(sourceTexture.format())
        let dstIsDepthOrStencil = WebGPU.Metal.Texture.isDepthOrStencilFormat(destinationTexture.format())

        if srcIsDepthOrStencil {
            if !refersToAllAspects(format: sourceTexture.format(), aspect: source.aspect)
                || !refersToAllAspects(format: destinationTexture.format(), aspect: destination.aspect)
            {
                return errorString("source or destination do not refer to a single copy aspect")
            }
        } else {
            if source.aspect != WebGPU.TextureAspect.All {
                return errorString("source aspect is not All")
            }
            if !dstIsDepthOrStencil {
                if destination.aspect != WebGPU.TextureAspect.All {
                    return errorString("destination aspect is not All")
                }
            }
        }

        if let error = WebGPU.Metal.Texture.errorValidatingTextureCopyRange(source, copySize) {
            return errorString(error)
        }

        if let error = WebGPU.Metal.Texture.errorValidatingTextureCopyRange(destination, copySize) {
            return errorString(error)
        }

        // https://gpuweb.github.io/gpuweb/#abstract-opdef-set-of-subresources-for-texture-copy
        if WebGPU.Metal.metal(source.texture) === WebGPU.Metal.metal(destination.texture) {
            // Mip levels are never ranges.
            if source.mipLevel == destination.mipLevel {
                switch WebGPU.Metal.metal(source.texture).dimension() {
                case WebGPU.TextureDimension._1d:
                    return errorString("can't copy 1D texture to itself")
                case WebGPU.TextureDimension._2d:
                    let sourceRange = source.origin.z..<(source.origin.z + copySize.depthOrArrayLayers)
                    let destinationRange = destination.origin.z..<(destination.origin.z + copySize.depthOrArrayLayers)
                    if sourceRange.overlaps(destinationRange) {
                        return errorString("can't copy 2D texture to itself with overlapping array range")
                    }
                case WebGPU.TextureDimension._3d:
                    return errorString("can't copy 3D texture to itself")
                default:
                    assertionFailure()
                    return errorString("Default. Should not be reached")
                }
            }
        }

        return nil
    }

    private func errorValidatingCopyTextureToBuffer(
        source: WebGPU.TexelCopyTextureInfo,
        destination: WebGPU.TexelCopyBufferInfo,
        copySize: WebGPU.Extent3D
    ) -> String? {
        func errorString(_ error: String) -> String {
            "GPUCommandEncoder.copyTextureToBuffer: \(error)"
        }
        let sourceTexture = WebGPU.Metal.metal(source.texture)

        if !CxxBridging.isValidToUseWithTextureCommandEncoder(sourceTexture, self) {
            return errorString("source texture is not valid to use with this GPUCommandEncoder")
        }

        if let error = WebGPU.Metal.Texture.errorValidatingImageCopyTexture(source, copySize) {
            return errorString(error)
        }

        if !sourceTexture.usage().contains(WebGPU.TextureUsage.CopySource) {
            return errorString("sourceTexture usage does not contain CopySrc")
        }

        if sourceTexture.sampleCount() != 1 {
            return errorString("sourceTexture sample count != 1")
        }

        var aspectSpecificFormat = sourceTexture.format()

        if WebGPU.Metal.Texture.isDepthOrStencilFormat(sourceTexture.format()) {
            if !WebGPU.Metal.Texture.refersToSingleAspect(sourceTexture.format(), source.aspect) {
                return errorString("copying to depth stencil texture with more than one aspect")
            }

            if !WebGPU.Metal.Texture.isValidDepthStencilCopySource(sourceTexture.format(), source.aspect) {
                return errorString("copying to depth stencil texture, validDepthStencilCopySource fails")
            }

            guard let format = Optional(fromCxx: WebGPU.Metal.Texture.aspectSpecificFormat(sourceTexture.format(), source.aspect)) else {
                return errorString("source aspect has no aspect-specific format")
            }
            aspectSpecificFormat = format
        }

        if let error = errorValidatingImageCopyBuffer(imageCopyBuffer: destination) {
            return errorString(error)
        }

        if !WebGPU.Metal.metal(destination.buffer).usage().contains(WebGPU.BufferUsage.CopyDestination) {
            return errorString("destination buffer usage does not contain CopyDst")
        }

        if let error = WebGPU.Metal.Texture.errorValidatingTextureCopyRange(source, copySize) {
            return errorString(error)
        }

        if !WebGPU.Metal.Texture.isDepthOrStencilFormat(sourceTexture.format()) {
            let texelBlockSize = WebGPU.Metal.Texture.texelBlockSize(sourceTexture.format())
            // FIXME (rdar://195604092): Read value() as UInt32; Swift 6.4 miscompiles non-default value<U>() on arm64_32.
            if destination.layout.offset % UInt64(texelBlockSize.value() as UInt32) != 0 {
                return errorString("destination.layout.offset is not a multiple of texelBlockSize")
            }
        }

        if WebGPU.Metal.Texture.isDepthOrStencilFormat(sourceTexture.format()) {
            if destination.layout.offset % 4 != 0 {
                return errorString("destination.layout.offset is not a multiple of 4")
            }
        }

        if let error = WebGPU.Metal.Texture.errorValidatingLinearTextureData(
            destination.layout,
            WebGPU.Metal.metal(destination.buffer).initialSize(),
            aspectSpecificFormat,
            copySize
        ) {
            return errorString(error)
        }
        return nil
    }

    private func errorValidatingImageCopyBuffer(imageCopyBuffer: WebGPU.TexelCopyBufferInfo) -> String? {
        // https://gpuweb.github.io/gpuweb/#abstract-opdef-validating-gpuimagecopybuffer
        let buffer = WebGPU.Metal.metal(imageCopyBuffer.buffer)
        if !CxxBridging.isValidToUseWithBufferCommandEncoder(buffer, self) {
            return "buffer is not valid"
        }

        if let bytesPerRow = Optional(fromCxx: imageCopyBuffer.layout.bytesPerRow), bytesPerRow % 256 != 0 {
            return "imageCopyBuffer.layout.bytesPerRow is not a multiple of 256"
        }

        return nil
    }

    private func errorValidatingCopyBufferToTexture(
        source: WebGPU.TexelCopyBufferInfo,
        destination: WebGPU.TexelCopyTextureInfo,
        copySize: WebGPU.Extent3D
    ) -> String? {
        func errorString(_ error: String) -> String {
            "GPUCommandEncoder.copyBufferToTexture: \(error)"
        }
        let destinationTexture = WebGPU.Metal.metal(destination.texture)
        let sourceBuffer = WebGPU.Metal.metal(source.buffer)

        if let error = errorValidatingImageCopyBuffer(imageCopyBuffer: source) {
            return errorString(error)
        }

        if !sourceBuffer.usage().contains(WebGPU.BufferUsage.CopySource) {
            return errorString("source usage does not contain CopySrc")
        }

        if !CxxBridging.isValidToUseWithTextureCommandEncoder(destinationTexture, self) {
            return errorString("destination texture is not valid to use with this GPUCommandEncoder")
        }

        if let error = WebGPU.Metal.Texture.errorValidatingImageCopyTexture(destination, copySize) {
            return errorString(error)
        }

        if !destinationTexture.usage().contains(WebGPU.TextureUsage.CopyDestination) {
            return errorString("destination usage does not contain CopyDst")
        }

        if destinationTexture.sampleCount() != 1 {
            return errorString("destination sample count is not one")
        }

        var aspectSpecificFormat = destinationTexture.format()

        if WebGPU.Metal.Texture.isDepthOrStencilFormat(destinationTexture.format()) {
            if !WebGPU.Metal.Texture.refersToSingleAspect(destinationTexture.format(), destination.aspect) {
                return errorString("destination aspect refers to more than one asepct")
            }

            if !WebGPU.Metal.Texture.isValidDepthStencilCopyDestination(destinationTexture.format(), destination.aspect) {
                return errorString("destination is not valid depthStencilCopyDestination")
            }

            guard let format = Optional(fromCxx: WebGPU.Metal.Texture.aspectSpecificFormat(destinationTexture.format(), destination.aspect))
            else {
                return errorString("destination aspect has no aspect-specific format")
            }
            aspectSpecificFormat = format
        }

        if let error = WebGPU.Metal.Texture.errorValidatingTextureCopyRange(destination, copySize) {
            return errorString(error)
        }

        if !WebGPU.Metal.Texture.isDepthOrStencilFormat(destinationTexture.format()) {
            let texelBlockSize = WebGPU.Metal.Texture.texelBlockSize(destinationTexture.format())
            // FIXME (rdar://195604092): Read value() as UInt32; Swift 6.4 miscompiles non-default value<U>() on arm64_32.
            if source.layout.offset % UInt64(texelBlockSize.value() as UInt32) != 0 {
                return errorString("source.layout.offset is not a multiple of texelBlockSize")
            }
        }

        if WebGPU.Metal.Texture.isDepthOrStencilFormat(destinationTexture.format()) {
            if source.layout.offset % 4 != 0 {
                return errorString("source.layout.offset is not a multiple of four for depth stencil format")
            }
        }

        if let error = WebGPU.Metal.Texture.errorValidatingLinearTextureData(
            source.layout,
            WebGPU.Metal.metal(source.buffer).initialSize(),
            aspectSpecificFormat,
            copySize
        ) {
            return errorString(error)
        }
        return nil
    }

    private func errorValidatingRenderPassDescriptor(descriptor: borrowing WebGPU.RenderPassDescriptor) -> String? {
        if let occlusionQuery = WebGPU.Metal.metalOrNull(descriptor.occlusionQuerySet) {
            if !CxxBridging.isValidToUseWithQuerySetCommandEncoder(occlusionQuery, self) {
                return "occlusion query does not match the device"
            }
            if Optional(fromCxx: occlusionQuery.type()) != WebGPU.QueryType.Occlusion {
                return "occlusion query type is not occlusion"
            }
        }
        if let timestampWrites = Optional(fromCxx: descriptor.timestampWrites) {
            return errorValidatingTimestampWrites(timestampWrites: timestampWrites)
        }
        return nil
    }

    // WGPU_QUERY_SET_INDEX_UNDEFINED for std::nullopt.
    private func writeIndex(_ timestampWrites: WebGPU.PassTimestampWrites, beginning: Bool) -> UInt32 {
        let index = beginning ? timestampWrites.beginningOfPassWriteIndex : timestampWrites.endOfPassWriteIndex
        return Optional(fromCxx: index) ?? UInt32(WGPU_QUERY_SET_INDEX_UNDEFINED)
    }

    private func errorValidatingTimestampWrites(timestampWrites: WebGPU.PassTimestampWrites) -> String? {
        if !m_device.ptr().hasFeature(WebGPU.FeatureName.TimestampQuery) {
            return "device does not have timestamp query feature"
        }

        let querySet = WebGPU.Metal.metal(timestampWrites.querySet)
        if Optional(fromCxx: querySet.type()) != WebGPU.QueryType.Timestamp {
            return "query type is not timestamp but \(querySet.type())"
        }

        if !CxxBridging.isValidToUseWithQuerySetCommandEncoder(querySet, self) {
            return "device mismatch"
        }

        let querySetCount = querySet.count()
        let rawBeginningOfPassWriteIndex = writeIndex(timestampWrites, beginning: true)
        let rawEndOfPassWriteIndex = writeIndex(timestampWrites, beginning: false)
        let beginningOfPassWriteIndex = timestampWriteIndex(writeIndex: rawBeginningOfPassWriteIndex)
        let endOfPassWriteIndex = timestampWriteIndex(writeIndex: rawEndOfPassWriteIndex)
        if beginningOfPassWriteIndex >= querySetCount || endOfPassWriteIndex >= querySetCount
            || rawBeginningOfPassWriteIndex == rawEndOfPassWriteIndex
        {
            return
                "writeIndices mismatch: beginningOfPassWriteIndex(\(beginningOfPassWriteIndex) >= querySetCount(\(querySetCount) || endOfPassWriteIndex(\(endOfPassWriteIndex)) >= querySetCount(\(querySetCount)) || timestampWrite.beginningOfPassWriteIndex(\(rawBeginningOfPassWriteIndex) == timestampWrite.endOfPassWriteIndex(\(rawEndOfPassWriteIndex))"
        }

        return nil
    }

    private func errorValidatingComputePassDescriptor(descriptor: WebGPU.ComputePassDescriptor) -> String? {
        if let timestampWrites = Optional(fromCxx: descriptor.timestampWrites) {
            return errorValidatingTimestampWrites(timestampWrites: timestampWrites)
        }
        return nil
    }

    private func loadAction(loadOp: WebGPU.LoadOp?, readOnly: Bool = false) -> MTLLoadAction {
        guard let loadOp else {
            return readOnly ? .load : .dontCare
        }
        switch loadOp {
        case WebGPU.LoadOp.Load:
            return .load
        case WebGPU.LoadOp.Clear:
            return .clear
        default:
            assertionFailure()
            return .dontCare
        }
    }

    private func storeAction(storeOp: WebGPU.StoreOp?, hasResolveTarget: Bool = false) -> MTLStoreAction {
        guard let storeOp else {
            return hasResolveTarget ? .multisampleResolve : .dontCare
        }
        switch storeOp {
        case WebGPU.StoreOp.Store:
            return hasResolveTarget ? .storeAndMultisampleResolve : .store
        case WebGPU.StoreOp.Discard:
            return hasResolveTarget ? .multisampleResolve : .dontCare
        default:
            assertionFailure()
            return .dontCare
        }
    }

    private func isMultisampleTexture(texture: any MTLTexture) -> Bool {
        texture.textureType == .type2DMultisample || texture.textureType == .type2DMultisampleArray
    }

    func beginRenderPass(descriptor: borrowing WebGPU.RenderPassDescriptor) -> CxxBridging.RefRenderPassEncoder {
        let maxDrawCount = Optional(fromCxx: descriptor.maxDrawCount) ?? UInt64.max

        guard prepareTheEncoderState() else {
            self.generateInvalidEncoderStateError()
            // https://gpuweb.github.io/gpuweb/#dom-gpurenderpassencoder-end
            // A pass begun while the command encoder was already locked by another pass never took
            // the encoder over. Ending it is a validation error the page can catch, not a no-op.
            return WebGPU.Metal.RenderPassEncoder.createInvalidWithEncoderStateNotOpen(self, m_device.ptr(), "encoder state is not valid")
        }

        if let error = errorValidatingRenderPassDescriptor(descriptor: descriptor) {
            return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), error)
        }

        if let commandBuffer = m_commandBuffer, commandBuffer.status.rawValue >= MTLCommandBufferStatus.enqueued.rawValue {
            return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "command buffer has already been committed")
        }

        // Before anything in this pass is attached to m_commandBuffer, including the timestamps buffer
        // tracked below.
        rotateCommandBufferIfNeeded()

        let mtlDescriptor = MTLRenderPassDescriptor()
        var counterSampleBuffer = WebGPU.Metal.QuerySet.CounterSampleBuffer()
        let optionalTimestampWrites = Optional(fromCxx: descriptor.timestampWrites)
        if let timestampWrites = optionalTimestampWrites {
            let timestampsWrites = WebGPU.Metal.metal(timestampWrites.querySet)
            counterSampleBuffer = timestampsWrites.counterSampleBufferWithOffset()
            timestampsWrites.setCommandEncoder(self)
        }

        if m_device.ptr().enableEncoderTimestamps() || counterSampleBuffer.buffer != nil {
            if let buffer = counterSampleBuffer.buffer, let timestampWrites = optionalTimestampWrites {
                mtlDescriptor.sampleBufferAttachments[0].sampleBuffer = buffer
                mtlDescriptor.sampleBufferAttachments[0].startOfVertexSampleIndex = timestampWriteIndex(
                    writeIndex: writeIndex(timestampWrites, beginning: true),
                    defaultValue: MTLCounterDontSample,
                    offset: counterSampleBuffer.offset
                )
                mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex = timestampWriteIndex(
                    writeIndex: writeIndex(timestampWrites, beginning: false),
                    defaultValue: MTLCounterDontSample,
                    offset: counterSampleBuffer.offset
                )
                mtlDescriptor.sampleBufferAttachments[0].startOfFragmentSampleIndex =
                    mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex
                mtlDescriptor.sampleBufferAttachments[0].endOfFragmentSampleIndex =
                    mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex
                m_device.ptr().trackTimestampsBuffer(m_commandBuffer, buffer)
            } else {
                mtlDescriptor.sampleBufferAttachments[0].sampleBuffer =
                    counterSampleBuffer.buffer ?? m_device.ptr().timestampsBuffer(m_commandBuffer, 4)
                mtlDescriptor.sampleBufferAttachments[0].startOfVertexSampleIndex = 0
                mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex = 1
                mtlDescriptor.sampleBufferAttachments[0].startOfFragmentSampleIndex = 2
                mtlDescriptor.sampleBufferAttachments[0].endOfFragmentSampleIndex = 3
            }
        }

        guard descriptor.colorAttachmentCount() <= 8 else {
            return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "color attachment count is > 8")
        }

        finalizeBlitCommandEncoder()

        var attachmentsToClear: [NSNumber: TextureAndClearColor] = [:]
        var zeroColorTargets = true
        var bytesPerSample: UInt32 = 0
        let maxColorAttachmentBytesPerSample = m_device.ptr().limitsCopy().maxColorAttachmentBytesPerSample
        var textureWidth: UInt32 = 0
        var textureHeight: UInt32 = 0
        var sampleCount: UInt32 = 0

        var depthSlices: [ObjectIdentifier?: Set<UInt64>] = [:]
        // FIXME: it shouldn't be necessary to pass colorAttachmentCount here
        var compositorTextureSlice: UInt32 = 0
        if descriptor.colorAttachmentCount() != 0 {
            var promotedLazyClearMask: UInt8 = 0
            for i in 0..<descriptor.colorAttachmentCount() {
                // An empty slot has no attachment.
                guard let attachment = Optional(fromCxx: WebGPU.Metal.resolvedColorAttachment(descriptor, i)) else {
                    continue
                }
                let optionalResolveTarget = Optional(fromCxx: attachment.resolveTarget)

                // MTLRenderPassColorAttachmentDescriptorArray is bounds-checked internally, so this is guaranteed to be non-nil.
                // swift-format-ignore: NeverForceUnwrap
                let mtlAttachment = mtlDescriptor.colorAttachments[i]!

                mtlAttachment.clearColor = MTLClearColor(
                    red: attachment.clearValue.r,
                    green: attachment.clearValue.g,
                    blue: attachment.clearValue.b,
                    alpha: attachment.clearValue.a
                )

                var texture = attachment.view
                if !CxxBridging.isValidToUseWith(texture, self) {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "device mismatch")
                }

                if textureWidth != 0
                    && (texture.width() != textureWidth || texture.height() != textureHeight || sampleCount != texture.sampleCount())
                {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "texture size does not match")
                }

                textureWidth = texture.width()
                textureHeight = texture.height()
                sampleCount = texture.sampleCount()
                let textureFormat = texture.format()
                bytesPerSample = roundUpToMultipleOfNonPowerOfTwoUInt32UInt32(
                    WebGPU.Metal.Texture.renderTargetPixelByteAlignment(textureFormat),
                    bytesPerSample
                )
                bytesPerSample += WebGPU.Metal.Texture.renderTargetPixelByteCost(textureFormat)
                if bytesPerSample > maxColorAttachmentBytesPerSample {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "total bytes per sample exceeds limit")
                }

                let textureIsDestroyed = texture.isDestroyed()
                if !textureIsDestroyed {
                    if !texture.usage().contains(WebGPU.TextureUsage.RenderAttachment)
                        || !WebGPU.Metal.Texture.isColorRenderableFormat(textureFormat, m_device.ptr())
                    {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "color attachment is not renderable")
                    }

                    if !WebGPU.Metal.isRenderableTextureView(texture, attachment.loadOp, attachment.storeOp) {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "texture view is not renderable")
                    }
                }
                texture.setCommandEncoder(self)

                let mtlTexture = texture.texture()
                mtlAttachment.texture = mtlTexture
                if mtlAttachment.texture == nil {
                    if !textureIsDestroyed {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "color attachment's texture is nil")
                    }
                    continue
                }
                mtlAttachment.level = 0
                mtlAttachment.slice = 0
                var depthSliceOrArrayLayer: UInt64 = 0
                #if compiler(>=6.4)
                if let depthSlice = Optional(fromCxx: attachment.depthSlice) {
                    if !texture.is3DTexture() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depthSlice specified on 2D texture")
                    }
                    depthSliceOrArrayLayer = textureIsDestroyed ? 0 : UInt64(depthSlice)
                    if depthSliceOrArrayLayer >= texture.depthOrArrayLayers() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "depthSlice is greater than texture's depth or array layers"
                        )
                    }
                } else {
                    if texture.is3DTexture() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "textureDimension is 3D and no depth slice is specified"
                        )
                    }
                    depthSliceOrArrayLayer = UInt64(textureIsDestroyed ? 0 : texture.baseArrayLayer())
                }
                #else
                // FIXME: (rdar://170907318) Remove this branch once the minimum supported compiler is Swift 6.4.
                if var depthSlice = Optional(fromCxx: attachment.depthSlice) {
                    if !texture.is3DTexture() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depthSlice specified on 2D texture")
                    }
                    depthSliceOrArrayLayer = textureIsDestroyed ? 0 : UInt64(depthSlice)
                    if depthSliceOrArrayLayer >= texture.depthOrArrayLayers() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "depthSlice is greater than texture's depth or array layers"
                        )
                    }
                } else {
                    if texture.is3DTexture() {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "textureDimension is 3D and no depth slice is specified"
                        )
                    }
                    depthSliceOrArrayLayer = UInt64(textureIsDestroyed ? 0 : texture.baseArrayLayer())
                }
                #endif
                let bridgedTexture = texture.parentTexture().map(ObjectIdentifier.init)
                let baseMipLevel = textureIsDestroyed ? 0 : texture.baseMipLevel()
                let depthAndMipLevel: UInt64 = depthSliceOrArrayLayer | (UInt64(baseMipLevel) << 32)

                guard depthSlices[bridgedTexture, default: []].insert(depthAndMipLevel).inserted else {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(
                        self,
                        m_device.ptr(),
                        "attempting to render to overlapping color attachment"
                    )
                }

                mtlAttachment.depthPlane = texture.is3DTexture() ? Int(depthSliceOrArrayLayer) : 0
                mtlAttachment.slice = 0
                mtlAttachment.loadAction = loadAction(loadOp: attachment.loadOp)
                mtlAttachment.storeAction = storeAction(
                    storeOp: attachment.storeOp,
                    hasResolveTarget: optionalResolveTarget != nil
                )

                zeroColorTargets = false
                var textureToClear: (any MTLTexture)? = nil
                if mtlAttachment.loadAction == .load && !texture.previouslyCleared() {
                    textureToClear = mtlAttachment.texture
                }

                var compositorTexture = texture
                // FIXME: (rdar://170907318) This should be changed to `if let` when possible.
                if var resolveTarget = optionalResolveTarget {
                    compositorTexture = resolveTarget

                    if !CxxBridging.isValidToUseWith(resolveTarget, self) {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "resolve target created from different device"
                        )
                    }
                    resolveTarget.setCommandEncoder(self)
                    let resolveTexture = resolveTarget.texture()
                    #if compiler(>=6.4)
                    guard let resolveTexture, let mtlTexture else {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "resolveTexture/mtlTexture is nil")
                    }
                    #else
                    // FIXME: (rdar://170907318) Remove this branch once the minimum supported compiler is Swift 6.4.
                    guard var resolveTexture, var mtlTexture else {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "resolveTexture/mtlTexture is nil")
                    }
                    #endif

                    if mtlTexture.sampleCount == 1
                        || resolveTexture.sampleCount != 1
                        || isMultisampleTexture(texture: resolveTexture)
                        || !isMultisampleTexture(texture: mtlTexture)
                        || !WebGPU.Metal.isRenderableTextureView(resolveTarget, attachment.loadOp, attachment.storeOp)
                        || mtlTexture.pixelFormat != resolveTexture.pixelFormat
                        || !WebGPU.Metal.Texture.supportsResolve(resolveTarget.format(), m_device.ptr())
                    {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "resolve target is invalid")
                    }

                    if !resolveTarget.isDestroyed()
                        || (resolveTexture.width == mtlTexture.width && resolveTexture.height == mtlTexture.height)
                    {
                        mtlAttachment.resolveTexture = resolveTexture
                        mtlAttachment.resolveLevel = 0
                        mtlAttachment.resolveSlice = 0
                        mtlAttachment.resolveDepthPlane = 0
                    } else {
                        mtlAttachment.storeAction = storeAction(storeOp: attachment.storeOp)
                    }
                    if resolveTarget.width() != texture.width()
                        || resolveTarget.height() != texture.height()
                        || (!textureIsDestroyed && !resolveTarget.isDestroyed()
                            && (resolveTexture.width != mtlTexture.width || resolveTexture.height != mtlTexture.height))
                    {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "resolve target dimensions are invalid")
                    }
                }

                if let rateMap = compositorTexture.rasterizationMapForSlice(compositorTexture.parentRelativeSlice()) {
                    mtlDescriptor.rasterizationRateMap = rateMap
                    compositorTextureSlice = compositorTexture.parentRelativeSlice()
                }

                func configureLazyAttachmentClear(_ clearTexture: any MTLTexture) {
                    if texture.is3DTexture() {
                        if let parentTexture = texture.parentTextureObject() {
                            clearTextureIfNeeded(parentTexture, UInt(baseMipLevel), 0, m_device.ptr(), ensureBlitCommandEncoder())
                            finalizeBlitCommandEncoder()
                        }
                    } else if mtlAttachment.storeAction == .store
                        && optionalResolveTarget == nil
                        && mtlDescriptor.rasterizationRateMap == nil
                    {
                        // Promoting to .clear also keeps canDeferRenderCommandEncoder false so a draw-less pass still clears.
                        mtlAttachment.loadAction = .clear
                        mtlAttachment.clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 0)
                        promotedLazyClearMask |= 1 << UInt8(i)
                    } else {
                        attachmentsToClear[i as NSNumber] = TextureAndClearColor(texture: clearTexture)
                    }
                    if !texture.is3DTexture() {
                        texture.setProvisionallyCleared(self)
                    }
                    // FIXME: (rdar://170907318) This should be changed to `if let` when possible.
                    if var resolveTarget = optionalResolveTarget {
                        resolveTarget.setProvisionallyCleared(self)
                    }
                }

                #if compiler(>=6.4)
                if let textureToClear {
                    configureLazyAttachmentClear(textureToClear)
                }
                #else
                // FIXME: (rdar://170907318) Remove this branch once the minimum supported compiler is Swift 6.4.
                if var textureToClear {
                    configureLazyAttachmentClear(textureToClear)
                }
                #endif
            }

            if mtlDescriptor.rasterizationRateMap != nil && promotedLazyClearMask != 0 {
                for i in 0..<descriptor.colorAttachmentCount() where (promotedLazyClearMask & (1 << UInt8(i))) != 0 {
                    // swift-format-ignore: NeverForceUnwrap
                    let mtlAttachment = mtlDescriptor.colorAttachments[i]!
                    mtlAttachment.loadAction = .load
                    if let clearTexture = mtlAttachment.texture {
                        attachmentsToClear[i as NSNumber] = TextureAndClearColor(texture: clearTexture)
                    }
                }
            }
        }

        var depthReadOnly = false
        var stencilReadOnly = false
        var hasStencilComponent = false
        var hasDepthComponent = false
        var depthStencilAttachmentToClear: (any MTLTexture)? = nil
        var depthAttachmentToClear = false
        let optionalDepthStencilAttachment = Optional(fromCxx: WebGPU.Metal.resolvedDepthStencilAttachment(descriptor))
        if let attachment = optionalDepthStencilAttachment {
            let textureView = attachment.view
            if !CxxBridging.isValidToUseWith(textureView, self) {
                return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depth stencil texture device mismatch")
            }
            let metalDepthStencilTexture = textureView.texture()
            let textureFormat = textureView.format()
            hasStencilComponent = WebGPU.Metal.Texture.containsStencilAspect(textureFormat)
            hasDepthComponent = WebGPU.Metal.Texture.containsDepthAspect(textureFormat)
            let isDestroyed = textureView.isDestroyed()
            if !isDestroyed {
                if textureWidth != 0
                    && (textureView.width() != textureWidth || textureView.height() != textureHeight
                        || sampleCount != textureView.sampleCount())
                {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depth stencil texture dimensions mismatch")
                }
                if textureView.arrayLayerCount() > 1 || textureView.mipLevelCount() > 1 {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(
                        self,
                        m_device.ptr(),
                        "depth stencil texture has more than one array layer or mip level"
                    )
                }
            }

            if !WebGPU.Metal.isRenderableDepthStencilTextureView(
                textureView,
                m_device.ptr(),
                isDestroyed,
                hasDepthComponent,
                attachment.depthLoadOp,
                attachment.depthStoreOp,
                hasStencilComponent,
                attachment.stencilLoadOp,
                attachment.stencilStoreOp
            ) {
                return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depth stencil texture is not renderable")
            }

            depthReadOnly = attachment.depthReadOnly
            if hasDepthComponent {
                // This is safe because the `depthAttachment` property is `null_resettable` in Objective C.
                // swift-format-ignore: NeverForceUnwrap
                let mtlAttachment = mtlDescriptor.depthAttachment!

                let clearDepth = WebGPU.Metal.RenderPassEncoder
                    .quantizedDepthValue(Double(attachment.depthClearValue), textureView.format())
                    .clamped(to: 0...1)

                mtlAttachment.clearDepth = Optional(fromCxx: attachment.depthLoadOp) == WebGPU.LoadOp.Clear ? clearDepth : 1.0
                mtlAttachment.texture = metalDepthStencilTexture
                mtlAttachment.level = 0
                mtlAttachment.loadAction = loadAction(loadOp: Optional(fromCxx: attachment.depthLoadOp), readOnly: attachment.depthReadOnly)
                mtlAttachment.storeAction = storeAction(storeOp: Optional(fromCxx: attachment.depthStoreOp))

                if mtlDescriptor.rasterizationRateMap != nil && metalDepthStencilTexture?.sampleCount ?? 1 > 1 {
                    if let depthTexture = m_device.ptr().getXRViewSubImageDepthTexture() {
                        mtlAttachment.resolveTexture = depthTexture
                        mtlAttachment.storeAction = storeAction(storeOp: Optional(fromCxx: attachment.depthStoreOp), hasResolveTarget: true)
                        mtlAttachment.resolveSlice = Int(compositorTextureSlice)
                    }
                }

                if mtlAttachment.loadAction == .load && mtlAttachment.storeAction == .dontCare && !textureView.previouslyCleared() {
                    depthStencilAttachmentToClear = mtlAttachment.texture
                    depthAttachmentToClear = mtlAttachment.texture != nil
                }
            }

            if !isDestroyed {
                if hasDepthComponent && !depthReadOnly {
                    if Optional(fromCxx: attachment.depthLoadOp) == nil || Optional(fromCxx: attachment.depthStoreOp) == nil {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "depth load and store op were not specified"
                        )
                    }
                } else if Optional(fromCxx: attachment.depthLoadOp) != nil || Optional(fromCxx: attachment.depthStoreOp) != nil {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depth load and store op were specified")
                }
            }

            if Optional(fromCxx: attachment.depthLoadOp) == WebGPU.LoadOp.Clear
                && (attachment.depthClearValue < 0 || attachment.depthClearValue > 1)
            {
                return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "depth clear value is invalid")
            }

            if zeroColorTargets {
                if isDestroyed {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(
                        self,
                        m_device.ptr(),
                        "no color targets and depth-stencil texture is destroyed"
                    )
                }
                #if compiler(>=6.4)
                guard let metalDepthStencilTexture, metalDepthStencilTexture.sampleCount > 0 else {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(
                        self,
                        m_device.ptr(),
                        "no color targets and depth-stencil texture is nil"
                    )
                }
                #else
                // FIXME: (rdar://170907318) Remove this branch once the minimum supported compiler is Swift 6.4.
                guard var metalDepthStencilTexture, metalDepthStencilTexture.sampleCount > 0 else {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(
                        self,
                        m_device.ptr(),
                        "no color targets and depth-stencil texture is nil"
                    )
                }
                #endif

                mtlDescriptor.defaultRasterSampleCount = metalDepthStencilTexture.sampleCount
                mtlDescriptor.renderTargetWidth = metalDepthStencilTexture.width
                mtlDescriptor.renderTargetHeight = metalDepthStencilTexture.height
            }
        }

        var stencilAttachmentToClear = false
        if let attachment = optionalDepthStencilAttachment {
            // This is safe because the `stencilAttachment` property is `null_resettable` in Objective C.
            // swift-format-ignore: NeverForceUnwrap
            let mtlAttachment = mtlDescriptor.stencilAttachment!
            stencilReadOnly = attachment.stencilReadOnly
            var textureView = attachment.view
            if hasStencilComponent {
                mtlAttachment.texture = textureView.texture()
            }
            mtlAttachment.clearStencil = attachment.stencilClearValue
            mtlAttachment.loadAction = loadAction(loadOp: Optional(fromCxx: attachment.stencilLoadOp), readOnly: attachment.stencilReadOnly)
            mtlAttachment.storeAction = storeAction(storeOp: Optional(fromCxx: attachment.stencilStoreOp))
            let isDestroyed = textureView.isDestroyed()
            if !isDestroyed {
                if hasStencilComponent && !stencilReadOnly {
                    if Optional(fromCxx: attachment.stencilLoadOp) == nil || Optional(fromCxx: attachment.stencilStoreOp) == nil {
                        return WebGPU.Metal.RenderPassEncoder.createInvalid(
                            self,
                            m_device.ptr(),
                            "stencil load and store op were not specified"
                        )
                    }
                } else if Optional(fromCxx: attachment.stencilLoadOp) != nil || Optional(fromCxx: attachment.stencilStoreOp) != nil {
                    return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "stencil load and store op were specified")
                }
            }

            textureView.setCommandEncoder(self)

            if hasStencilComponent
                && mtlAttachment.loadAction == .load
                && mtlAttachment.storeAction == .dontCare
                && !textureView.previouslyCleared()
            {
                depthStencilAttachmentToClear = mtlAttachment.texture
                stencilAttachmentToClear = mtlAttachment.texture != nil
            }
        }

        if zeroColorTargets && mtlDescriptor.renderTargetWidth == 0 {
            return WebGPU.Metal.RenderPassEncoder.createInvalid(self, m_device.ptr(), "zero color and depth targets")
        }

        var visibilityResultBufferSize: UInt = 0
        var visibilityResultBuffer: (any MTLBuffer)? = nil
        if let occlusionQuery = WebGPU.Metal.metalOrNull(descriptor.occlusionQuerySet) {
            occlusionQuery.setCommandEncoder(self)
            if Optional(fromCxx: occlusionQuery.type()) != WebGPU.QueryType.Occlusion {
                return WebGPU.Metal.RenderPassEncoder.createInvalid(
                    self,
                    m_device.ptr(),
                    "querySet for occlusion query was not of type occlusion"
                )
            }
            mtlDescriptor.visibilityResultBuffer = occlusionQuery.visibilityBuffer()
            visibilityResultBuffer = mtlDescriptor.visibilityResultBuffer
            visibilityResultBufferSize = occlusionQuery.isDestroyed() ? UInt.max : UInt(occlusionQuery.visibilityBuffer().length)
        }

        if attachmentsToClear.count != 0 || depthStencilAttachmentToClear != nil {
            if var texture = optionalDepthStencilAttachment?.view, depthStencilAttachmentToClear != nil {
                texture.setProvisionallyCleared(self)
            }

            // FIXME: rdar://138042799 remove default argument.
            runClearEncoder(
                attachmentsToClear: attachmentsToClear,
                depthStencilAttachmentToClear: &depthStencilAttachmentToClear,
                depthAttachmentToClear: depthAttachmentToClear,
                stencilAttachmentToClear: stencilAttachmentToClear,
                depthClearValue: 0,
                stencilClearValue: 0,
                existingEncoder: nil,
            )
        }

        if !m_device.ptr().isValid() {
            return WebGPU.Metal.RenderPassEncoder.createInvalid(
                self,
                m_device.ptr(),
                "GPUDevice was invalid, this will be an error submitting the command buffer"
            )
        }

        // Creates the MTLRenderCommandEncoder, or defers it if the pass cannot change anything without
        // encoding a command.
        return createRenderPassEncoder(
            descriptor,
            visibilityResultBufferSize,
            depthReadOnly,
            stencilReadOnly,
            visibilityResultBuffer,
            maxDrawCount,
            mtlDescriptor
        )
    }

    static func hasValidDimensions(dimension: WebGPU.TextureDimension, width: UInt, height: UInt, depth: UInt) -> Bool {
        switch dimension {
        case WebGPU.TextureDimension._1d:
            width != 0
        case WebGPU.TextureDimension._2d:
            width != 0 && height != 0
        case WebGPU.TextureDimension._3d:
            width != 0 && height != 0 && depth != 0
        default:
            true
        }
    }

    func copyBufferToBuffer(
        source: WebGPU.Metal.Buffer,
        sourceOffset: UInt64,
        destination: WebGPU.Metal.Buffer,
        destinationOffset: UInt64,
        size: UInt64,
    ) {
        // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copybuffertobuffer
        guard prepareTheEncoderState() else {
            generateInvalidEncoderStateError()
            return
        }

        if let error = self.errorValidatingCopyBufferToBuffer(
            source: source,
            sourceOffset: sourceOffset,
            destination: destination,
            destinationOffset: destinationOffset,
            size: size
        ) {
            makeInvalid(error)
            return
        }

        // FIXME: rdar://138042799 remove default argument.
        source.setCommandEncoder(self, false)
        destination.setCommandEncoder(self, false)
        destination.indirectBufferInvalidated(self)
        guard size != 0, !source.isDestroyed() && !destination.isDestroyed() else {
            return
        }

        guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
            return
        }
        blitCommandEncoder.copy(
            from: source.buffer(),
            sourceOffset: Int(sourceOffset),
            to: destination.buffer(),
            destinationOffset: Int(destinationOffset),
            size: Int(size)
        )
    }

    func copyTextureToBuffer(source: WebGPU.TexelCopyTextureInfo, destination: WebGPU.TexelCopyBufferInfo, copySize: WebGPU.Extent3D) {
        // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copytexturetobuffer

        guard prepareTheEncoderState() else {
            generateInvalidEncoderStateError()
            return
        }

        let sourceTexture = WebGPU.Metal.metal(source.texture)
        if let error = errorValidatingCopyTextureToBuffer(source: source, destination: destination, copySize: copySize) {
            makeInvalid(error)
            return
        }

        let apiDestinationBuffer = WebGPU.Metal.metal(destination.buffer)
        sourceTexture.setCommandEncoder(self)
        apiDestinationBuffer.setCommandEncoder(self, false)
        apiDestinationBuffer.indirectBufferInvalidated(self)
        guard !sourceTexture.isDestroyed() && !apiDestinationBuffer.isDestroyed() else {
            return
        }

        var options: MTLBlitOption = []
        switch source.aspect {
        case WebGPU.TextureAspect.All:
            break
        case WebGPU.TextureAspect.StencilOnly:
            options = .stencilFromDepthStencil
        case WebGPU.TextureAspect.DepthOnly:
            options = .depthFromDepthStencil
        default:
            return
        }

        let logicalSize = sourceTexture.logicalMiplevelSpecificTextureExtent(source.mipLevel)
        let widthForMetal = logicalSize.width < source.origin.x ? 0 : min(copySize.width, logicalSize.width - source.origin.x)
        let heightForMetal = logicalSize.height < source.origin.y ? 0 : min(copySize.height, logicalSize.height - source.origin.y)
        let depthForMetal =
            logicalSize.depthOrArrayLayers < source.origin.z
            ? 0 : min(copySize.depthOrArrayLayers, logicalSize.depthOrArrayLayers - source.origin.z)

        guard let destinationBuffer = apiDestinationBuffer.buffer() else {
            return
        }
        var destinationBytesPerRow = UInt(Optional(fromCxx: destination.layout.bytesPerRow) ?? UInt32(WGPU_COPY_STRIDE_UNDEFINED))
        if destinationBytesPerRow == WGPU_COPY_STRIDE_UNDEFINED {
            destinationBytesPerRow = UInt(destinationBuffer.length)
        }

        let sourceTextureFormat = sourceTexture.format()
        guard let aspectSpecificFormat = Optional(fromCxx: WebGPU.Metal.Texture.aspectSpecificFormat(sourceTextureFormat, source.aspect))
        else {
            return
        }
        let blockSize = WebGPU.Metal.Texture.texelBlockSize(aspectSpecificFormat)
        let textureDimension = sourceTexture.dimension()
        var didOverflow: Bool
        switch textureDimension {
        case WebGPU.TextureDimension._1d:
            if !blockSize.hasOverflowed() {
                var product: UInt32 = blockSize.value()
                (product, didOverflow) = product.multipliedReportingOverflow(by: self.m_device.ptr().limitsCopy().maxTextureDimension1D)
                if !didOverflow {
                    destinationBytesPerRow = min(destinationBytesPerRow, UInt(product))
                }
            }
        case WebGPU.TextureDimension._2d, WebGPU.TextureDimension._3d:
            if !blockSize.hasOverflowed() {
                var product: UInt32 = blockSize.value()
                (product, didOverflow) = product.multipliedReportingOverflow(by: self.m_device.ptr().limitsCopy().maxTextureDimension2D)
                if !didOverflow {
                    destinationBytesPerRow = min(destinationBytesPerRow, UInt(product))
                }
            }
        default:
            break
        }

        destinationBytesPerRow = roundUpToMultipleOfNonPowerOfTwoCheckedUInt32UnsignedLong(blockSize, destinationBytesPerRow)
        let blockHeight = WebGPU.Metal.Texture.texelBlockHeight(aspectSpecificFormat)
        guard blockHeight != 0 else {
            return
        }
        if textureDimension == WebGPU.TextureDimension._3d && copySize.depthOrArrayLayers <= 1 && copySize.height <= blockHeight {
            destinationBytesPerRow = 0
        }

        var rowsPerImage = Optional(fromCxx: destination.layout.rowsPerImage) ?? UInt32(WGPU_COPY_STRIDE_UNDEFINED)
        if rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED {
            rowsPerImage = heightForMetal != 0 ? heightForMetal : 1
        }
        var destinationBytesPerImage = UInt(rowsPerImage)
        (destinationBytesPerImage, didOverflow) = destinationBytesPerImage.multipliedReportingOverflow(by: destinationBytesPerRow)
        guard !didOverflow else {
            return
        }

        // FIXME (rdar://195604092): Read value() as UInt32; Swift 6.4 miscompiles value<UInt>() here on arm64_32.
        let maxDestinationBytesPerRow =
            textureDimension == WebGPU.TextureDimension._3d ? (2048 * UInt(blockSize.value() as UInt32)) : destinationBytesPerRow
        if destinationBytesPerRow > maxDestinationBytesPerRow {
            // Each copy below is one row of blocks.
            var rowCopySize = copySize
            rowCopySize.height = blockHeight
            rowCopySize.depthOrArrayLayers = 1
            for z in 0..<copySize.depthOrArrayLayers {
                var zPlusOriginZ = z
                (zPlusOriginZ, didOverflow) = zPlusOriginZ.addingReportingOverflow(source.origin.z)
                guard !didOverflow else {
                    return
                }
                var zTimesDestinationBytesPerImage = z
                guard destinationBytesPerImage <= UInt32.max else {
                    return
                }
                (zTimesDestinationBytesPerImage, didOverflow) = zTimesDestinationBytesPerImage.multipliedReportingOverflow(
                    by: UInt32(destinationBytesPerImage)
                )
                guard !didOverflow else {
                    return
                }
                for y in stride(from: 0, to: copySize.height, by: Int(blockHeight)) {
                    var yPlusOriginY = source.origin.y
                    (yPlusOriginY, didOverflow) = yPlusOriginY.addingReportingOverflow(y)
                    guard !didOverflow else {
                        return
                    }
                    var blockRowTimesDestinationBytesPerRow = y / blockHeight
                    guard destinationBytesPerRow <= UInt32.max else {
                        return
                    }
                    (blockRowTimesDestinationBytesPerRow, didOverflow) = blockRowTimesDestinationBytesPerRow.multipliedReportingOverflow(
                        by: UInt32(destinationBytesPerRow)
                    )
                    guard !didOverflow else {
                        return
                    }
                    var newSource = source
                    newSource.origin.y = yPlusOriginY
                    newSource.origin.z = zPlusOriginZ
                    var tripleSum = UInt64(destination.layout.offset)
                    (tripleSum, didOverflow) = tripleSum.addingReportingOverflow(UInt64(zTimesDestinationBytesPerImage))
                    guard !didOverflow else {
                        return
                    }
                    (tripleSum, didOverflow) = tripleSum.addingReportingOverflow(UInt64(blockRowTimesDestinationBytesPerRow))
                    guard !didOverflow else {
                        return
                    }
                    // The rows are copied one at a time, so the layout has no strides.
                    var newDestination = destination
                    newDestination.layout = WebGPU.TexelCopyBufferLayout()
                    newDestination.layout.offset = tripleSum
                    self.copyTextureToBuffer(
                        source: newSource,
                        destination: newDestination,
                        copySize: rowCopySize
                    )
                }
            }
            return
        }

        guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
            return
        }

        for layer in 0..<copySize.depthOrArrayLayers {
            var originZPlusLayer = UInt(source.origin.z)
            (originZPlusLayer, didOverflow) = originZPlusLayer.addingReportingOverflow(UInt(layer))
            guard !didOverflow else {
                return
            }
            let sourceSlice = sourceTexture.dimension() == WebGPU.TextureDimension._3d ? 0 : originZPlusLayer
            if !sourceTexture.previouslyCleared(source.mipLevel, UInt32(sourceSlice)) {
                clearTextureIfNeeded(destination: source, slice: sourceSlice)
            }
        }

        guard
            Self.hasValidDimensions(
                dimension: sourceTexture.dimension(),
                width: UInt(widthForMetal),
                height: UInt(heightForMetal),
                depth: UInt(depthForMetal)
            )
        else {
            return
        }

        guard destinationBuffer.length >= WebGPU.Metal.Texture.bytesPerRow(aspectSpecificFormat, widthForMetal, sourceTexture.sampleCount())
        else {
            return
        }

        switch sourceTexture.dimension() {
        case WebGPU.TextureDimension._1d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
            // "When you copy to a 1D texture, height and depth must be 1."
            let sourceSize = MTLSize(width: Int(widthForMetal), height: 1, depth: 1)
            let sourceOrigin = MTLOrigin(x: Int(source.origin.x), y: 0, z: 0)
            for layer in 0..<copySize.depthOrArrayLayers {
                var layerTimesDestinationBytesPerImage = UInt(layer)
                (layerTimesDestinationBytesPerImage, didOverflow) = layerTimesDestinationBytesPerImage.multipliedReportingOverflow(
                    by: destinationBytesPerImage
                )
                guard !didOverflow else {
                    return
                }
                var destinationOffset = UInt(destination.layout.offset)
                (destinationOffset, didOverflow) = destinationOffset.addingReportingOverflow(layerTimesDestinationBytesPerImage)
                guard !didOverflow else {
                    return
                }
                var sourceSlice = UInt(source.origin.z)
                (sourceSlice, didOverflow) = sourceSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                var widthTimesBlockSize = UInt(widthForMetal)
                // FIXME (rdar://195604092): Read value() as UInt32; Swift 6.4 miscompiles value<UInt>() here on arm64_32.
                (widthTimesBlockSize, didOverflow) = widthTimesBlockSize.multipliedReportingOverflow(by: UInt(blockSize.value() as UInt32))
                guard !didOverflow else {
                    return
                }
                var sum = UInt(destinationOffset)
                (sum, didOverflow) = sum.addingReportingOverflow(UInt(widthTimesBlockSize))
                guard !didOverflow else {
                    return
                }
                if sum > destinationBuffer.length {
                    continue
                }
                blitCommandEncoder
                    .copy(
                        from: sourceTexture.texture(),
                        sourceSlice: Int(sourceSlice),
                        sourceLevel: Int(source.mipLevel),
                        sourceOrigin: sourceOrigin,
                        sourceSize: sourceSize,
                        to: destinationBuffer,
                        destinationOffset: Int(destinationOffset),
                        destinationBytesPerRow: Int(destinationBytesPerRow),
                        destinationBytesPerImage: Int(destinationBytesPerImage),
                        options: options
                    )
            }
        case WebGPU.TextureDimension._2d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
            // "When you copy to a 2D texture, depth must be 1."
            let sourceSize = MTLSizeMake(Int(widthForMetal), Int(heightForMetal), 1)
            let sourceOrigin = MTLOriginMake(Int(source.origin.x), Int(source.origin.y), 0)
            for layer in 0..<copySize.depthOrArrayLayers {
                var layerTimesBytesPerImage = UInt(layer)
                (layerTimesBytesPerImage, didOverflow) = layerTimesBytesPerImage.multipliedReportingOverflow(by: destinationBytesPerImage)
                guard !didOverflow else {
                    return
                }
                var destinationOffset = UInt(destination.layout.offset)
                (destinationOffset, didOverflow) = destinationOffset.addingReportingOverflow(layerTimesBytesPerImage)
                guard !didOverflow else {
                    return
                }
                var sourceSlice = UInt(source.origin.z)
                (sourceSlice, didOverflow) = sourceSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                blitCommandEncoder.copy(
                    from: sourceTexture.texture(),
                    sourceSlice: Int(sourceSlice),
                    sourceLevel: Int(source.mipLevel),
                    sourceOrigin: sourceOrigin,
                    sourceSize: sourceSize,
                    to: destinationBuffer,
                    destinationOffset: Int(destinationOffset),
                    destinationBytesPerRow: Int(destinationBytesPerRow),
                    destinationBytesPerImage: Int(destinationBytesPerImage),
                    options: options
                )
            }
        case WebGPU.TextureDimension._3d:
            let sourceSize = MTLSize(width: Int(widthForMetal), height: Int(heightForMetal), depth: Int(depthForMetal))
            let sourceOrigin = MTLOrigin(x: Int(source.origin.x), y: Int(source.origin.y), z: Int(source.origin.z))
            let destinationOffset = UInt(destination.layout.offset)
            blitCommandEncoder
                .copy(
                    from: sourceTexture.texture(),
                    sourceSlice: 0,
                    sourceLevel: Int(source.mipLevel),
                    sourceOrigin: sourceOrigin,
                    sourceSize: sourceSize,
                    to: destinationBuffer,
                    destinationOffset: Int(destinationOffset),
                    destinationBytesPerRow: Int(destinationBytesPerRow),
                    destinationBytesPerImage: Int(destinationBytesPerImage),
                    options: options,
                )
        default:
            return
        }
    }

    func copyBufferToTexture(source: WebGPU.TexelCopyBufferInfo, destination: WebGPU.TexelCopyTextureInfo, copySize: WebGPU.Extent3D) {
        guard prepareTheEncoderState() else {
            generateInvalidEncoderStateError()
            return
        }
        let destinationTexture = WebGPU.Metal.metal(destination.texture)

        if let error = errorValidatingCopyBufferToTexture(source: source, destination: destination, copySize: copySize) {
            makeInvalid(error)
            return
        }
        let apiBuffer = WebGPU.Metal.metal(source.buffer)
        apiBuffer.setCommandEncoder(self, false)
        destinationTexture.setCommandEncoder(self)

        guard
            copySize.width != 0 || copySize.height != 0 || copySize.depthOrArrayLayers != 0,
            !apiBuffer.isDestroyed(),
            !destinationTexture.isDestroyed()
        else {
            return
        }

        guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
            return
        }
        var sourceBytesPerRow = UInt(Optional(fromCxx: source.layout.bytesPerRow) ?? UInt32(WGPU_COPY_STRIDE_UNDEFINED))
        guard let sourceBuffer = apiBuffer.buffer() else {
            return
        }
        if sourceBytesPerRow == WGPU_COPY_STRIDE_UNDEFINED {
            sourceBytesPerRow = UInt(sourceBuffer.length)
        }
        guard
            let aspectSpecificFormat = Optional(
                fromCxx: WebGPU.Metal.Texture.aspectSpecificFormat(destinationTexture.format(), destination.aspect)
            )
        else {
            return
        }
        let blockSize = WebGPU.Metal.Texture.texelBlockSize(aspectSpecificFormat)
        // Interesting that swift imports this.. becase I think it knows how to manage WebGPU.Metal.Device
        // It will not import raw pointers it does not know how to manage.
        let device = m_device.ptr()
        switch destinationTexture.dimension() {
        case WebGPU.TextureDimension._1d:
            if !blockSize.hasOverflowed() {
                // swift cannot infer .value()'s type
                let blockSizeValue: UInt32 = blockSize.value()
                let (result, didOverflow) = blockSizeValue.multipliedReportingOverflow(by: device.limitsCopy().maxTextureDimension1D)
                if !didOverflow {
                    sourceBytesPerRow = min(sourceBytesPerRow, UInt(result))
                }
            }
        case WebGPU.TextureDimension._2d, WebGPU.TextureDimension._3d:
            if !blockSize.hasOverflowed() {
                // swift cannot infer .value()'s type
                let blockSizeValue: UInt32 = blockSize.value()
                let (result, didOverflow) = blockSizeValue.multipliedReportingOverflow(by: device.limitsCopy().maxTextureDimension2D)
                if !didOverflow {
                    sourceBytesPerRow = min(sourceBytesPerRow, UInt(result))
                }
            }
        default:
            break
        }

        var options: MTLBlitOption = []
        switch destination.aspect {
        case WebGPU.TextureAspect.StencilOnly:
            options = .stencilFromDepthStencil
        case WebGPU.TextureAspect.DepthOnly:
            options = .depthFromDepthStencil
        case WebGPU.TextureAspect.All:
            break
        default:
            return
        }
        let logicalSize = WebGPU.Metal.metal(destination.texture).logicalMiplevelSpecificTextureExtent(destination.mipLevel)
        let widthForMetal = logicalSize.width < destination.origin.x ? 0 : min(copySize.width, logicalSize.width - destination.origin.x)
        let heightForMetal = logicalSize.height < destination.origin.y ? 0 : min(copySize.height, logicalSize.height - destination.origin.y)
        let depthForMetal =
            logicalSize.depthOrArrayLayers < destination.origin.z
            ? 0 : min(copySize.depthOrArrayLayers, logicalSize.depthOrArrayLayers - destination.origin.z)
        var rowsPerImage = Optional(fromCxx: source.layout.rowsPerImage) ?? UInt32(WGPU_COPY_STRIDE_UNDEFINED)
        if rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED {
            rowsPerImage = heightForMetal != 0 ? heightForMetal : 1
        }
        var sourceBytesPerImage: UInt
        var didOverflow: Bool
        (sourceBytesPerImage, didOverflow) = UInt(rowsPerImage).multipliedReportingOverflow(by: sourceBytesPerRow)
        guard !didOverflow else {
            return
        }
        guard let mtlDestinationTexture = destinationTexture.texture() else {
            fatalError("mtlDestinationTexture is nil")
        }
        let textureDimension = destinationTexture.dimension()

        let sliceCount = textureDimension == WebGPU.TextureDimension._3d ? 1 : copySize.depthOrArrayLayers
        for layer in 0..<sliceCount {
            var originPlusLayer = destination.origin.z
            (originPlusLayer, didOverflow) = originPlusLayer.addingReportingOverflow(layer)
            if didOverflow {
                return
            }
            let destinationSlice = destinationTexture.dimension() == WebGPU.TextureDimension._3d ? 0 : originPlusLayer

            precondition(mtlDestinationTexture.parent == nil, "mtlDestinationTexture.parentTexture is not nil")

            if WebGPU.Metal.Queue.writeWillCompletelyClear(
                textureDimension,
                widthForMetal,
                logicalSize.width,
                heightForMetal,
                logicalSize.height,
                depthForMetal,
                logicalSize.depthOrArrayLayers
            ) {
                destinationTexture.setProvisionallyCleared(destination.mipLevel, destinationSlice, self)
            } else {
                clearTextureIfNeeded(destination: destination, slice: UInt(destinationSlice))
            }
        }
        // FIXME (rdar://195604092): Read value() as UInt32; Swift 6.4 miscompiles value<UInt>() here on arm64_32.
        let maxSourceBytesPerRow =
            textureDimension == WebGPU.TextureDimension._3d ? (2048 * UInt(blockSize.value() as UInt32)) : sourceBytesPerRow
        let blockHeight = WebGPU.Metal.Texture.texelBlockHeight(aspectSpecificFormat)
        guard blockHeight != 0 else {
            return
        }
        if textureDimension == WebGPU.TextureDimension._3d && copySize.depthOrArrayLayers <= 1 && copySize.height <= blockHeight {
            sourceBytesPerRow = 0
        }
        if sourceBytesPerRow > maxSourceBytesPerRow {
            // Each copy below is one row of blocks.
            var rowCopySize = copySize
            rowCopySize.height = blockHeight
            rowCopySize.depthOrArrayLayers = 1
            for z in 0..<copySize.depthOrArrayLayers {
                var destinationOriginPlusZ = destination.origin.z
                (destinationOriginPlusZ, didOverflow) = destinationOriginPlusZ.addingReportingOverflow(z)
                guard !didOverflow else {
                    return
                }
                var zTimesSourceBytesPerImage = z
                guard let sourceBytesPerImageU32 = UInt32(exactly: sourceBytesPerImage) else {
                    return
                }
                (zTimesSourceBytesPerImage, didOverflow) = zTimesSourceBytesPerImage.multipliedReportingOverflow(by: sourceBytesPerImageU32)
                guard !didOverflow else {
                    return
                }
                guard let sourceBytesPerRowU32 = UInt32(exactly: sourceBytesPerRow) else {
                    return
                }
                for y in stride(from: 0, to: copySize.height, by: Int(blockHeight)) {
                    var blockRowTimesSourceBytesPerRow = y / blockHeight
                    (blockRowTimesSourceBytesPerRow, didOverflow) = blockRowTimesSourceBytesPerRow.multipliedReportingOverflow(
                        by: sourceBytesPerRowU32
                    )
                    guard !didOverflow else {
                        return
                    }
                    var tripleSum = UInt64(zTimesSourceBytesPerImage)
                    (tripleSum, didOverflow) = tripleSum.addingReportingOverflow(UInt64(blockRowTimesSourceBytesPerRow))
                    guard !didOverflow else {
                        return
                    }
                    (tripleSum, didOverflow) = tripleSum.addingReportingOverflow(UInt64(source.layout.offset))
                    guard !didOverflow else {
                        return
                    }
                    // The rows are copied one at a time, so the layout has no strides.
                    var newSource = source
                    newSource.layout = WebGPU.TexelCopyBufferLayout()
                    newSource.layout.offset = tripleSum
                    var destinationOriginPlusY = y
                    (destinationOriginPlusY, didOverflow) = destinationOriginPlusY.addingReportingOverflow(destination.origin.y)
                    guard !didOverflow else {
                        return
                    }
                    var newDestination = destination
                    newDestination.origin.y = destinationOriginPlusY
                    newDestination.origin.z = destinationOriginPlusZ
                    copyBufferToTexture(
                        source: newSource,
                        destination: newDestination,
                        copySize: rowCopySize,
                    )
                }
            }
            return
        }

        guard sourceBuffer.length >= WebGPU.Metal.Texture.bytesPerRow(aspectSpecificFormat, widthForMetal, destinationTexture.sampleCount())
        else {
            return
        }

        switch destinationTexture.dimension() {
        case WebGPU.TextureDimension._1d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400771-copyfrombuffer?language=objc
            // "When you copy to a 1D texture, height and depth must be 1."
            let sourceSize = MTLSize(width: Int(widthForMetal), height: 1, depth: 1)
            guard widthForMetal != 0 else {
                return
            }

            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: 0, z: 0)
            var widthTimesBlockSize = widthForMetal
            (widthTimesBlockSize, didOverflow) = widthTimesBlockSize.multipliedReportingOverflow(by: blockSize.value())
            guard !didOverflow else {
                return
            }
            sourceBytesPerRow = min(sourceBytesPerRow, UInt(widthTimesBlockSize))
            for layer in 0..<copySize.depthOrArrayLayers {
                var layerTimesSourceBytesPerImage = UInt(layer)
                (layerTimesSourceBytesPerImage, didOverflow) = layerTimesSourceBytesPerImage.multipliedReportingOverflow(
                    by: sourceBytesPerImage
                )
                guard !didOverflow else {
                    return
                }

                var sourceOffset = UInt(source.layout.offset)
                (sourceOffset, didOverflow) = sourceOffset.addingReportingOverflow(layerTimesSourceBytesPerImage)
                guard !didOverflow else {
                    return
                }
                var destinationSlice = UInt(destination.origin.z)
                (destinationSlice, didOverflow) = destinationSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                var sourceOffsetPlusSourceBytesPerRow = sourceOffset
                (sourceOffsetPlusSourceBytesPerRow, didOverflow) = sourceOffsetPlusSourceBytesPerRow.addingReportingOverflow(
                    sourceBytesPerRow
                )
                guard !didOverflow else {
                    return
                }
                if sourceOffsetPlusSourceBytesPerRow > sourceBuffer.length {
                    continue
                }

                blitCommandEncoder
                    .copy(
                        from: sourceBuffer,
                        sourceOffset: Int(sourceOffset),
                        sourceBytesPerRow: Int(sourceBytesPerRow),
                        sourceBytesPerImage: Int(sourceBytesPerImage),
                        sourceSize: sourceSize,
                        to: mtlDestinationTexture,
                        destinationSlice: Int(destinationSlice),
                        destinationLevel: Int(destination.mipLevel),
                        destinationOrigin: destinationOrigin,
                        options: options
                    )
            }
        case WebGPU.TextureDimension._2d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400771-copyfrombuffer?language=objc
            // "When you copy to a 2D texture, depth must be 1."
            let sourceSize = MTLSize(width: Int(widthForMetal), height: Int(heightForMetal), depth: 1)
            guard widthForMetal != 0 && heightForMetal != 0 else {
                return
            }

            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: Int(destination.origin.y), z: 0)
            for layer in 0..<copySize.depthOrArrayLayers {
                var layerTimesSourceBytesPerImage = UInt(layer)
                (layerTimesSourceBytesPerImage, didOverflow) = layerTimesSourceBytesPerImage.multipliedReportingOverflow(
                    by: sourceBytesPerImage
                )
                guard !didOverflow else {
                    return
                }
                var sourceOffset = UInt(source.layout.offset)
                (sourceOffset, didOverflow) = sourceOffset.addingReportingOverflow(layerTimesSourceBytesPerImage)
                guard !didOverflow else {
                    return
                }
                var destinationSlice = UInt(destination.origin.z)
                (destinationSlice, didOverflow) = destinationSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }

                blitCommandEncoder
                    .copy(
                        from: sourceBuffer,
                        sourceOffset: Int(sourceOffset),
                        sourceBytesPerRow: Int(sourceBytesPerRow),
                        sourceBytesPerImage: Int(sourceBytesPerImage),
                        sourceSize: sourceSize,
                        to: mtlDestinationTexture,
                        destinationSlice: Int(destinationSlice),
                        destinationLevel: Int(destination.mipLevel),
                        destinationOrigin: destinationOrigin,
                        options: options
                    )
            }

        case WebGPU.TextureDimension._3d:
            let sourceSize = MTLSize(width: Int(widthForMetal), height: Int(heightForMetal), depth: Int(depthForMetal))
            guard widthForMetal != 0 && heightForMetal != 0 && depthForMetal != 0 else {
                return
            }

            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: Int(destination.origin.y), z: Int(destination.origin.z))
            let sourceOffset = UInt(source.layout.offset)

            blitCommandEncoder.copy(
                from: sourceBuffer,
                sourceOffset: Int(sourceOffset),
                sourceBytesPerRow: Int(sourceBytesPerRow),
                sourceBytesPerImage: Int(sourceBytesPerImage),
                sourceSize: sourceSize,
                to: mtlDestinationTexture,
                destinationSlice: 0,
                destinationLevel: Int(destination.mipLevel),
                destinationOrigin: destinationOrigin,
                options: options
            )
        default:
            assertionFailure()
            return
        }
    }

    func clearBuffer(buffer: WebGPU.Metal.Buffer, offset: UInt64, size: inout UInt64) {
        guard self.prepareTheEncoderState() else {
            self.generateInvalidEncoderStateError()
            return
        }
        if size == .max {
            let initialSize = buffer.initialSize()
            let (subtractionResult, didOverflow) = initialSize.subtractingReportingOverflow(offset)
            if didOverflow {
                self.m_device.ptr().generateAValidationError("CommandEncoder::clearBuffer(): offset > buffer.size")
                return
            }
            size = subtractionResult
        }

        if !self.validateClearBuffer(buffer, offset, size) {
            self.makeInvalid("GPUCommandEncoder.clearBuffer validation failed")
            return
        }
        // FIXME: rdar://138042799 need to pass in the default argument.
        buffer.setCommandEncoder(self, false)
        buffer.indirectBufferInvalidated(self)
        guard let offsetInt = Int(exactly: offset), let sizeInt = Int(exactly: size) else {
            return
        }
        let range = offsetInt..<(offsetInt + sizeInt)
        if buffer.isDestroyed() || sizeInt == 0 || range.upperBound > buffer.buffer().length {
            return
        }
        guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
            return
        }
        #if WTF_PLATFORM_WATCHOS
        // FIXME (rdar://195591422): watchOS has no Metal Swift overlay, so call the NSRange method that the overlay wraps.
        blitCommandEncoder.__fill(buffer.buffer(), range: NSRange(range), value: 0)
        #else
        blitCommandEncoder.fill(buffer: buffer.buffer(), range: range, value: 0)
        #endif
    }

    func resolveQuerySet(
        _ querySet: WebGPU.Metal.QuerySet,
        firstQuery: UInt32,
        queryCount: UInt32,
        destination: WebGPU.Metal.Buffer,
        destinationOffset: UInt64
    ) -> Bool {
        guard self.prepareTheEncoderState() else {
            self.generateInvalidEncoderStateError()
            return false
        }

        let isValid = validateResolveQuerySet(
            querySet: querySet,
            firstQuery: firstQuery,
            queryCount: queryCount,
            destination: destination,
            destinationOffset: destinationOffset
        )

        guard
            isValid,
            CxxBridging.isValidToUseWithQuerySetCommandEncoder(querySet, self),
            CxxBridging.isValidToUseWithBufferCommandEncoder(destination, self)
        else {
            makeInvalid("GPUCommandEncoder.resolveQuerySet validation failed")
            return false
        }

        querySet.setCommandEncoder(self)
        // FIXME: rdar://138042799 need to pass in the default argument.
        destination.setCommandEncoder(self, false)
        destination.indirectBufferInvalidated(self)

        if querySet.isDestroyed() || destination.isDestroyed() || queryCount == 0 {
            return false
        }

        if Optional(fromCxx: querySet.type()) == WebGPU.QueryType.Occlusion {
            guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
                return false
            }
            guard
                let sourceOffset = Int(exactly: 8 * firstQuery),
                let destinationOffsetChecked = Int(exactly: destinationOffset),
                let size = Int(exactly: 8 * queryCount)
            else {
                return false
            }
            blitCommandEncoder.copy(
                from: querySet.visibilityBuffer(),
                sourceOffset: sourceOffset,
                to: destination.buffer(),
                destinationOffset: destinationOffsetChecked,
                size: size
            )
            return true
        }

        if Optional(fromCxx: querySet.type()) == WebGPU.QueryType.Timestamp {
            let counterSampleBuffer = querySet.counterSampleBufferWithOffset()
            if let buffer = counterSampleBuffer.buffer {
                // FIXME: https://bugs.webkit.org/show_bug.cgi?id=283385 - https://bugs.webkit.org/show_bug.cgi?id=283088 should be reverted when the blocking issue is resolved
                finalizeBlitCommandEncoder()
                let workaround = m_device.ptr().resolveTimestampsSharedEvent()
                // The signal value does not matter, the event alone prevents reordering.
                m_commandBuffer?.encodeSignalEvent(workaround, value: 1)
                m_commandBuffer?.encodeWaitForEvent(workaround, value: 1)
                guard ensureBlitCommandEncoder() != nil else {
                    return false
                }

                let counterRange = Int(firstQuery + counterSampleBuffer.offset)..<Int(firstQuery + counterSampleBuffer.offset + queryCount)
                #if WTF_PLATFORM_WATCHOS
                // FIXME (rdar://195591422): watchOS has no Metal Swift overlay, so call the NSRange method that the overlay wraps.
                m_blitCommandEncoder?
                    .__resolveCounters(
                        buffer,
                        in: NSRange(counterRange),
                        destinationBuffer: destination.buffer(),
                        destinationOffset: Int(destinationOffset)
                    )
                #else
                m_blitCommandEncoder?
                    .resolveCounters(
                        buffer,
                        range: counterRange,
                        destinationBuffer: destination.buffer(),
                        destinationOffset: Int(destinationOffset)
                    )
                #endif
                return true
            }

            guard
                let timestampBuffer = querySet.visibilityBuffer(),
                let blitCommandEncoder = ensureBlitCommandEncoder(),
                let sourceOffset = Int(exactly: 8 * firstQuery),
                let destinationOffsetChecked = Int(exactly: destinationOffset),
                let size = Int(exactly: 8 * queryCount)
            else {
                return false
            }
            blitCommandEncoder.copy(
                from: timestampBuffer,
                sourceOffset: sourceOffset,
                to: destination.buffer(),
                destinationOffset: destinationOffsetChecked,
                size: size
            )
            return true
        }

        return false
    }

    func validateResolveQuerySet(
        querySet: WebGPU.Metal.QuerySet,
        firstQuery: UInt32,
        queryCount: UInt32,
        destination: WebGPU.Metal.Buffer,
        destinationOffset: UInt64
    ) -> Bool {
        if !querySet.isDestroyed() && !querySet.isValid() {
            return false
        }
        if !destination.isDestroyed() && !destination.isValid() {
            return false
        }
        if !destination.usage().contains(WebGPU.BufferUsage.QueryResolve) {
            return false
        }

        if firstQuery >= querySet.count() {
            return false
        }

        let (countEnd, didOverflow) = firstQuery.addingReportingOverflow(queryCount)
        if didOverflow || countEnd > querySet.count() {
            return false
        }

        if (destinationOffset % 256) != 0 {
            return false
        }

        let (queryCountTimes8, didOverflowMul) = UInt64(queryCount).multipliedReportingOverflow(by: 8)
        if didOverflowMul {
            return false
        }

        let (countTimes8PlusOffset, didOverflowSum) = destinationOffset.addingReportingOverflow(UInt64(queryCountTimes8))
        if didOverflowSum || countTimes8PlusOffset > destination.initialSize() {
            return false
        }

        return true
    }

    func copyTextureToTexture(source: WebGPU.TexelCopyTextureInfo, destination: WebGPU.TexelCopyTextureInfo, copySize: WebGPU.Extent3D) {
        // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copytexturetotexture

        guard self.prepareTheEncoderState() else {
            self.generateInvalidEncoderStateError()
            return
        }
        if let error = self.errorValidatingCopyTextureToTexture(source: source, destination: destination, copySize: copySize) {
            self.makeInvalid(error)
            return
        }

        let sourceTexture = WebGPU.Metal.metal(source.texture)
        let destinationTexture = WebGPU.Metal.metal(destination.texture)
        sourceTexture.setCommandEncoder(self)
        destinationTexture.setCommandEncoder(self)

        guard !sourceTexture.isDestroyed(), !destinationTexture.isDestroyed() else {
            return
        }

        guard let blitCommandEncoder = ensureBlitCommandEncoder() else {
            return
        }

        let destinationTextureDimension = destinationTexture.dimension()
        let sliceCount = destinationTextureDimension == WebGPU.TextureDimension._3d ? 1 : copySize.depthOrArrayLayers
        let destinationLogicalSize = destinationTexture.logicalMiplevelSpecificTextureExtent(destination.mipLevel)
        var didOverflow: Bool
        for layer in 0..<sliceCount {
            var sourceOriginPlusLayer = UInt(source.origin.z)
            (sourceOriginPlusLayer, didOverflow) = sourceOriginPlusLayer.addingReportingOverflow(UInt(layer))
            guard !didOverflow else {
                return
            }
            let sourceSlice = sourceTexture.dimension() == WebGPU.TextureDimension._3d ? 0 : sourceOriginPlusLayer
            self.clearTextureIfNeeded(destination: source, slice: sourceSlice)
            var destinationOriginPlusLayer = UInt(destination.origin.z)
            (destinationOriginPlusLayer, didOverflow) = destinationOriginPlusLayer.addingReportingOverflow(UInt(layer))
            guard !didOverflow else {
                return
            }
            let destinationSlice: UInt = destinationTexture.dimension() == WebGPU.TextureDimension._3d ? 0 : destinationOriginPlusLayer
            if WebGPU.Metal.Queue.writeWillCompletelyClear(
                destinationTextureDimension,
                copySize.width,
                destinationLogicalSize.width,
                copySize.height,
                destinationLogicalSize.height,
                copySize.depthOrArrayLayers,
                destinationLogicalSize.depthOrArrayLayers
            ) {
                guard let destinationSliceUInt32 = UInt32(exactly: destinationSlice) else {
                    return
                }
                destinationTexture.setProvisionallyCleared(destination.mipLevel, destinationSliceUInt32, self)
            } else {
                self.clearTextureIfNeeded(destination: destination, slice: destinationSlice)
            }
        }
        guard
            let mtlDestinationTexture = destinationTexture.texture(),
            let mtlSourceTexture = WebGPU.Metal.metal(source.texture).texture()
        else {
            return
        }

        // FIXME(PERFORMANCE): Is it actually faster to use the -[MTLBlitCommandEncoder copyFromTexture:...toTexture:...levelCount:]
        // variant, where possible, rather than calling the other variant in a loop?
        switch sourceTexture.dimension() {
        case WebGPU.TextureDimension._1d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
            // "When you copy to a 1D texture, height and depth must be 1."
            let sourceSize = MTLSize(width: Int(copySize.width), height: 1, depth: 1)
            guard sourceSize.width != 0 else {
                return
            }

            let sourceOrigin = MTLOrigin(x: Int(source.origin.x), y: 0, z: 0)
            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: 0, z: 0)
            for layer in 0..<copySize.depthOrArrayLayers {
                var sourceSlice = UInt(source.origin.z)
                (sourceSlice, didOverflow) = sourceSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                var destinationSlice = UInt(destination.origin.z)
                (destinationSlice, didOverflow) = destinationSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                if destinationSlice >= mtlDestinationTexture.arrayLength || sourceSlice >= mtlSourceTexture.arrayLength {
                    continue
                }
                blitCommandEncoder.copy(
                    from: mtlSourceTexture,
                    sourceSlice: Int(sourceSlice),
                    sourceLevel: Int(source.mipLevel),
                    sourceOrigin: sourceOrigin,
                    sourceSize: sourceSize,
                    to: mtlDestinationTexture,
                    destinationSlice: Int(destinationSlice),
                    destinationLevel: Int(destination.mipLevel),
                    destinationOrigin: destinationOrigin
                )
            }
        case WebGPU.TextureDimension._2d:
            // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
            // "When you copy to a 2D texture, depth must be 1."
            let sourceSize = MTLSize(width: Int(copySize.width), height: Int(copySize.height), depth: 1)
            guard sourceSize.width != 0, sourceSize.height != 0 else {
                return
            }

            let sourceOrigin = MTLOrigin(x: Int(source.origin.x), y: Int(source.origin.y), z: 0)
            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: Int(destination.origin.y), z: 0)

            for layer in 0..<copySize.depthOrArrayLayers {
                var sourceSlice = UInt(source.origin.z)
                (sourceSlice, didOverflow) = sourceSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                var destinationSlice = UInt(destination.origin.z)
                (destinationSlice, didOverflow) = destinationSlice.addingReportingOverflow(UInt(layer))
                guard !didOverflow else {
                    return
                }
                if destinationSlice >= mtlDestinationTexture.arrayLength || sourceSlice >= mtlSourceTexture.arrayLength {
                    continue
                }
                blitCommandEncoder.copy(
                    from: mtlSourceTexture,
                    sourceSlice: Int(sourceSlice),
                    sourceLevel: Int(source.mipLevel),
                    sourceOrigin: sourceOrigin,
                    sourceSize: (sourceSize),
                    to: mtlDestinationTexture,
                    destinationSlice: Int(destinationSlice),
                    destinationLevel: Int(destination.mipLevel),
                    destinationOrigin: destinationOrigin
                )
            }
        case WebGPU.TextureDimension._3d:
            let sourceSize = MTLSize(width: Int(copySize.width), height: Int(copySize.height), depth: Int(copySize.depthOrArrayLayers))
            guard sourceSize.width != 0, sourceSize.height != 0, sourceSize.depth != 0 else {
                return
            }
            var originPlusSourceSize = UInt32(destination.origin.z)
            guard let sourceSizeDepthUInt32 = UInt32(exactly: sourceSize.depth) else {
                return
            }
            (originPlusSourceSize, didOverflow) = originPlusSourceSize.addingReportingOverflow(sourceSizeDepthUInt32)
            guard !didOverflow else {
                return
            }
            guard let mtlDestinationTextureDepthUInt32 = UInt32(exactly: mtlDestinationTexture.depth) else {
                return
            }
            guard originPlusSourceSize <= min(destinationLogicalSize.depthOrArrayLayers, mtlDestinationTextureDepthUInt32) else {
                makeInvalid(
                    "GPUCommandEncoder.copyTextureToTexture: destination.origin.z + sourceSize.depth > destinationLogicalSize.depthOrArrayLayers"
                )
                return
            }

            let sourceOrigin = MTLOrigin(x: Int(source.origin.x), y: Int(source.origin.y), z: Int(source.origin.z))
            let destinationOrigin = MTLOrigin(x: Int(destination.origin.x), y: Int(destination.origin.y), z: Int(destination.origin.z))
            blitCommandEncoder.copy(
                from: mtlSourceTexture,
                sourceSlice: 0,
                sourceLevel: Int(source.mipLevel),
                sourceOrigin: sourceOrigin,
                sourceSize: (sourceSize),
                to: mtlDestinationTexture,
                destinationSlice: 0,
                destinationLevel: Int(destination.mipLevel),
                destinationOrigin: destinationOrigin
            )
        default:
            assertionFailure()
            return
        }
    }

    func beginComputePass(descriptor: WebGPU.ComputePassDescriptor) -> CxxBridging.RefComputePassEncoder {
        let optionalTimestampWrites = Optional(fromCxx: descriptor.timestampWrites)

        guard prepareTheEncoderState() else {
            self.generateInvalidEncoderStateError()
            // https://gpuweb.github.io/gpuweb/#dom-gpucomputepassencoder-end
            // A pass begun while the command encoder was already locked by another pass never took
            // the encoder over. Ending it is a validation error the page can catch, not a no-op.
            return WebGPU.Metal.ComputePassEncoder.createInvalidWithEncoderStateNotOpen(self, m_device.ptr(), "encoder state is invalid")
        }

        if let error = self.errorValidatingComputePassDescriptor(descriptor: descriptor) {
            return WebGPU.Metal.ComputePassEncoder.createInvalid(self, m_device.ptr(), String(error))
        }

        // FIXME: Use accessor functions instead of member variables directly.
        // swift-format-ignore: AlwaysUseLowerCamelCase
        if let m_commandBuffer, m_commandBuffer.status.rawValue >= MTLCommandBufferStatus.enqueued.rawValue {
            return WebGPU.Metal.ComputePassEncoder.createInvalid(self, m_device.ptr(), "command buffer has already been committed")
        }

        self.finalizeBlitCommandEncoder()

        guard m_device.ptr().isValid() else {
            return WebGPU.Metal.ComputePassEncoder.createInvalid(
                self,
                m_device.ptr(),
                "GPUDevice was invalid, this will be an error submitting the command buffer"
            )
        }
        let computePassDescriptor = MTLComputePassDescriptor()
        computePassDescriptor.dispatchType = .serial
        var counterSampleBuffer = WebGPU.Metal.QuerySet.CounterSampleBuffer()
        if let timestampWrites = optionalTimestampWrites {
            let timestampsWrites = WebGPU.Metal.metal(timestampWrites.querySet)
            counterSampleBuffer = timestampsWrites.counterSampleBufferWithOffset()
            timestampsWrites.setCommandEncoder(self)
        }

        if m_device.ptr().enableEncoderTimestamps() || counterSampleBuffer.buffer != nil {
            computePassDescriptor.sampleBufferAttachments[0].sampleBuffer =
                counterSampleBuffer.buffer ?? m_device.ptr().timestampsBuffer(m_commandBuffer, 2)

            if let timestampWrites = optionalTimestampWrites {
                computePassDescriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = timestampWriteIndex(
                    writeIndex: writeIndex(timestampWrites, beginning: true),
                    defaultValue: MTLCounterDontSample,
                    offset: counterSampleBuffer.offset
                )

                computePassDescriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = timestampWriteIndex(
                    writeIndex: writeIndex(timestampWrites, beginning: false),
                    defaultValue: MTLCounterDontSample,
                    offset: counterSampleBuffer.offset
                )
            } else {
                computePassDescriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = 0
                computePassDescriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = 1
            }

            if let buffer = counterSampleBuffer.buffer {
                m_device.ptr().trackTimestampsBuffer(m_commandBuffer, buffer)
            }
        }
        guard let computeCommandEncoder = m_commandBuffer?.makeComputeCommandEncoder(descriptor: computePassDescriptor) else {
            return WebGPU.Metal.ComputePassEncoder.createInvalid(self, m_device.ptr(), "computeCommandEncoder is null")
        }

        self.setExistingEncoder(computeCommandEncoder)
        // FIXME: Figure out a way so that WTFString does not override String in the global
        //        namespace. At the moment it is and that's why we need this.
        computeCommandEncoder.label = CxxBridging.convertStringImplToNSString(descriptor.label.get())

        return WebGPU.Metal.ComputePassEncoder.create(computeCommandEncoder, descriptor, self, m_device.ptr())
    }
}
