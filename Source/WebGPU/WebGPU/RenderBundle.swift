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
internal import WebGPU_Internal.CxxBridging
internal import WebGPU_Internal.RenderBundle
internal import WebGPU_Internal.RenderBundleEncoder
internal import WebGPU_Internal.RenderPassEncoder
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func renderBundleSetLabel(_ bundle: WebGPU.Metal.RenderBundle, label: NSString?) {
    bundle.setLabelSwift(label)
}

@_expose(Cxx)
func renderBundleReplayCommands(
    _ bundle: WebGPU.Metal.RenderBundle,
    renderPassEncoder: WebGPU.Metal.RenderPassEncoder,
    minDepth: Float,
    maxDepth: Float
) {
    bundle.replayCommandsSwift(renderPassEncoder: renderPassEncoder, minDepth: minDepth, maxDepth: maxDepth)
}

@_expose(Cxx)
func renderBundleValidateRenderPass(
    _ bundle: WebGPU.Metal.RenderBundle,
    depthReadOnly: Bool,
    stencilReadOnly: Bool,
    colorAttachments: borrowing CxxBridging.RenderPassColorAttachmentVector,
    hasDepthStencilView: Bool,
    depthStencilViewValid: Bool,
    depthStencilFormat: WebGPU.TextureFormat,
    depthStencilSampleCount: UInt32
) -> Bool {
    bundle.validateRenderPassSwift(
        depthReadOnly: depthReadOnly,
        stencilReadOnly: stencilReadOnly,
        colorAttachments: colorAttachments,
        hasDepthStencilView: hasDepthStencilView,
        depthStencilViewValid: depthStencilViewValid,
        depthStencilFormat: depthStencilFormat,
        depthStencilSampleCount: depthStencilSampleCount
    )
}

@_expose(Cxx)
func renderBundleReleaseDestroyedResources(_ bundle: WebGPU.Metal.RenderBundle) {
    bundle.releaseDestroyedResourcesSwift()
}

extension WebGPU.Metal.RenderBundle {
    func setLabelSwift(_ label: NSString?) {
        if let resources = m_renderBundlesResources, let first = resources.firstObject as? RenderBundleICBWithResources {
            first.indirectCommandBuffer?.label = label as Swift.String?
        }
    }

    func replayCommandsSwift(
        renderPassEncoder: WebGPU.Metal.RenderPassEncoder,
        minDepth: Float,
        maxDepth: Float
    ) {
        if let encoder = m_renderBundleEncoder.get() {
            encoder.replayCommands(renderPassEncoder, minDepth, maxDepth)
        }
    }

    func validateRenderPassSwift(
        depthReadOnly: Bool,
        stencilReadOnly: Bool,
        colorAttachments: borrowing CxxBridging.RenderPassColorAttachmentVector,
        hasDepthStencilView: Bool,
        depthStencilViewValid: Bool,
        depthStencilFormat: WebGPU.TextureFormat,
        depthStencilSampleCount: UInt32
    ) -> Bool {
        if depthReadOnly && !m_depthReadOnly {
            return false
        }
        if stencilReadOnly && !m_stencilReadOnly {
            return false
        }

        let colorAttachmentCount = CxxBridging.colorAttachmentCount(colorAttachments)
        let bundleColorCount = Int(m_colorFormats.size())
        if bundleColorCount != colorAttachmentCount {
            return false
        }

        var defaultRasterSampleCount: UInt32 = 0
        for i in 0..<colorAttachmentCount {
            let descriptorColorFormat = m_colorFormats[i].value
            let attachment = CxxBridging.colorAttachmentAt(colorAttachments, i)
            if !attachment.present {
                if descriptorColorFormat == nil {
                    continue
                }
                return false
            }
            guard let expectedFormat = descriptorColorFormat,
                expectedFormat.rawValue == attachment.formatRawValue
            else {
                return false
            }
            defaultRasterSampleCount = attachment.sampleCount
        }

        let bundleDepthStencilFormat = m_depthStencilFormat.value
        if hasDepthStencilView {
            if !depthStencilViewValid {
                if bundleDepthStencilFormat != nil {
                    return false
                }
            } else {
                if bundleDepthStencilFormat != depthStencilFormat {
                    return false
                }
                defaultRasterSampleCount = depthStencilSampleCount
            }
        } else if bundleDepthStencilFormat != nil {
            return false
        }

        return m_sampleCount == defaultRasterSampleCount
    }

    func releaseDestroyedResourcesSwift() {
        if !replaceDestroyedResources() {
            return
        }
        m_makeSubmitInvalid = true
        if let encoder = m_renderBundleEncoder.get() {
            encoder.releaseDestroyedResources()
        }
    }
}
