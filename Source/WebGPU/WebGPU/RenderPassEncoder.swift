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
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.RenderPassEncoder
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func renderPassEncoderSetLabel(_ encoder: WebGPU.Metal.RenderPassEncoder, label: NSString?) {
    encoder.setLabelSwift(label)
}

@_expose(Cxx)
func renderPassEncoderSetViewport(
    _ encoder: WebGPU.Metal.RenderPassEncoder,
    x: Float,
    y: Float,
    width: Float,
    height: Float,
    minDepth: Float,
    maxDepth: Float,
    outViewport: inout MTLViewport
) -> NSString? {
    encoder.computeViewportSwift(
        x: x,
        y: y,
        width: width,
        height: height,
        minDepth: minDepth,
        maxDepth: maxDepth,
        outViewport: &outViewport
    )
}

@_expose(Cxx)
func renderPassEncoderSetScissorRect(
    _ encoder: WebGPU.Metal.RenderPassEncoder,
    x: UInt32,
    y: UInt32,
    width: UInt32,
    height: UInt32,
    outScissorRect: inout MTLScissorRect
) -> Bool {
    encoder.computeScissorRectSwift(x: x, y: y, width: width, height: height, outScissorRect: &outScissorRect)
}

@_expose(Cxx)
func renderPassEncoderValidateSetImmediates(
    _ encoder: WebGPU.Metal.RenderPassEncoder,
    rangeOffset: UInt32,
    dataSize: UInt
) -> NSString? {
    encoder.validateSetImmediatesSwift(rangeOffset: rangeOffset, dataSize: dataSize)
}

extension WebGPU.Metal.RenderPassEncoder {
    func setLabelSwift(_ label: NSString?) {
        m_renderCommandEncoder?.label = label as Swift.String?
    }

    func computeViewportSwift(
        x: Float,
        y: Float,
        width: Float,
        height: Float,
        minDepth: Float,
        maxDepth: Float,
        outViewport: inout MTLViewport
    ) -> NSString? {
        let maxViewportSize = Float(m_device.ptr().limitsCopy().maxTextureDimension2D)
        if width < 0 || height < 0 || width > maxViewportSize || height > maxViewportSize
            || x < -2 * maxViewportSize || y < -2 * maxViewportSize
            || x + width > 2 * maxViewportSize - 1 || y + height > 2 * maxViewportSize - 1
            || minDepth < 0 || maxDepth > 1 || minDepth > maxDepth
        {
            return "GPURenderPassEncoder.setViewport: viewport is out of bounds"
        }

        var originX = Double(x)
        var originY = Double(y)
        var viewportWidth = Double(width)
        var viewportHeight = Double(height)

        if let map = m_rasterizationRateMap {
            let physSize = map.physicalSize(layer: 0)
            let start = map.screenCoordinates(
                physicalCoordinates: MTLCoordinate2D(x: min(Float(physSize.width), x), y: min(Float(physSize.height), y)),
                layer: 0
            )
            let end = map.screenCoordinates(
                physicalCoordinates: MTLCoordinate2D(x: min(Float(physSize.width), x + width), y: min(Float(physSize.height), y + height)),
                layer: 0
            )
            originX = Double(start.x)
            originY = Double(start.y)
            viewportWidth = Double(end.x - start.x)
            viewportHeight = Double(end.y - start.y)
        }

        outViewport = MTLViewport(
            originX: originX,
            originY: originY,
            width: viewportWidth,
            height: viewportHeight,
            znear: Double(minDepth),
            zfar: Double(maxDepth)
        )
        return nil
    }

    func computeScissorRectSwift(
        x: UInt32,
        y: UInt32,
        width: UInt32,
        height: UInt32,
        outScissorRect: inout MTLScissorRect
    ) -> Bool {
        let (endX, overflowX) = x.addingReportingOverflow(width)
        let (endY, overflowY) = y.addingReportingOverflow(height)
        if overflowX || endX > m_renderTargetWidth || overflowY || endY > m_renderTargetHeight {
            return false
        }

        if let map = m_rasterizationRateMap {
            let physSize = map.physicalSize(layer: 0)
            let start = map.screenCoordinates(
                physicalCoordinates: MTLCoordinate2D(
                    x: min(Float(physSize.width), Float(x)),
                    y: min(Float(physSize.height), Float(y))
                ),
                layer: 0
            )
            let end = map.screenCoordinates(
                physicalCoordinates: MTLCoordinate2D(
                    x: min(Float(physSize.width), Float(endX)),
                    y: min(Float(physSize.height), Float(endY))
                ),
                layer: 0
            )
            let screenSize = map.screenSize
            let rectX = min(screenSize.width, max(0, Int(roundf(start.x))))
            let rectY = min(screenSize.height, max(0, Int(roundf(start.y))))
            outScissorRect = MTLScissorRect(
                x: rectX,
                y: rectY,
                width: min(screenSize.width - rectX, max(0, Int(roundf(end.x - start.x)))),
                height: min(screenSize.height - rectY, max(0, Int(roundf(end.y - start.y))))
            )
            return true
        }

        outScissorRect = MTLScissorRect(x: Int(x), y: Int(y), width: Int(width), height: Int(height))
        return true
    }

    func validateSetImmediatesSwift(rangeOffset: UInt32, dataSize: UInt) -> NSString? {
        let (endOffset, overflow) = UInt64(rangeOffset).addingReportingOverflow(UInt64(dataSize))
        let maxImmediateSize = m_device.ptr().limitsCopy().maxImmediateSize
        if (rangeOffset % 4) != 0 || (dataSize % 4) != 0 || overflow || endOffset > UInt64(maxImmediateSize) {
            return "GPURenderPassEncoder.setImmediates: invalid rangeOffset or contentSize"
        }
        return nil
    }
}
