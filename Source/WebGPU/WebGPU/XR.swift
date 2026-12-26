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

internal import Metal
internal import WebGPU_Internal.Queue
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func xrProjectionLayerClearDepthTexture(
    depthTexture: any MTLTexture,
    commandBuffer: any MTLCommandBuffer,
    clearDepth: Double,
    queue: WebGPU.Metal.Queue
) {
    let hasStencilAspect = depthTexture.pixelFormat == .depth32Float_stencil8
    for slice in 0..<depthTexture.arrayLength {
        let descriptor = MTLRenderPassDescriptor()
        descriptor.depthAttachment.texture = depthTexture
        descriptor.depthAttachment.slice = slice
        descriptor.depthAttachment.loadAction = .clear
        descriptor.depthAttachment.storeAction = .store
        descriptor.depthAttachment.clearDepth = clearDepth
        if hasStencilAspect {
            descriptor.stencilAttachment.texture = depthTexture
            descriptor.stencilAttachment.slice = slice
            descriptor.stencilAttachment.loadAction = .load
            descriptor.stencilAttachment.storeAction = .store
        }
        descriptor.renderTargetWidth = depthTexture.width
        descriptor.renderTargetHeight = depthTexture.height
        descriptor.defaultRasterSampleCount = depthTexture.sampleCount

        if let clearEncoder = commandBuffer.makeRenderCommandEncoder(descriptor: descriptor) {
            queue.setEncoderForBuffer(commandBuffer, clearEncoder)
            queue.endEncoding(clearEncoder, commandBuffer)
        }
    }
    queue.commitMTLCommandBuffer(commandBuffer)
}

@_expose(Cxx)
func xrSubImageResolveDepthTexture(
    depthTexture: any MTLTexture,
    targetDepthStencilFormat: WebGPU.TextureFormat,
    detectedFormat: WebGPU.TextureFormat
) -> (any MTLTexture)? {
    if detectedFormat != targetDepthStencilFormat {
        return depthTexture.makeTextureView(pixelFormat: texturePixelFormat(targetDepthStencilFormat))
    }
    return depthTexture
}
