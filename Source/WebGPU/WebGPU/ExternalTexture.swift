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

internal import CoreVideo
internal import Metal
internal import WebGPU_Internal.CommandEncoder
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.ExternalTexture

@_expose(Cxx)
func externalTextureDestroy(_ texture: WebGPU.Metal.ExternalTexture) {
    texture.destroySwift()
}

@_expose(Cxx)
func externalTextureUndestroy(_ texture: WebGPU.Metal.ExternalTexture) {
    texture.undestroySwift()
}

@_expose(Cxx)
func externalTextureSetCommandEncoder(
    _ texture: WebGPU.Metal.ExternalTexture,
    commandEncoder: WebGPU.Metal.CommandEncoder
) {
    texture.setCommandEncoderSwift(commandEncoder)
}

@_expose(Cxx)
func externalTextureUpdateExternalTextures(
    _ texture: WebGPU.Metal.ExternalTexture,
    texture0: (any MTLTexture)?,
    texture1: (any MTLTexture)?
) {
    texture.updateExternalTexturesSwift(texture0: texture0, texture1: texture1)
}

@_expose(Cxx)
func externalTextureApplyUpdatedPixelBuffer(
    _ texture: WebGPU.Metal.ExternalTexture,
    pixelBuffer: CVPixelBuffer?
) {
    texture.applyUpdatedPixelBufferSwift(pixelBuffer)
}

extension WebGPU.Metal.ExternalTexture {
    func destroySwift() {
        setPixelBuffer(nil)
        m_destroyed = true
        invalidateCommandEncoders()
    }

    func undestroySwift() {
        if !m_destroyed {
            return
        }
        invalidateCommandEncoders()
        m_destroyed = false
    }

    func setCommandEncoderSwift(_ commandEncoder: WebGPU.Metal.CommandEncoder) {
        trackInCommandEncoder(commandEncoder)
        commandEncoder.addTexture(m_texture0)
        commandEncoder.addTexture(m_texture1)
        if isDestroyed() {
            commandEncoder.makeSubmitInvalid()
        }
    }

    func updateExternalTexturesSwift(texture0: (any MTLTexture)?, texture1: (any MTLTexture)?) {
        m_texture0 = texture0
        m_texture1 = texture1
    }

    func applyUpdatedPixelBufferSwift(_ pixelBuffer: CVPixelBuffer?) {
        setPixelBuffer(pixelBuffer)
        if m_destroyed {
            invalidateCommandEncoders()
        }
        m_destroyed = false
    }
}
