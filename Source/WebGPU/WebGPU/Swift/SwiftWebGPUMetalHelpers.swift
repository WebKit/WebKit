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

internal import Foundation
internal import IOSurface
internal import Metal

internal struct SwiftWeakBox<Object: AnyObject & Sendable>: Sendable {
    weak var value: Object?
}

// SDK reference types (MTLBuffer, MTLTexture, MTLCommandBuffer, MTLCounterSampleBuffer,
// MTLArgumentEncoder, MTLBlitCommandEncoder, IOSurfaceRef) are not annotated NS_SWIFT_SENDABLE in the SDK headers.
internal struct SendableMetalRef<Object>: @unchecked Sendable {
    let value: Object
}

// MARK: - Audited Metal Buffer & Encoder Safe Wrappers

extension MTLBuffer {
    func withMutableTypedContents<T: BitwiseCopyable, R>(as _: T.Type, _ body: (inout MutableSpan<T>) -> R) -> R {
        let count = length / MemoryLayout<T>.stride
        // Safety: T is BitwiseCopyable, count is bounded by buffer byte length / stride, and `span` does not escape `body`.
        var span = unsafe MutableSpan(
            _unsafeElements: UnsafeMutableBufferPointer(start: contents().assumingMemoryBound(to: T.self), count: count)
        )
        return body(&span)
    }

    func withTypedContents<T: BitwiseCopyable, R>(as type: T.Type, _ body: (Span<T>) -> R) -> R {
        withMutableTypedContents(as: type) { body($0.span) }
    }

    func copyFromSpan(_ src: Span<UInt8>, offset: Int, sourceOffset: Int = 0, byteCount: Int? = nil) {
        let totalLength = src.count
        let count = byteCount ?? (totalLength - sourceOffset)
        guard offset >= 0, sourceOffset >= 0, count > 0, sourceOffset <= totalLength, count <= totalLength - sourceOffset,
            count <= length - offset
        else { return }
        withMutableTypedContents(as: UInt8.self) { dst in
            for i in 0..<count {
                dst[offset &+ i] = src[sourceOffset &+ i]
            }
        }
    }

    func copyFromBytes(_ bytes: [UInt8], offset: Int, sourceOffset: Int = 0, byteCount: Int? = nil) {
        let totalLength = bytes.count
        let count = byteCount ?? (totalLength - sourceOffset)
        guard offset >= 0, sourceOffset >= 0, count > 0, sourceOffset <= totalLength, count <= totalLength - sourceOffset,
            count <= length - offset
        else { return }
        withMutableTypedContents(as: UInt8.self) { dst in
            for i in 0..<count {
                dst[offset &+ i] = bytes[sourceOffset &+ i]
            }
        }
    }

    func zeroRange(offset: Int, count: Int) {
        guard offset >= 0, count >= 0, count <= length - offset else { return }
        withMutableTypedContents(as: UInt8.self) { dst in
            for i in offset..<(offset &+ count) {
                dst[i] = 0
            }
        }
    }

    func readData(offset: Int, count: Int) -> Data {
        guard offset >= 0, count >= 0, count <= length - offset else { return Data() }
        var bytes = [UInt8](repeating: 0, count: count)
        withTypedContents(as: UInt8.self) { src in
            for i in 0..<count {
                bytes[i] = src[offset &+ i]
            }
        }
        return Data(bytes)
    }
}

extension MTLArgumentEncoder {
    func setConstantUInt32(_ value: UInt32, at index: Int) {
        // Safety: constantData returns a valid 4-byte aligned slot for MTLArgumentDescriptor(.uint).
        unsafe constantData(at: index).storeBytes(of: value, as: UInt32.self)
    }
}

// MARK: - Metal Enum Conversions

enum SwiftWebGPUMetal {
    static func addressMode(_ mode: SwiftAddressMode) -> MTLSamplerAddressMode {
        switch mode {
        case .clampToEdge: .clampToEdge
        case .repeat: .repeat
        case .mirrorRepeat: .mirrorRepeat
        }
    }

    static func filterMode(_ mode: SwiftFilterMode) -> MTLSamplerMinMagFilter {
        switch mode {
        case .nearest: .nearest
        case .linear: .linear
        }
    }

    static func mipFilterMode(_ mode: SwiftMipmapFilterMode) -> MTLSamplerMipFilter {
        switch mode {
        case .nearest: .nearest
        case .linear: .linear
        }
    }

    static func compareFunction(_ fn: SwiftCompareFunction) -> MTLCompareFunction {
        switch fn {
        case .never: .never
        case .less: .less
        case .equal: .equal
        case .lessEqual: .lessEqual
        case .greater: .greater
        case .notEqual: .notEqual
        case .greaterEqual: .greaterEqual
        case .always: .always
        }
    }

    static func stencilOperation(_ op: SwiftStencilOperation) -> MTLStencilOperation {
        switch op {
        case .keep: .keep
        case .zero: .zero
        case .replace: .replace
        case .invert: .invert
        case .incrementClamp: .incrementClamp
        case .decrementClamp: .decrementClamp
        case .incrementWrap: .incrementWrap
        case .decrementWrap: .decrementWrap
        }
    }

    static func blendOperation(_ op: SwiftBlendOperation) -> MTLBlendOperation {
        switch op {
        case .add: .add
        case .subtract: .subtract
        case .reverseSubtract: .reverseSubtract
        case .min: .min
        case .max: .max
        }
    }

    static func blendFactor(_ f: SwiftBlendFactor) -> MTLBlendFactor {
        switch f {
        case .zero: .zero
        case .one: .one
        case .src: .sourceColor
        case .oneMinusSrc: .oneMinusSourceColor
        case .srcAlpha: .sourceAlpha
        case .oneMinusSrcAlpha: .oneMinusSourceAlpha
        case .dst: .destinationColor
        case .oneMinusDst: .oneMinusDestinationColor
        case .dstAlpha: .destinationAlpha
        case .oneMinusDstAlpha: .oneMinusDestinationAlpha
        case .srcAlphaSaturated: .sourceAlphaSaturated
        case .constant: .blendColor
        case .oneMinusConstant: .oneMinusBlendColor
        case .src1: .source1Color
        case .oneMinusSrc1: .oneMinusSource1Color
        case .src1Alpha: .source1Alpha
        case .oneMinusSrc1Alpha: .oneMinusSource1Alpha
        }
    }

    static func colorWriteMask(_ mask: SwiftColorWrite) -> MTLColorWriteMask {
        var out: MTLColorWriteMask = []
        if mask.contains(.red) { out.insert(.red) }
        if mask.contains(.green) { out.insert(.green) }
        if mask.contains(.blue) { out.insert(.blue) }
        if mask.contains(.alpha) { out.insert(.alpha) }
        return out
    }

    static func primitiveType(_ topology: SwiftPrimitiveTopology) -> MTLPrimitiveType {
        switch topology {
        case .pointList: .point
        case .lineList: .line
        case .lineStrip: .lineStrip
        case .triangleList: .triangle
        case .triangleStrip: .triangleStrip
        }
    }

    static func primitiveTopologyClass(_ topology: SwiftPrimitiveTopology) -> MTLPrimitiveTopologyClass {
        switch topology {
        case .pointList: .point
        case .lineList, .lineStrip: .line
        case .triangleList, .triangleStrip: .triangle
        }
    }

    static func cullMode(_ mode: SwiftCullMode) -> MTLCullMode {
        switch mode {
        case .none: .none
        case .front: .front
        case .back: .back
        }
    }

    static func winding(_ frontFace: SwiftFrontFace) -> MTLWinding {
        switch frontFace {
        case .ccw: .counterClockwise
        case .cw: .clockwise
        }
    }

    static func swizzle(_ s: SwiftComponentSwizzle) -> MTLTextureSwizzle {
        switch s {
        case .zero: .zero
        case .one: .one
        case .r: .red
        case .g: .green
        case .b: .blue
        case .a: .alpha
        }
    }

    static func vertexFormat(_ format: SwiftVertexFormat) -> (mtl: MTLVertexFormat, byteSize: UInt64) {
        switch format {
        case .uint8: (.uchar, 1)
        case .uint8x2: (.uchar2, 2)
        case .uint8x4: (.uchar4, 4)
        case .sint8: (.char, 1)
        case .sint8x2: (.char2, 2)
        case .sint8x4: (.char4, 4)
        case .unorm8: (.ucharNormalized, 1)
        case .unorm8x2: (.uchar2Normalized, 2)
        case .unorm8x4: (.uchar4Normalized, 4)
        case .snorm8: (.charNormalized, 1)
        case .snorm8x2: (.char2Normalized, 2)
        case .snorm8x4: (.char4Normalized, 4)
        case .uint16: (.ushort, 2)
        case .uint16x2: (.ushort2, 4)
        case .uint16x4: (.ushort4, 8)
        case .sint16: (.short, 2)
        case .sint16x2: (.short2, 4)
        case .sint16x4: (.short4, 8)
        case .unorm16: (.ushortNormalized, 2)
        case .unorm16x2: (.ushort2Normalized, 4)
        case .unorm16x4: (.ushort4Normalized, 8)
        case .snorm16: (.shortNormalized, 2)
        case .snorm16x2: (.short2Normalized, 4)
        case .snorm16x4: (.short4Normalized, 8)
        case .float16: (.half, 2)
        case .float16x2: (.half2, 4)
        case .float16x4: (.half4, 8)
        case .float32: (.float, 4)
        case .float32x2: (.float2, 8)
        case .float32x3: (.float3, 12)
        case .float32x4: (.float4, 16)
        case .uint32: (.uint, 4)
        case .uint32x2: (.uint2, 8)
        case .uint32x3: (.uint3, 12)
        case .uint32x4: (.uint4, 16)
        case .sint32: (.int, 4)
        case .sint32x2: (.int2, 8)
        case .sint32x3: (.int3, 12)
        case .sint32x4: (.int4, 16)
        case .snorm1010102: (.int1010102Normalized, 4)
        case .unorm1010102: (.uint1010102Normalized, 4)
        case .unorm8x4Bgra: (.uchar4Normalized_bgra, 4)
        }
    }

    static func pixelFormat(_ format: SwiftTextureFormat) -> MTLPixelFormat {
        switch format {
        case .r8unorm: return .r8Unorm
        case .r8snorm: return .r8Snorm
        case .r8uint: return .r8Uint
        case .r8sint: return .r8Sint
        case .r16unorm: return .r16Unorm
        case .r16snorm: return .r16Snorm
        case .r16uint: return .r16Uint
        case .r16sint: return .r16Sint
        case .r16float: return .r16Float
        case .rg8unorm: return .rg8Unorm
        case .rg8snorm: return .rg8Snorm
        case .rg8uint: return .rg8Uint
        case .rg8sint: return .rg8Sint
        case .r32uint: return .r32Uint
        case .r32sint: return .r32Sint
        case .r32float: return .r32Float
        case .rg16unorm: return .rg16Unorm
        case .rg16snorm: return .rg16Snorm
        case .rg16uint: return .rg16Uint
        case .rg16sint: return .rg16Sint
        case .rg16float: return .rg16Float
        case .rgba8unorm: return .rgba8Unorm
        case .rgba8unormSRGB: return .rgba8Unorm_srgb
        case .rgba8snorm: return .rgba8Snorm
        case .rgba8uint: return .rgba8Uint
        case .rgba8sint: return .rgba8Sint
        case .bgra8unorm: return .bgra8Unorm
        case .bgra8unormSRGB: return .bgra8Unorm_srgb
        case .rgb9e5ufloat: return .rgb9e5Float
        case .rgb10a2uint: return .rgb10a2Uint
        case .rgb10a2unorm: return .rgb10a2Unorm
        case .rg11b10ufloat: return .rg11b10Float
        case .rg32uint: return .rg32Uint
        case .rg32sint: return .rg32Sint
        case .rg32float: return .rg32Float
        case .rgba16unorm: return .rgba16Unorm
        case .rgba16snorm: return .rgba16Snorm
        case .rgba16uint: return .rgba16Uint
        case .rgba16sint: return .rgba16Sint
        case .rgba16float: return .rgba16Float
        case .rgba32uint: return .rgba32Uint
        case .rgba32sint: return .rgba32Sint
        case .rgba32float: return .rgba32Float
        case .stencil8: return .stencil8
        case .depth16unorm: return .depth16Unorm
        case .depth24plus: return .depth32Float
        case .depth24plusStencil8: return .depth32Float_stencil8
        case .depth32float: return .depth32Float
        case .depth32floatStencil8: return .depth32Float_stencil8
        case .bc1RgbaUnorm: return .bc1_rgba
        case .bc1RgbaUnormSRGB: return .bc1_rgba_srgb
        case .bc2RgbaUnorm: return .bc2_rgba
        case .bc2RgbaUnormSRGB: return .bc2_rgba_srgb
        case .bc3RgbaUnorm: return .bc3_rgba
        case .bc3RgbaUnormSRGB: return .bc3_rgba_srgb
        case .bc4RUnorm: return .bc4_rUnorm
        case .bc4RSnorm: return .bc4_rSnorm
        case .bc5RgUnorm: return .bc5_rgUnorm
        case .bc5RgSnorm: return .bc5_rgSnorm
        case .bc6hRgbUfloat: return .bc6H_rgbuFloat
        case .bc6hRgbFloat: return .bc6H_rgbFloat
        case .bc7RgbaUnorm: return .bc7_rgbaUnorm
        case .bc7RgbaUnormSRGB: return .bc7_rgbaUnorm_srgb
        case .etc2Rgb8unorm: return .etc2_rgb8
        case .etc2Rgb8unormSRGB: return .etc2_rgb8_srgb
        case .etc2Rgb8a1unorm: return .etc2_rgb8a1
        case .etc2Rgb8a1unormSRGB: return .etc2_rgb8a1_srgb
        case .etc2Rgba8unorm: return .eac_rgba8
        case .etc2Rgba8unormSRGB: return .eac_rgba8_srgb
        case .eacR11unorm: return .eac_r11Unorm
        case .eacR11snorm: return .eac_r11Snorm
        case .eacRg11unorm: return .eac_rg11Unorm
        case .eacRg11snorm: return .eac_rg11Snorm
        case .astc4x4Unorm: return .astc_4x4_ldr
        case .astc4x4UnormSRGB: return .astc_4x4_srgb
        case .astc5x4Unorm: return .astc_5x4_ldr
        case .astc5x4UnormSRGB: return .astc_5x4_srgb
        case .astc5x5Unorm: return .astc_5x5_ldr
        case .astc5x5UnormSRGB: return .astc_5x5_srgb
        case .astc6x5Unorm: return .astc_6x5_ldr
        case .astc6x5UnormSRGB: return .astc_6x5_srgb
        case .astc6x6Unorm: return .astc_6x6_ldr
        case .astc6x6UnormSRGB: return .astc_6x6_srgb
        case .astc8x5Unorm: return .astc_8x5_ldr
        case .astc8x5UnormSRGB: return .astc_8x5_srgb
        case .astc8x6Unorm: return .astc_8x6_ldr
        case .astc8x6UnormSRGB: return .astc_8x6_srgb
        case .astc8x8Unorm: return .astc_8x8_ldr
        case .astc8x8UnormSRGB: return .astc_8x8_srgb
        case .astc10x5Unorm: return .astc_10x5_ldr
        case .astc10x5UnormSRGB: return .astc_10x5_srgb
        case .astc10x6Unorm: return .astc_10x6_ldr
        case .astc10x6UnormSRGB: return .astc_10x6_srgb
        case .astc10x8Unorm: return .astc_10x8_ldr
        case .astc10x8UnormSRGB: return .astc_10x8_srgb
        case .astc10x10Unorm: return .astc_10x10_ldr
        case .astc10x10UnormSRGB: return .astc_10x10_srgb
        case .astc12x10Unorm: return .astc_12x10_ldr
        case .astc12x10UnormSRGB: return .astc_12x10_srgb
        case .astc12x12Unorm: return .astc_12x12_ldr
        case .astc12x12UnormSRGB: return .astc_12x12_srgb
        }
    }

    static func isDepthFormat(_ format: SwiftTextureFormat) -> Bool {
        switch format {
        case .depth16unorm, .depth24plus, .depth24plusStencil8, .depth32float, .depth32floatStencil8: true
        default: false
        }
    }

    static func isStencilFormat(_ format: SwiftTextureFormat) -> Bool {
        switch format {
        case .stencil8, .depth24plusStencil8, .depth32floatStencil8: true
        default: false
        }
    }

    static func isDepthOrStencilFormat(_ format: SwiftTextureFormat) -> Bool {
        isDepthFormat(format) || isStencilFormat(format)
    }

    static func isCompressedFormat(_ format: SwiftTextureFormat) -> Bool {
        format.rawValue >= SwiftTextureFormat.bc1RgbaUnorm.rawValue
    }

    static func removeSRGBSuffix(_ format: SwiftTextureFormat) -> SwiftTextureFormat {
        switch format {
        case .rgba8unormSRGB: .rgba8unorm
        case .bgra8unormSRGB: .bgra8unorm
        case .bc1RgbaUnormSRGB: .bc1RgbaUnorm
        case .bc2RgbaUnormSRGB: .bc2RgbaUnorm
        case .bc3RgbaUnormSRGB: .bc3RgbaUnorm
        case .bc7RgbaUnormSRGB: .bc7RgbaUnorm
        case .etc2Rgb8unormSRGB: .etc2Rgb8unorm
        case .etc2Rgb8a1unormSRGB: .etc2Rgb8a1unorm
        case .etc2Rgba8unormSRGB: .etc2Rgba8unorm
        case .astc4x4UnormSRGB: .astc4x4Unorm
        case .astc5x4UnormSRGB: .astc5x4Unorm
        case .astc5x5UnormSRGB: .astc5x5Unorm
        case .astc6x5UnormSRGB: .astc6x5Unorm
        case .astc6x6UnormSRGB: .astc6x6Unorm
        case .astc8x5UnormSRGB: .astc8x5Unorm
        case .astc8x6UnormSRGB: .astc8x6Unorm
        case .astc8x8UnormSRGB: .astc8x8Unorm
        case .astc10x5UnormSRGB: .astc10x5Unorm
        case .astc10x6UnormSRGB: .astc10x6Unorm
        case .astc10x8UnormSRGB: .astc10x8Unorm
        case .astc10x10UnormSRGB: .astc10x10Unorm
        case .astc12x10UnormSRGB: .astc12x10Unorm
        case .astc12x12UnormSRGB: .astc12x12Unorm
        default: format
        }
    }

    static func blockDimensions(_ format: SwiftTextureFormat) -> (width: UInt32, height: UInt32, byteSize: UInt32) {
        switch format {
        case .r8unorm, .r8snorm, .r8uint, .r8sint, .stencil8:
            return (1, 1, 1)
        case .r16unorm, .r16snorm, .r16uint, .r16sint, .r16float, .rg8unorm, .rg8snorm, .rg8uint, .rg8sint, .depth16unorm:
            return (1, 1, 2)
        case .r32uint, .r32sint, .r32float, .rg16unorm, .rg16snorm, .rg16uint, .rg16sint, .rg16float,
            .rgba8unorm, .rgba8unormSRGB, .rgba8snorm, .rgba8uint, .rgba8sint, .bgra8unorm, .bgra8unormSRGB,
            .rgb9e5ufloat, .rgb10a2uint, .rgb10a2unorm, .rg11b10ufloat, .depth24plus, .depth32float:
            return (1, 1, 4)
        case .rg32uint, .rg32sint, .rg32float, .rgba16unorm, .rgba16snorm, .rgba16uint, .rgba16sint, .rgba16float,
            .depth24plusStencil8, .depth32floatStencil8:
            return (1, 1, 8)
        case .rgba32uint, .rgba32sint, .rgba32float:
            return (1, 1, 16)
        case .bc1RgbaUnorm, .bc1RgbaUnormSRGB, .bc4RUnorm, .bc4RSnorm,
            .etc2Rgb8unorm, .etc2Rgb8unormSRGB, .etc2Rgb8a1unorm, .etc2Rgb8a1unormSRGB, .eacR11unorm, .eacR11snorm:
            return (4, 4, 8)
        case .bc2RgbaUnorm, .bc2RgbaUnormSRGB, .bc3RgbaUnorm, .bc3RgbaUnormSRGB,
            .bc5RgUnorm, .bc5RgSnorm, .bc6hRgbUfloat, .bc6hRgbFloat, .bc7RgbaUnorm, .bc7RgbaUnormSRGB,
            .etc2Rgba8unorm, .etc2Rgba8unormSRGB, .eacRg11unorm, .eacRg11snorm,
            .astc4x4Unorm, .astc4x4UnormSRGB:
            return (4, 4, 16)
        case .astc5x4Unorm, .astc5x4UnormSRGB: return (5, 4, 16)
        case .astc5x5Unorm, .astc5x5UnormSRGB: return (5, 5, 16)
        case .astc6x5Unorm, .astc6x5UnormSRGB: return (6, 5, 16)
        case .astc6x6Unorm, .astc6x6UnormSRGB: return (6, 6, 16)
        case .astc8x5Unorm, .astc8x5UnormSRGB: return (8, 5, 16)
        case .astc8x6Unorm, .astc8x6UnormSRGB: return (8, 6, 16)
        case .astc8x8Unorm, .astc8x8UnormSRGB: return (8, 8, 16)
        case .astc10x5Unorm, .astc10x5UnormSRGB: return (10, 5, 16)
        case .astc10x6Unorm, .astc10x6UnormSRGB: return (10, 6, 16)
        case .astc10x8Unorm, .astc10x8UnormSRGB: return (10, 8, 16)
        case .astc10x10Unorm, .astc10x10UnormSRGB: return (10, 10, 16)
        case .astc12x10Unorm, .astc12x10UnormSRGB: return (12, 10, 16)
        case .astc12x12Unorm, .astc12x12UnormSRGB: return (12, 12, 16)
        }
    }

    static func aspectByteSize(_ format: SwiftTextureFormat, aspect: SwiftTextureAspect) -> UInt32 {
        switch (format, aspect) {
        case (.depth24plusStencil8, .stencilOnly), (.depth32floatStencil8, .stencilOnly), (.stencil8, _):
            return 1
        case (.depth32floatStencil8, .depthOnly), (.depth32float, _), (.depth24plus, _):
            return 4
        case (.depth16unorm, _):
            return 2
        default:
            return blockDimensions(format).byteSize
        }
    }

    static func textureType(_ dimension: SwiftTextureDimension, sampleCount: UInt32, arrayLayers: UInt32) -> MTLTextureType {
        switch dimension {
        case .d1: return .type1D
        case .d2:
            if sampleCount > 1 { return .type2DMultisample }
            return arrayLayers > 1 ? .type2DArray : .type2D
        case .d3: return .type3D
        }
    }

    static func textureViewType(_ dimension: SwiftTextureViewDimension, sampleCount: UInt32) -> MTLTextureType {
        switch dimension {
        case .d1: .type1D
        case .d2: sampleCount > 1 ? .type2DMultisample : .type2D
        case .d2Array: sampleCount > 1 ? .type2DMultisampleArray : .type2DArray
        case .cube: .typeCube
        case .cubeArray: .typeCubeArray
        case .d3: .type3D
        }
    }

    static func textureUsage(_ usage: SwiftTextureUsage, isDepthOrStencil: Bool) -> MTLTextureUsage {
        var out: MTLTextureUsage = []
        if usage.contains(.textureBinding) { out.insert(.shaderRead) }
        if usage.contains(.storageBinding) { out.insert([.shaderRead, .shaderWrite]) }
        if usage.contains(.renderAttachment) { out.insert(.renderTarget) }
        if !isDepthOrStencil && (usage.contains(.textureBinding) || usage.contains(.renderAttachment) || usage.contains(.storageBinding)) {
            out.insert(.pixelFormatView)
        }
        return out
    }

    static func isColorRenderable(_ format: SwiftTextureFormat, features: Set<SwiftFeatureName>) -> Bool {
        switch format {
        case .r8unorm, .r8uint, .r8sint, .rg8unorm, .rg8uint, .rg8sint,
            .r16uint, .r16sint, .r16float, .rgba8unorm, .rgba8unormSRGB, .rgba8uint, .rgba8sint,
            .bgra8unorm, .bgra8unormSRGB, .rgb10a2uint, .rgb10a2unorm,
            .rg16uint, .rg16sint, .rg16float, .r32uint, .r32sint, .r32float,
            .rgba16uint, .rgba16sint, .rgba16float, .rg32uint, .rg32sint, .rg32float,
            .rgba32uint, .rgba32sint, .rgba32float:
            return true
        case .rg11b10ufloat:
            return features.contains(.rg11b10ufloatRenderable)
        case .r8snorm, .rg8snorm, .rgba8snorm, .r16unorm, .r16snorm, .rg16unorm, .rg16snorm, .rgba16unorm, .rgba16snorm:
            return features.contains(.textureFormatsTier1)
        default:
            return false
        }
    }

    static func isRenderable(_ format: SwiftTextureFormat, features: Set<SwiftFeatureName>) -> Bool {
        isColorRenderable(format, features: features) || isDepthOrStencilFormat(format)
    }

    static func supportsStorage(_ format: SwiftTextureFormat, access: SwiftStorageTextureAccess, features: Set<SwiftFeatureName>) -> Bool {
        switch format {
        case .rgba8unorm, .rgba8snorm, .rgba8uint, .rgba8sint,
            .rgba16uint, .rgba16sint, .rgba16float,
            .rgba32uint, .rgba32sint, .rgba32float,
            .rg32uint, .rg32sint, .rg32float:
            return access == .writeOnly || access == .readOnly || features.contains(.textureFormatsTier2)
        case .r32uint, .r32sint, .r32float:
            return true
        case .bgra8unorm:
            return features.contains(.bgra8unormStorage) && (access == .writeOnly || access == .readOnly)
        case .r8unorm, .r8snorm, .r8uint, .r8sint, .rg8unorm, .rg8snorm, .rg8uint, .rg8sint,
            .r16unorm, .r16snorm, .r16uint, .r16sint, .r16float,
            .rg16unorm, .rg16snorm, .rg16uint, .rg16sint, .rg16float,
            .rgba16unorm, .rgba16snorm, .rgb10a2uint, .rgb10a2unorm, .rg11b10ufloat:
            return features.contains(.textureFormatsTier1) || features.contains(.textureFormatsTier2)
        default:
            return false
        }
    }
}

// MARK: - Hardware Capabilities

struct SwiftHardwareCapabilities: Sendable {
    let limits: SwiftLimitsValues
    let features: [SwiftFeatureName]
    let featureSet: Set<SwiftFeatureName>
    let appleGPUFamily: UInt32
    let timestampCounterSet: (any MTLCounterSet)?
    let canPresentRGB10A2: Bool
    let supportsShaderValidation: Bool

    static func query(for device: any MTLDevice) -> SwiftHardwareCapabilities {
        let appleGPUFamily: UInt32
        if device.supportsFamily(.apple9) {
            appleGPUFamily = 9
        } else if device.supportsFamily(.apple8) {
            appleGPUFamily = 8
        } else if device.supportsFamily(.apple7) {
            appleGPUFamily = 7
        } else if device.supportsFamily(.apple6) {
            appleGPUFamily = 6
        } else if device.supportsFamily(.apple5) {
            appleGPUFamily = 5
        } else if device.supportsFamily(.apple4) {
            appleGPUFamily = 4
        } else {
            appleGPUFamily = 3
        }

        var limits = SwiftLimitsValues()
        let maxBufLen = UInt64(device.maxBufferLength)
        let gb: UInt64 = 1024 * 1024 * 1024
        let maxBuffersToAllow: UInt64 = 3
        #if WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST
        let rawMaxBuf = max(min(maxBufLen, gb), min(UInt64(Int32.max), maxBufLen / maxBuffersToAllow))
        #else
        let rawMaxBuf = max(limits.maxBufferSize, min(gb, maxBufLen / maxBuffersToAllow))
        #endif
        let computedMaxBuf = rawMaxBuf & ~UInt64(3)

        let isTier2 = appleGPUFamily >= 6
        let maxTex2D: UInt32 = (isTier2 || appleGPUFamily >= 3) ? 16384 : 8192
        limits.maxTextureDimension1D = maxTex2D
        limits.maxTextureDimension2D = maxTex2D
        limits.maxTextureDimension3D = 2048
        limits.maxTextureArrayLayers = 2048
        if isTier2 {
            let maxBG: UInt32 = 11
            let tier2BufTex: UInt32 = 4
            let tier2Samplers: UInt32 = 2
            let largeLimit = UInt32(UInt16.max)
            limits.maxBindGroups = maxBG
            limits.maxBindGroupsPlusVertexBuffers = 29
            limits.maxBindingsPerBindGroup = largeLimit
            limits.maxDynamicUniformBuffersPerPipelineLayout = maxBG * tier2BufTex
            limits.maxDynamicStorageBuffersPerPipelineLayout = largeLimit
            limits.maxSampledTexturesPerShaderStage = maxBG * tier2BufTex
            limits.maxSamplersPerShaderStage = maxBG * tier2Samplers
            limits.maxStorageBuffersPerShaderStage = maxBG * tier2BufTex
            limits.maxStorageTexturesPerShaderStage = maxBG * tier2BufTex
            limits.maxUniformBuffersPerShaderStage = maxBG * tier2BufTex
            limits.minUniformBufferOffsetAlignment = 32
            limits.minStorageBufferOffsetAlignment = 32
            limits.maxVertexBuffers = 12
            limits.maxVertexAttributes = 30
            limits.maxVertexBufferArrayStride = largeLimit & ~3
            limits.maxInterStageShaderVariables = 31
            limits.maxColorAttachments = 8
            limits.maxColorAttachmentBytesPerSample = 64
            limits.maxComputeWorkgroupStorageSize = 32 * 1024
            limits.maxComputeInvocationsPerWorkgroup = 1024
            limits.maxComputeWorkgroupSizeX = 1024
            limits.maxComputeWorkgroupSizeY = 1024
            limits.maxComputeWorkgroupSizeZ = 1024
            limits.maxComputeWorkgroupsPerDimension = largeLimit
            limits.maxStorageBuffersInFragmentStage = maxBG * tier2BufTex
            limits.maxStorageTexturesInFragmentStage = maxBG * tier2BufTex
            limits.maxStorageBuffersInVertexStage = maxBG * tier2BufTex
            limits.maxStorageTexturesInVertexStage = maxBG * tier2BufTex
            limits.maxImmediateSize = 64
        } else {
            limits.maxBindGroups = 4
            limits.maxBindGroupsPlusVertexBuffers = 24
            limits.maxBindingsPerBindGroup = 1000
            limits.maxDynamicUniformBuffersPerPipelineLayout = 8
            limits.maxDynamicStorageBuffersPerPipelineLayout = 4
            limits.maxSampledTexturesPerShaderStage = 16
            limits.maxSamplersPerShaderStage = 16
            limits.maxStorageBuffersPerShaderStage = 8
            limits.maxStorageTexturesPerShaderStage = 8
            limits.maxUniformBuffersPerShaderStage = 12
            limits.minUniformBufferOffsetAlignment = 256
            limits.minStorageBufferOffsetAlignment = 256
            limits.maxVertexBuffers = 8
            limits.maxVertexAttributes = 16
            limits.maxVertexBufferArrayStride = 2048
            limits.maxInterStageShaderVariables = 16
            limits.maxColorAttachments = 8
            limits.maxColorAttachmentBytesPerSample = appleGPUFamily >= 4 ? 64 : 32
            limits.maxComputeWorkgroupStorageSize = UInt32(min(device.maxThreadgroupMemoryLength, 32768))
            let maxTG = device.maxThreadsPerThreadgroup
            limits.maxComputeInvocationsPerWorkgroup = UInt32(min(maxTG.width, 1024))
            limits.maxComputeWorkgroupSizeX = UInt32(min(maxTG.width, 1024))
            limits.maxComputeWorkgroupSizeY = UInt32(min(maxTG.height, 1024))
            limits.maxComputeWorkgroupSizeZ = UInt32(min(maxTG.depth, 64))
            limits.maxComputeWorkgroupsPerDimension = 65535
            limits.maxStorageBuffersInFragmentStage = 8
            limits.maxStorageTexturesInFragmentStage = 8
            limits.maxStorageBuffersInVertexStage = 8
            limits.maxStorageTexturesInVertexStage = 8
            limits.maxImmediateSize = 64
        }
        limits.maxBufferSize = computedMaxBuf
        limits.maxUniformBufferBindingSize = computedMaxBuf
        limits.maxStorageBufferBindingSize = computedMaxBuf
        #if WTF_PLATFORM_IOS_FAMILY_SIMULATOR && arch(arm64)
        limits.minUniformBufferOffsetAlignment = 256
        limits.minStorageBufferOffsetAlignment = 256
        #endif

        var features: [SwiftFeatureName] = [
            .depthClipControl,
            .depth32floatStencil8,
            .indirectFirstInstance,
            .shaderF16,
            .rg11b10ufloatRenderable,
            .bgra8unormStorage,
            .float32Filterable,
            .float32Blendable,
            .clipDistances,
            .dualSourceBlending,
            .float16Renderable,
            .float32Renderable,
            .coreFeaturesAndLimits,
            .textureFormatsTier1,
            .textureFormatsTier2,
            .textureComponentSwizzle,
        ]
        #if WTF_PLATFORM_MAC
        if device.supportsBCTextureCompression {
            features.append(.textureCompressionBc)
            features.append(.textureCompressionBcSliced3d)
        }
        #endif
        if appleGPUFamily >= 3 {
            features.append(.textureCompressionEtc2)
            features.append(.textureCompressionAstc)
            features.append(.textureCompressionAstcSliced3d)
        }
        if appleGPUFamily >= 6 {
            features.append(.primitiveIndex)
            features.append(.subgroups)
        }

        var timestampCounterSet: (any MTLCounterSet)? = nil
        if let counterSets = device.counterSets {
            for cs in counterSets where cs.name == MTLCommonCounterSet.timestamp.rawValue {
                timestampCounterSet = cs
                break
            }
        }
        if timestampCounterSet != nil {
            features.append(.timestampQuery)
        }

        let deviceClassName = NSStringFromClass(type(of: device))
        let isSV = deviceClassName.contains("Debug") || deviceClassName.contains("LegacySV") || deviceClassName.contains("CaptureMTLDevice")

        return SwiftHardwareCapabilities(
            limits: limits,
            features: features,
            featureSet: Set(features),
            appleGPUFamily: appleGPUFamily,
            timestampCounterSet: timestampCounterSet,
            canPresentRGB10A2: appleGPUFamily >= 4,
            supportsShaderValidation: isSV
        )
    }

    static func validateAndMergeLimits(
        requested: SwiftLimitsValues,
        supported: SwiftLimitsValues
    ) -> (limits: SwiftLimitsValues?, error: String?) {
        var out = SwiftLimitsValues()
        func checkMax(_ req: UInt32, _ sup: UInt32, _ def: UInt32, _ name: String) -> (UInt32, String?) {
            if req == 0 { return (def, nil) }
            if req > sup { return (0, "Requested limit \(name) (\(req)) exceeds adapter limit (\(sup))") }
            return (max(req, def), nil)
        }
        func checkMax64(_ req: UInt64, _ sup: UInt64, _ def: UInt64, _ name: String) -> (UInt64, String?) {
            if req == 0 { return (def, nil) }
            if req > sup { return (0, "Requested limit \(name) (\(req)) exceeds adapter limit (\(sup))") }
            return (max(req, def), nil)
        }
        func checkMinAlign(_ req: UInt32, _ sup: UInt32, _ def: UInt32, _ name: String) -> (UInt32, String?) {
            if req == 0 { return (def, nil) }
            if req < sup || (req & (req - 1)) != 0 {
                return (0, "Requested alignment limit \(name) (\(req)) is invalid or below adapter minimum (\(sup))")
            }
            return (min(req, def), nil)
        }

        let d = SwiftLimitsValues()
        var err: String?
        (out.maxTextureDimension1D, err) = checkMax(
            requested.maxTextureDimension1D,
            supported.maxTextureDimension1D,
            d.maxTextureDimension1D,
            "maxTextureDimension1D"
        )
        if let err { return (nil, err) }
        (out.maxTextureDimension2D, err) = checkMax(
            requested.maxTextureDimension2D,
            supported.maxTextureDimension2D,
            d.maxTextureDimension2D,
            "maxTextureDimension2D"
        )
        if let err { return (nil, err) }
        (out.maxTextureDimension3D, err) = checkMax(
            requested.maxTextureDimension3D,
            supported.maxTextureDimension3D,
            d.maxTextureDimension3D,
            "maxTextureDimension3D"
        )
        if let err { return (nil, err) }
        (out.maxTextureArrayLayers, err) = checkMax(
            requested.maxTextureArrayLayers,
            supported.maxTextureArrayLayers,
            d.maxTextureArrayLayers,
            "maxTextureArrayLayers"
        )
        if let err { return (nil, err) }
        (out.maxBindGroups, err) = checkMax(requested.maxBindGroups, supported.maxBindGroups, d.maxBindGroups, "maxBindGroups")
        if let err { return (nil, err) }
        (out.maxBindGroupsPlusVertexBuffers, err) = checkMax(
            requested.maxBindGroupsPlusVertexBuffers,
            supported.maxBindGroupsPlusVertexBuffers,
            d.maxBindGroupsPlusVertexBuffers,
            "maxBindGroupsPlusVertexBuffers"
        )
        if let err { return (nil, err) }
        (out.maxBindingsPerBindGroup, err) = checkMax(
            requested.maxBindingsPerBindGroup,
            supported.maxBindingsPerBindGroup,
            d.maxBindingsPerBindGroup,
            "maxBindingsPerBindGroup"
        )
        if let err { return (nil, err) }
        (out.maxDynamicUniformBuffersPerPipelineLayout, err) = checkMax(
            requested.maxDynamicUniformBuffersPerPipelineLayout,
            supported.maxDynamicUniformBuffersPerPipelineLayout,
            d.maxDynamicUniformBuffersPerPipelineLayout,
            "maxDynamicUniformBuffersPerPipelineLayout"
        )
        if let err { return (nil, err) }
        (out.maxDynamicStorageBuffersPerPipelineLayout, err) = checkMax(
            requested.maxDynamicStorageBuffersPerPipelineLayout,
            supported.maxDynamicStorageBuffersPerPipelineLayout,
            d.maxDynamicStorageBuffersPerPipelineLayout,
            "maxDynamicStorageBuffersPerPipelineLayout"
        )
        if let err { return (nil, err) }
        (out.maxSampledTexturesPerShaderStage, err) = checkMax(
            requested.maxSampledTexturesPerShaderStage,
            supported.maxSampledTexturesPerShaderStage,
            d.maxSampledTexturesPerShaderStage,
            "maxSampledTexturesPerShaderStage"
        )
        if let err { return (nil, err) }
        (out.maxSamplersPerShaderStage, err) = checkMax(
            requested.maxSamplersPerShaderStage,
            supported.maxSamplersPerShaderStage,
            d.maxSamplersPerShaderStage,
            "maxSamplersPerShaderStage"
        )
        if let err { return (nil, err) }
        (out.maxStorageBuffersPerShaderStage, err) = checkMax(
            requested.maxStorageBuffersPerShaderStage,
            supported.maxStorageBuffersPerShaderStage,
            d.maxStorageBuffersPerShaderStage,
            "maxStorageBuffersPerShaderStage"
        )
        if let err { return (nil, err) }
        (out.maxStorageTexturesPerShaderStage, err) = checkMax(
            requested.maxStorageTexturesPerShaderStage,
            supported.maxStorageTexturesPerShaderStage,
            d.maxStorageTexturesPerShaderStage,
            "maxStorageTexturesPerShaderStage"
        )
        if let err { return (nil, err) }
        (out.maxUniformBuffersPerShaderStage, err) = checkMax(
            requested.maxUniformBuffersPerShaderStage,
            supported.maxUniformBuffersPerShaderStage,
            d.maxUniformBuffersPerShaderStage,
            "maxUniformBuffersPerShaderStage"
        )
        if let err { return (nil, err) }
        (out.maxUniformBufferBindingSize, err) = checkMax64(
            requested.maxUniformBufferBindingSize,
            supported.maxUniformBufferBindingSize,
            d.maxUniformBufferBindingSize,
            "maxUniformBufferBindingSize"
        )
        if let err { return (nil, err) }
        (out.maxStorageBufferBindingSize, err) = checkMax64(
            requested.maxStorageBufferBindingSize,
            supported.maxStorageBufferBindingSize,
            d.maxStorageBufferBindingSize,
            "maxStorageBufferBindingSize"
        )
        if let err { return (nil, err) }
        (out.minUniformBufferOffsetAlignment, err) = checkMinAlign(
            requested.minUniformBufferOffsetAlignment,
            supported.minUniformBufferOffsetAlignment,
            d.minUniformBufferOffsetAlignment,
            "minUniformBufferOffsetAlignment"
        )
        if let err { return (nil, err) }
        (out.minStorageBufferOffsetAlignment, err) = checkMinAlign(
            requested.minStorageBufferOffsetAlignment,
            supported.minStorageBufferOffsetAlignment,
            d.minStorageBufferOffsetAlignment,
            "minStorageBufferOffsetAlignment"
        )
        if let err { return (nil, err) }
        (out.maxVertexBuffers, err) = checkMax(
            requested.maxVertexBuffers,
            supported.maxVertexBuffers,
            d.maxVertexBuffers,
            "maxVertexBuffers"
        )
        if let err { return (nil, err) }
        (out.maxBufferSize, err) = checkMax64(requested.maxBufferSize, supported.maxBufferSize, d.maxBufferSize, "maxBufferSize")
        if let err { return (nil, err) }
        (out.maxVertexAttributes, err) = checkMax(
            requested.maxVertexAttributes,
            supported.maxVertexAttributes,
            d.maxVertexAttributes,
            "maxVertexAttributes"
        )
        if let err { return (nil, err) }
        (out.maxVertexBufferArrayStride, err) = checkMax(
            requested.maxVertexBufferArrayStride,
            supported.maxVertexBufferArrayStride,
            d.maxVertexBufferArrayStride,
            "maxVertexBufferArrayStride"
        )
        if let err { return (nil, err) }
        (out.maxInterStageShaderVariables, err) = checkMax(
            requested.maxInterStageShaderVariables,
            supported.maxInterStageShaderVariables,
            d.maxInterStageShaderVariables,
            "maxInterStageShaderVariables"
        )
        if let err { return (nil, err) }
        (out.maxColorAttachments, err) = checkMax(
            requested.maxColorAttachments,
            supported.maxColorAttachments,
            d.maxColorAttachments,
            "maxColorAttachments"
        )
        if let err { return (nil, err) }
        (out.maxColorAttachmentBytesPerSample, err) = checkMax(
            requested.maxColorAttachmentBytesPerSample,
            supported.maxColorAttachmentBytesPerSample,
            d.maxColorAttachmentBytesPerSample,
            "maxColorAttachmentBytesPerSample"
        )
        if let err { return (nil, err) }
        (out.maxComputeWorkgroupStorageSize, err) = checkMax(
            requested.maxComputeWorkgroupStorageSize,
            supported.maxComputeWorkgroupStorageSize,
            d.maxComputeWorkgroupStorageSize,
            "maxComputeWorkgroupStorageSize"
        )
        if let err { return (nil, err) }
        (out.maxComputeInvocationsPerWorkgroup, err) = checkMax(
            requested.maxComputeInvocationsPerWorkgroup,
            supported.maxComputeInvocationsPerWorkgroup,
            d.maxComputeInvocationsPerWorkgroup,
            "maxComputeInvocationsPerWorkgroup"
        )
        if let err { return (nil, err) }
        (out.maxComputeWorkgroupSizeX, err) = checkMax(
            requested.maxComputeWorkgroupSizeX,
            supported.maxComputeWorkgroupSizeX,
            d.maxComputeWorkgroupSizeX,
            "maxComputeWorkgroupSizeX"
        )
        if let err { return (nil, err) }
        (out.maxComputeWorkgroupSizeY, err) = checkMax(
            requested.maxComputeWorkgroupSizeY,
            supported.maxComputeWorkgroupSizeY,
            d.maxComputeWorkgroupSizeY,
            "maxComputeWorkgroupSizeY"
        )
        if let err { return (nil, err) }
        (out.maxComputeWorkgroupSizeZ, err) = checkMax(
            requested.maxComputeWorkgroupSizeZ,
            supported.maxComputeWorkgroupSizeZ,
            d.maxComputeWorkgroupSizeZ,
            "maxComputeWorkgroupSizeZ"
        )
        if let err { return (nil, err) }
        (out.maxComputeWorkgroupsPerDimension, err) = checkMax(
            requested.maxComputeWorkgroupsPerDimension,
            supported.maxComputeWorkgroupsPerDimension,
            d.maxComputeWorkgroupsPerDimension,
            "maxComputeWorkgroupsPerDimension"
        )
        if let err { return (nil, err) }
        (out.maxStorageBuffersInFragmentStage, err) = checkMax(
            requested.maxStorageBuffersInFragmentStage,
            supported.maxStorageBuffersInFragmentStage,
            d.maxStorageBuffersInFragmentStage,
            "maxStorageBuffersInFragmentStage"
        )
        if let err { return (nil, err) }
        (out.maxStorageTexturesInFragmentStage, err) = checkMax(
            requested.maxStorageTexturesInFragmentStage,
            supported.maxStorageTexturesInFragmentStage,
            d.maxStorageTexturesInFragmentStage,
            "maxStorageTexturesInFragmentStage"
        )
        if let err { return (nil, err) }
        (out.maxStorageBuffersInVertexStage, err) = checkMax(
            requested.maxStorageBuffersInVertexStage,
            supported.maxStorageBuffersInVertexStage,
            d.maxStorageBuffersInVertexStage,
            "maxStorageBuffersInVertexStage"
        )
        if let err { return (nil, err) }
        (out.maxStorageTexturesInVertexStage, err) = checkMax(
            requested.maxStorageTexturesInVertexStage,
            supported.maxStorageTexturesInVertexStage,
            d.maxStorageTexturesInVertexStage,
            "maxStorageTexturesInVertexStage"
        )
        if let err { return (nil, err) }
        (out.maxImmediateSize, err) = checkMax(
            requested.maxImmediateSize,
            supported.maxImmediateSize,
            d.maxImmediateSize,
            "maxImmediateSize"
        )
        if let err { return (nil, err) }
        return (out, nil)
    }
}
