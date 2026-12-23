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
internal import Metal

// Raw values match Source/WebGPU/WebGPUCpp.h 1-to-1.

public enum SwiftAddressMode: UInt8, Sendable {
    case clampToEdge = 0
    case `repeat` = 1
    case mirrorRepeat = 2
}

public enum SwiftBlendFactor: UInt8, Sendable {
    case zero = 0
    case one
    case src
    case oneMinusSrc
    case srcAlpha
    case oneMinusSrcAlpha
    case dst
    case oneMinusDst
    case dstAlpha
    case oneMinusDstAlpha
    case srcAlphaSaturated
    case constant
    case oneMinusConstant
    case src1
    case oneMinusSrc1
    case src1Alpha
    case oneMinusSrc1Alpha
}

public enum SwiftBlendOperation: UInt8, Sendable {
    case add = 0
    case subtract
    case reverseSubtract
    case min
    case max
}

public enum SwiftBufferBindingType: UInt8, Sendable {
    case uniform = 0
    case storage
    case readOnlyStorage
}

public struct SwiftBufferUsage: OptionSet, Sendable {
    public let rawValue: UInt16
    public init(rawValue: UInt16) { self.rawValue = rawValue }
    public static let mapRead = Self(rawValue: 1 << 0)
    public static let mapWrite = Self(rawValue: 1 << 1)
    public static let copySource = Self(rawValue: 1 << 2)
    public static let copyDestination = Self(rawValue: 1 << 3)
    public static let index = Self(rawValue: 1 << 4)
    public static let vertex = Self(rawValue: 1 << 5)
    public static let uniform = Self(rawValue: 1 << 6)
    public static let storage = Self(rawValue: 1 << 7)
    public static let indirect = Self(rawValue: 1 << 8)
    public static let queryResolve = Self(rawValue: 1 << 9)
    public static let invalid = Self(rawValue: 1 << 10)
}

public enum SwiftCanvasAlphaMode: UInt8, Sendable {
    case opaque = 0
    case premultiplied
}

public enum SwiftCanvasToneMappingMode: UInt8, Sendable {
    case standard = 0
    case extended
}

public struct SwiftColorWrite: OptionSet, Sendable {
    public let rawValue: UInt8
    public init(rawValue: UInt8) { self.rawValue = rawValue }
    public static let red = Self(rawValue: 1 << 0)
    public static let green = Self(rawValue: 1 << 1)
    public static let blue = Self(rawValue: 1 << 2)
    public static let alpha = Self(rawValue: 1 << 3)
    public static let invalid = Self(rawValue: 1 << 4)
    public static let all: Self = [.red, .green, .blue, .alpha]
}

public enum SwiftCompareFunction: UInt8, Sendable {
    case never = 0
    case less
    case equal
    case lessEqual
    case greater
    case notEqual
    case greaterEqual
    case always
}

public enum SwiftCompilationMessageType: UInt8, Sendable {
    case error = 0
    case warning
    case info
}

public enum SwiftComponentSwizzle: UInt8, Sendable {
    case zero = 0
    case one
    case r
    case g
    case b
    case a
}

public enum SwiftCullMode: UInt8, Sendable {
    case none = 0
    case front
    case back
}

public enum SwiftDeviceLostReason: UInt8, Sendable {
    case destroyed = 0
    case unknown
}

public enum SwiftErrorFilter: UInt8, Sendable {
    case outOfMemory = 0
    case validation
    case `internal`
}

public enum SwiftErrorType: UInt8, Sendable {
    case validation = 0
    case outOfMemory
    case `internal`
}

public enum SwiftFeatureName: UInt8, CaseIterable, Hashable, Sendable {
    case depthClipControl = 0
    case depth32floatStencil8
    case textureCompressionBc
    case textureCompressionBcSliced3d
    case textureCompressionEtc2
    case textureCompressionAstc
    case textureCompressionAstcSliced3d
    case timestampQuery
    case indirectFirstInstance
    case shaderF16
    case rg11b10ufloatRenderable
    case bgra8unormStorage
    case float32Filterable
    case float32Blendable
    case clipDistances
    case dualSourceBlending
    case float16Renderable
    case float32Renderable
    case coreFeaturesAndLimits
    case textureFormatsTier1
    case textureFormatsTier2
    case primitiveIndex
    case subgroups
    case textureComponentSwizzle
}

public enum SwiftFilterMode: UInt8, Sendable {
    case nearest = 0
    case linear
}

public enum SwiftFrontFace: UInt8, Sendable {
    case ccw = 0
    case cw
}

public enum SwiftIndexFormat: UInt8, Sendable {
    case uint16 = 0
    case uint32
}

public enum SwiftLoadOp: UInt8, Sendable {
    case load = 0
    case clear
}

public struct SwiftMapMode: OptionSet, Sendable {
    public let rawValue: UInt8
    public init(rawValue: UInt8) { self.rawValue = rawValue }
    public static let read = Self(rawValue: 1 << 0)
    public static let write = Self(rawValue: 1 << 1)
}

public enum SwiftBufferMapState: UInt8, Sendable {
    case unmapped = 0
    case pending
    case mapped
}

public enum SwiftMipmapFilterMode: UInt8, Sendable {
    case nearest = 0
    case linear
}

public enum SwiftPipelineErrorReason: UInt8, Sendable {
    case validation = 0
    case `internal`
}

public enum SwiftPowerPreference: UInt8, Sendable {
    case lowPower = 0
    case highPerformance
}

public enum SwiftPredefinedColorSpace: UInt8, Sendable {
    case srgb = 0
    case srgbLinear
    case displayP3
    case displayP3Linear
}

public enum SwiftPrimitiveTopology: UInt8, Sendable {
    case pointList = 0
    case lineList
    case lineStrip
    case triangleList
    case triangleStrip
}

public enum SwiftQueryType: UInt8, Sendable {
    case occlusion = 0
    case timestamp
}

public enum SwiftSamplerBindingType: UInt8, Sendable {
    case filtering = 0
    case nonFiltering
    case comparison
}

public struct SwiftShaderStage: OptionSet, Sendable, Hashable {
    public let rawValue: UInt8
    public init(rawValue: UInt8) { self.rawValue = rawValue }
    public static let vertex = Self(rawValue: 1 << 0)
    public static let fragment = Self(rawValue: 1 << 1)
    public static let compute = Self(rawValue: 1 << 2)
}

public enum SwiftStencilOperation: UInt8, Sendable {
    case keep = 0
    case zero
    case replace
    case invert
    case incrementClamp
    case decrementClamp
    case incrementWrap
    case decrementWrap
}

public enum SwiftStorageTextureAccess: UInt8, Sendable {
    case writeOnly = 0
    case readOnly
    case readWrite
}

public enum SwiftStoreOp: UInt8, Sendable {
    case store = 0
    case discard
}

public enum SwiftTextureAspect: UInt8, Sendable {
    case all = 0
    case stencilOnly
    case depthOnly
}

public enum SwiftTextureDimension: UInt8, Sendable {
    case d1 = 0
    case d2
    case d3
}

public enum SwiftTextureFormat: UInt8, CaseIterable, Hashable, Sendable {
    case r8unorm = 0
    case r8snorm
    case r8uint
    case r8sint
    case r16unorm
    case r16snorm
    case r16uint
    case r16sint
    case r16float
    case rg8unorm
    case rg8snorm
    case rg8uint
    case rg8sint
    case r32uint
    case r32sint
    case r32float
    case rg16unorm
    case rg16snorm
    case rg16uint
    case rg16sint
    case rg16float
    case rgba8unorm
    case rgba8unormSRGB
    case rgba8snorm
    case rgba8uint
    case rgba8sint
    case bgra8unorm
    case bgra8unormSRGB
    case rgb9e5ufloat
    case rgb10a2uint
    case rgb10a2unorm
    case rg11b10ufloat
    case rg32uint
    case rg32sint
    case rg32float
    case rgba16unorm
    case rgba16snorm
    case rgba16uint
    case rgba16sint
    case rgba16float
    case rgba32uint
    case rgba32sint
    case rgba32float
    case stencil8
    case depth16unorm
    case depth24plus
    case depth24plusStencil8
    case depth32float
    case depth32floatStencil8
    case bc1RgbaUnorm
    case bc1RgbaUnormSRGB
    case bc2RgbaUnorm
    case bc2RgbaUnormSRGB
    case bc3RgbaUnorm
    case bc3RgbaUnormSRGB
    case bc4RUnorm
    case bc4RSnorm
    case bc5RgUnorm
    case bc5RgSnorm
    case bc6hRgbUfloat
    case bc6hRgbFloat
    case bc7RgbaUnorm
    case bc7RgbaUnormSRGB
    case etc2Rgb8unorm
    case etc2Rgb8unormSRGB
    case etc2Rgb8a1unorm
    case etc2Rgb8a1unormSRGB
    case etc2Rgba8unorm
    case etc2Rgba8unormSRGB
    case eacR11unorm
    case eacR11snorm
    case eacRg11unorm
    case eacRg11snorm
    case astc4x4Unorm
    case astc4x4UnormSRGB
    case astc5x4Unorm
    case astc5x4UnormSRGB
    case astc5x5Unorm
    case astc5x5UnormSRGB
    case astc6x5Unorm
    case astc6x5UnormSRGB
    case astc6x6Unorm
    case astc6x6UnormSRGB
    case astc8x5Unorm
    case astc8x5UnormSRGB
    case astc8x6Unorm
    case astc8x6UnormSRGB
    case astc8x8Unorm
    case astc8x8UnormSRGB
    case astc10x5Unorm
    case astc10x5UnormSRGB
    case astc10x6Unorm
    case astc10x6UnormSRGB
    case astc10x8Unorm
    case astc10x8UnormSRGB
    case astc10x10Unorm
    case astc10x10UnormSRGB
    case astc12x10Unorm
    case astc12x10UnormSRGB
    case astc12x12Unorm
    case astc12x12UnormSRGB
}

public enum SwiftTextureSampleType: UInt8, Sendable {
    case float = 0
    case unfilterableFloat
    case depth
    case sint
    case uint
}

public struct SwiftTextureUsage: OptionSet, Sendable {
    public let rawValue: UInt8
    public init(rawValue: UInt8) { self.rawValue = rawValue }
    public static let copySource = Self(rawValue: 1 << 0)
    public static let copyDestination = Self(rawValue: 1 << 1)
    public static let textureBinding = Self(rawValue: 1 << 2)
    public static let storageBinding = Self(rawValue: 1 << 3)
    public static let renderAttachment = Self(rawValue: 1 << 4)
    public static let transient = Self(rawValue: 1 << 5)
    public static let invalid = Self(rawValue: 1 << 6)
}

public enum SwiftTextureViewDimension: UInt8, Sendable {
    case d1 = 0
    case d2
    case d2Array
    case cube
    case cubeArray
    case d3
}

public enum SwiftVertexFormat: UInt8, Sendable {
    case uint8 = 0
    case uint8x2
    case uint8x4
    case sint8
    case sint8x2
    case sint8x4
    case unorm8
    case unorm8x2
    case unorm8x4
    case snorm8
    case snorm8x2
    case snorm8x4
    case uint16
    case uint16x2
    case uint16x4
    case sint16
    case sint16x2
    case sint16x4
    case unorm16
    case unorm16x2
    case unorm16x4
    case snorm16
    case snorm16x2
    case snorm16x4
    case float16
    case float16x2
    case float16x4
    case float32
    case float32x2
    case float32x3
    case float32x4
    case uint32
    case uint32x2
    case uint32x3
    case uint32x4
    case sint32
    case sint32x2
    case sint32x3
    case sint32x4
    case snorm1010102
    case unorm1010102
    case unorm8x4Bgra
}

public enum SwiftVertexStepMode: UInt8, Sendable {
    case vertex = 0
    case instance
}

public enum SwiftDispatchEventsResult: UInt8, Sendable {
    case notNeeded = 0
    case dispatched
    case timedOut
    case failed
}

public struct SwiftLimitsValues: Sendable {
    public var maxTextureDimension1D: UInt32 = 8192
    public var maxTextureDimension2D: UInt32 = 8192
    public var maxTextureDimension3D: UInt32 = 2048
    public var maxTextureArrayLayers: UInt32 = 256
    public var maxBindGroups: UInt32 = 4
    public var maxBindGroupsPlusVertexBuffers: UInt32 = 24
    public var maxBindingsPerBindGroup: UInt32 = 1000
    public var maxDynamicUniformBuffersPerPipelineLayout: UInt32 = 8
    public var maxDynamicStorageBuffersPerPipelineLayout: UInt32 = 4
    public var maxSampledTexturesPerShaderStage: UInt32 = 16
    public var maxSamplersPerShaderStage: UInt32 = 16
    public var maxStorageBuffersPerShaderStage: UInt32 = 8
    public var maxStorageTexturesPerShaderStage: UInt32 = 4
    public var maxUniformBuffersPerShaderStage: UInt32 = 12
    public var maxUniformBufferBindingSize: UInt64 = 65536
    public var maxStorageBufferBindingSize: UInt64 = 134_217_728
    public var minUniformBufferOffsetAlignment: UInt32 = 256
    public var minStorageBufferOffsetAlignment: UInt32 = 256
    public var maxVertexBuffers: UInt32 = 8
    public var maxBufferSize: UInt64 = 268_435_456
    public var maxVertexAttributes: UInt32 = 16
    public var maxVertexBufferArrayStride: UInt32 = 2048
    public var maxInterStageShaderVariables: UInt32 = 16
    public var maxColorAttachments: UInt32 = 8
    public var maxColorAttachmentBytesPerSample: UInt32 = 32
    public var maxComputeWorkgroupStorageSize: UInt32 = 16384
    public var maxComputeInvocationsPerWorkgroup: UInt32 = 256
    public var maxComputeWorkgroupSizeX: UInt32 = 256
    public var maxComputeWorkgroupSizeY: UInt32 = 256
    public var maxComputeWorkgroupSizeZ: UInt32 = 64
    public var maxComputeWorkgroupsPerDimension: UInt32 = 65535
    public var maxStorageBuffersInFragmentStage: UInt32 = 8
    public var maxStorageTexturesInFragmentStage: UInt32 = 4
    public var maxStorageBuffersInVertexStage: UInt32 = 8
    public var maxStorageTexturesInVertexStage: UInt32 = 4
    public var maxImmediateSize: UInt32 = 64

    public init() {}
}

// MARK: - Pure-Swift Descriptor Value Types

public struct SwiftWebGPUAdapterInfo: Sendable {
    public let name: String
    public let isFallbackAdapter: Bool
    public let subgroupMinSize: UInt32
    public let subgroupMaxSize: UInt32
    public let hasUnifiedMemory: Bool

    public init(
        name: String,
        isFallbackAdapter: Bool,
        subgroupMinSize: UInt32,
        subgroupMaxSize: UInt32,
        hasUnifiedMemory: Bool
    ) {
        self.name = name
        self.isFallbackAdapter = isFallbackAdapter
        self.subgroupMinSize = subgroupMinSize
        self.subgroupMaxSize = subgroupMaxSize
        self.hasUnifiedMemory = hasUnifiedMemory
    }
}

public struct SwiftWebGPUCompilationMessage: Sendable {
    public let message: String
    public let typeRaw: UInt8
    public let lineNum: UInt64
    public let linePos: UInt64
    public let offset: UInt64
    public let length: UInt64

    public init(
        message: String,
        typeRaw: UInt8,
        lineNum: UInt64,
        linePos: UInt64,
        offset: UInt64,
        length: UInt64
    ) {
        self.message = message
        self.typeRaw = typeRaw
        self.lineNum = lineNum
        self.linePos = linePos
        self.offset = offset
        self.length = length
    }
}

public struct SwiftWebGPUShaderCompilationHint: Sendable {
    public let entryPoint: String
    public let layout: SwiftWebGPUPipelineLayout

    public init(entryPoint: String, layout: SwiftWebGPUPipelineLayout) {
        self.entryPoint = entryPoint
        self.layout = layout
    }
}

public struct SwiftWebGPUBindGroupLayoutEntryDesc: Sendable {
    public let binding: UInt32
    public let visibilityRaw: UInt8
    public let bindingKind: UInt8 // 0=buffer, 1=sampler, 2=texture, 3=storageTexture, 4=externalTexture, 255=invalid
    public let bufferTypeRaw: UInt8
    public let hasDynamicOffset: Bool
    public let minBindingSize: UInt64
    public let samplerTypeRaw: UInt8
    public let textureSampleTypeRaw: UInt8
    public let viewDimensionRaw: UInt8
    public let multisampled: Bool
    public let storageAccessRaw: UInt8
    public let storageFormatRaw: UInt8

    public init(
        binding: UInt32,
        visibilityRaw: UInt8,
        bindingKind: UInt8,
        bufferTypeRaw: UInt8,
        hasDynamicOffset: Bool,
        minBindingSize: UInt64,
        samplerTypeRaw: UInt8,
        textureSampleTypeRaw: UInt8,
        viewDimensionRaw: UInt8,
        multisampled: Bool,
        storageAccessRaw: UInt8,
        storageFormatRaw: UInt8
    ) {
        self.binding = binding
        self.visibilityRaw = visibilityRaw
        self.bindingKind = bindingKind
        self.bufferTypeRaw = bufferTypeRaw
        self.hasDynamicOffset = hasDynamicOffset
        self.minBindingSize = minBindingSize
        self.samplerTypeRaw = samplerTypeRaw
        self.textureSampleTypeRaw = textureSampleTypeRaw
        self.viewDimensionRaw = viewDimensionRaw
        self.multisampled = multisampled
        self.storageAccessRaw = storageAccessRaw
        self.storageFormatRaw = storageFormatRaw
    }
}

public struct SwiftWebGPUBindGroupEntryDesc {
    public let binding: UInt32
    public let resourceKind: UInt8 // 0=buffer, 1=sampler, 2=textureView, 3=texture, 4=externalTexture
    public let buffer: SwiftWebGPUBuffer?
    public let bufferOffset: UInt64
    public let hasBufferSize: Bool
    public let bufferSize: UInt64
    public let sampler: SwiftWebGPUSampler?
    public let textureView: SwiftWebGPUTextureView?
    public let texture: SwiftWebGPUTexture?
    public let externalTexture: SwiftWebGPUExternalTexture?

    public init(
        binding: UInt32,
        resourceKind: UInt8,
        buffer: SwiftWebGPUBuffer?,
        bufferOffset: UInt64,
        hasBufferSize: Bool,
        bufferSize: UInt64,
        sampler: SwiftWebGPUSampler?,
        textureView: SwiftWebGPUTextureView?,
        texture: SwiftWebGPUTexture?,
        externalTexture: SwiftWebGPUExternalTexture?
    ) {
        self.binding = binding
        self.resourceKind = resourceKind
        self.buffer = buffer
        self.bufferOffset = bufferOffset
        self.hasBufferSize = hasBufferSize
        self.bufferSize = bufferSize
        self.sampler = sampler
        self.textureView = textureView
        self.texture = texture
        self.externalTexture = externalTexture
    }
}

public struct SwiftWebGPUConstantEntryDesc: Sendable {
    public let key: String
    public let value: Double

    public init(key: String, value: Double) {
        self.key = key
        self.value = value
    }
}

public struct SwiftWebGPUVertexAttributeDesc: Sendable {
    public let formatRaw: UInt8
    public let offset: UInt64
    public let shaderLocation: UInt32

    public init(formatRaw: UInt8, offset: UInt64, shaderLocation: UInt32) {
        self.formatRaw = formatRaw
        self.offset = offset
        self.shaderLocation = shaderLocation
    }
}

public struct SwiftWebGPUVertexBufferLayoutDesc: Sendable {
    public let present: Bool
    public let arrayStride: UInt64
    public let stepModeRaw: UInt8
    public let attributes: [SwiftWebGPUVertexAttributeDesc]

    public init(
        present: Bool,
        arrayStride: UInt64,
        stepModeRaw: UInt8,
        attributes: [SwiftWebGPUVertexAttributeDesc]
    ) {
        self.present = present
        self.arrayStride = arrayStride
        self.stepModeRaw = stepModeRaw
        self.attributes = attributes
    }
}

public struct SwiftWebGPUColorTargetDesc: Sendable {
    public let present: Bool
    public let formatRaw: UInt8
    public let writeMaskRaw: UInt8
    public let hasBlend: Bool
    public let colorOpRaw: UInt8
    public let colorSrcRaw: UInt8
    public let colorDstRaw: UInt8
    public let alphaOpRaw: UInt8
    public let alphaSrcRaw: UInt8
    public let alphaDstRaw: UInt8

    public init(
        present: Bool,
        formatRaw: UInt8,
        writeMaskRaw: UInt8,
        hasBlend: Bool,
        colorOpRaw: UInt8,
        colorSrcRaw: UInt8,
        colorDstRaw: UInt8,
        alphaOpRaw: UInt8,
        alphaSrcRaw: UInt8,
        alphaDstRaw: UInt8
    ) {
        self.present = present
        self.formatRaw = formatRaw
        self.writeMaskRaw = writeMaskRaw
        self.hasBlend = hasBlend
        self.colorOpRaw = colorOpRaw
        self.colorSrcRaw = colorSrcRaw
        self.colorDstRaw = colorDstRaw
        self.alphaOpRaw = alphaOpRaw
        self.alphaSrcRaw = alphaSrcRaw
        self.alphaDstRaw = alphaDstRaw
    }
}

public struct SwiftWebGPUDepthStencilDesc: Sendable {
    public let formatRaw: UInt8
    public let hasDepthWriteEnabled: Bool
    public let depthWriteEnabled: Bool
    public let hasDepthCompare: Bool
    public let depthCompareRaw: UInt8
    public let stencilFrontCompareRaw: UInt8
    public let stencilFrontFailOpRaw: UInt8
    public let stencilFrontDepthFailOpRaw: UInt8
    public let stencilFrontPassOpRaw: UInt8
    public let stencilBackCompareRaw: UInt8
    public let stencilBackFailOpRaw: UInt8
    public let stencilBackDepthFailOpRaw: UInt8
    public let stencilBackPassOpRaw: UInt8
    public let stencilReadMask: UInt32
    public let stencilWriteMask: UInt32
    public let depthBias: Int32
    public let depthBiasSlopeScale: Float
    public let depthBiasClamp: Float

    public init(
        formatRaw: UInt8,
        hasDepthWriteEnabled: Bool,
        depthWriteEnabled: Bool,
        hasDepthCompare: Bool,
        depthCompareRaw: UInt8,
        stencilFrontCompareRaw: UInt8,
        stencilFrontFailOpRaw: UInt8,
        stencilFrontDepthFailOpRaw: UInt8,
        stencilFrontPassOpRaw: UInt8,
        stencilBackCompareRaw: UInt8,
        stencilBackFailOpRaw: UInt8,
        stencilBackDepthFailOpRaw: UInt8,
        stencilBackPassOpRaw: UInt8,
        stencilReadMask: UInt32,
        stencilWriteMask: UInt32,
        depthBias: Int32,
        depthBiasSlopeScale: Float,
        depthBiasClamp: Float
    ) {
        self.formatRaw = formatRaw
        self.hasDepthWriteEnabled = hasDepthWriteEnabled
        self.depthWriteEnabled = depthWriteEnabled
        self.hasDepthCompare = hasDepthCompare
        self.depthCompareRaw = depthCompareRaw
        self.stencilFrontCompareRaw = stencilFrontCompareRaw
        self.stencilFrontFailOpRaw = stencilFrontFailOpRaw
        self.stencilFrontDepthFailOpRaw = stencilFrontDepthFailOpRaw
        self.stencilFrontPassOpRaw = stencilFrontPassOpRaw
        self.stencilBackCompareRaw = stencilBackCompareRaw
        self.stencilBackFailOpRaw = stencilBackFailOpRaw
        self.stencilBackDepthFailOpRaw = stencilBackDepthFailOpRaw
        self.stencilBackPassOpRaw = stencilBackPassOpRaw
        self.stencilReadMask = stencilReadMask
        self.stencilWriteMask = stencilWriteMask
        self.depthBias = depthBias
        self.depthBiasSlopeScale = depthBiasSlopeScale
        self.depthBiasClamp = depthBiasClamp
    }
}

public struct SwiftWebGPURenderPassColorAttachmentDesc {
    public let present: Bool
    public let view: SwiftWebGPUTextureView?
    public let texture: SwiftWebGPUTexture?
    public let hasDepthSlice: Bool
    public let depthSlice: UInt32
    public let resolveView: SwiftWebGPUTextureView?
    public let resolveTexture: SwiftWebGPUTexture?
    public let clearR: Double
    public let clearG: Double
    public let clearB: Double
    public let clearA: Double
    public let loadOpRaw: UInt8
    public let storeOpRaw: UInt8

    public init(
        present: Bool,
        view: SwiftWebGPUTextureView?,
        texture: SwiftWebGPUTexture?,
        hasDepthSlice: Bool,
        depthSlice: UInt32,
        resolveView: SwiftWebGPUTextureView?,
        resolveTexture: SwiftWebGPUTexture?,
        clearR: Double,
        clearG: Double,
        clearB: Double,
        clearA: Double,
        loadOpRaw: UInt8,
        storeOpRaw: UInt8
    ) {
        self.present = present
        self.view = view
        self.texture = texture
        self.hasDepthSlice = hasDepthSlice
        self.depthSlice = depthSlice
        self.resolveView = resolveView
        self.resolveTexture = resolveTexture
        self.clearR = clearR
        self.clearG = clearG
        self.clearB = clearB
        self.clearA = clearA
        self.loadOpRaw = loadOpRaw
        self.storeOpRaw = storeOpRaw
    }
}

public struct SwiftWebGPURenderPassDepthStencilAttachmentDesc {
    public let view: SwiftWebGPUTextureView?
    public let texture: SwiftWebGPUTexture?
    public let depthClearValue: Float
    public let hasDepthLoadOp: Bool
    public let depthLoadOpRaw: UInt8
    public let hasDepthStoreOp: Bool
    public let depthStoreOpRaw: UInt8
    public let depthReadOnly: Bool
    public let stencilClearValue: UInt32
    public let hasStencilLoadOp: Bool
    public let stencilLoadOpRaw: UInt8
    public let hasStencilStoreOp: Bool
    public let stencilStoreOpRaw: UInt8
    public let stencilReadOnly: Bool

    public init(
        view: SwiftWebGPUTextureView?,
        texture: SwiftWebGPUTexture?,
        depthClearValue: Float,
        hasDepthLoadOp: Bool,
        depthLoadOpRaw: UInt8,
        hasDepthStoreOp: Bool,
        depthStoreOpRaw: UInt8,
        depthReadOnly: Bool,
        stencilClearValue: UInt32,
        hasStencilLoadOp: Bool,
        stencilLoadOpRaw: UInt8,
        hasStencilStoreOp: Bool,
        stencilStoreOpRaw: UInt8,
        stencilReadOnly: Bool
    ) {
        self.view = view
        self.texture = texture
        self.depthClearValue = depthClearValue
        self.hasDepthLoadOp = hasDepthLoadOp
        self.depthLoadOpRaw = depthLoadOpRaw
        self.hasDepthStoreOp = hasDepthStoreOp
        self.depthStoreOpRaw = depthStoreOpRaw
        self.depthReadOnly = depthReadOnly
        self.stencilClearValue = stencilClearValue
        self.hasStencilLoadOp = hasStencilLoadOp
        self.stencilLoadOpRaw = stencilLoadOpRaw
        self.hasStencilStoreOp = hasStencilStoreOp
        self.stencilStoreOpRaw = stencilStoreOpRaw
        self.stencilReadOnly = stencilReadOnly
    }
}
