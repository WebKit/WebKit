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
internal import WebGPU_Internal.CommandEncoder
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.Texture
internal import WebGPU_Internal.TextureView
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func textureViewSetLabel(_ view: WebGPU.Metal.TextureView, label: NSString?) {
    view.setLabelSwift(label)
}

@_expose(Cxx)
func textureViewPreviouslyCleared(_ view: WebGPU.Metal.TextureView) -> Bool {
    view.previouslyClearedSwift()
}

@_expose(Cxx)
func textureViewSetPreviouslyCleared(_ view: WebGPU.Metal.TextureView, mipLevel: UInt32, slice: UInt32) {
    view.setPreviouslyClearedSwift(mipLevel: mipLevel, slice: slice)
}

@_expose(Cxx)
func textureViewSetProvisionallyCleared(
    _ view: WebGPU.Metal.TextureView,
    commandEncoder: WebGPU.Metal.CommandEncoder,
    mipLevel: UInt32,
    slice: UInt32
) {
    view.setProvisionallyClearedSwift(commandEncoder: commandEncoder, mipLevel: mipLevel, slice: slice)
}

@_expose(Cxx)
func textureViewParentRelativeMipLevel(_ view: WebGPU.Metal.TextureView) -> UInt32 {
    view.parentRelativeMipLevelSwift()
}

@_expose(Cxx)
func textureViewParentRelativeSlice(_ view: WebGPU.Metal.TextureView) -> UInt32 {
    view.parentRelativeSliceSwift()
}

@_expose(Cxx)
func textureViewDestroy(_ view: WebGPU.Metal.TextureView) {
    view.destroySwift()
}

@_expose(Cxx)
func textureViewSetCommandEncoder(_ view: WebGPU.Metal.TextureView, commandEncoder: WebGPU.Metal.CommandEncoder) {
    view.setCommandEncoderSwift(commandEncoder)
}

extension WebGPU.Metal.TextureView {
    func setLabelSwift(_ label: NSString?) {
        m_texture?.label = label as Swift.String?
        m_sampledTexture?.label = m_texture?.label
    }

    func previouslyClearedSwift() -> Bool {
        let parentLevel = UInt32(m_texture?.parentRelativeLevel ?? 0)
        return m_parentTexture.ptr().previouslyCleared(parentLevel, parentRelativeSlice())
    }

    func setPreviouslyClearedSwift(mipLevel: UInt32, slice: UInt32) {
        let parentLevel = UInt32(m_texture?.parentRelativeLevel ?? 0)
        m_parentTexture.ptr().setPreviouslyCleared(parentLevel + mipLevel, parentRelativeSlice() + slice)
    }

    func setProvisionallyClearedSwift(
        commandEncoder: WebGPU.Metal.CommandEncoder,
        mipLevel: UInt32,
        slice: UInt32
    ) {
        let parentLevel = UInt32(m_texture?.parentRelativeLevel ?? 0)
        m_parentTexture.ptr().setProvisionallyCleared(parentLevel + mipLevel, parentRelativeSlice() + slice, commandEncoder)
    }

    func parentRelativeMipLevelSwift() -> UInt32 {
        let level = UInt32(m_texture?.parentRelativeLevel ?? 0)
        precondition(baseMipLevel() == level)
        return level
    }

    func parentRelativeSliceSwift() -> UInt32 {
        #if targetEnvironment(simulator) && arch(arm64)
        return isDestroyed() ? 0 : m_baseArrayLayer
        #else
        return UInt32(m_texture?.parentRelativeSlice ?? 0)
        #endif
    }

    func destroySwift() {
        m_texture = m_device.ptr().placeholderTexture(format())
        m_sampledTexture = nil
        if !m_parentTexture.ptr().isCanvasBacking() {
            invalidateCommandEncoders()
        }
        clearCommandEncoders()
    }

    func setCommandEncoderSwift(_ commandEncoder: WebGPU.Metal.CommandEncoder) {
        let parent = m_parentTexture.ptr()
        if trackInCommandEncoder(commandEncoder)
            || parent.sharedEvent() != nil
            || parent.isCanvasBacking()
        {
            parent.setCommandEncoder(commandEncoder)
        }
        if isDestroyed() && !parent.isCanvasBacking() {
            commandEncoder.makeSubmitInvalid()
        }
    }
}
