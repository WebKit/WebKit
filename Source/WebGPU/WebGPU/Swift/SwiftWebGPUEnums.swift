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
internal import Metal

// Raw values match Source/WebGPU/WebGPUCpp.h 1-to-1 and are verified by compile-time static_asserts in WebGPUSwiftAdapter.mm.

enum SwiftAddressMode: UInt8 {
    case clampToEdge = 0
    case `repeat` = 1
    case mirrorRepeat = 2
}

enum SwiftBlendFactor: UInt8 {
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

enum SwiftBlendOperation: UInt8 {
    case add = 0
    case subtract
    case reverseSubtract
    case min
    case max
}

enum SwiftBufferBindingType: UInt8 {
    case uniform = 0
    case storage
    case readOnlyStorage
}

struct SwiftBufferUsage: OptionSet, Sendable {
    let rawValue: UInt16
    static let mapRead = Self(rawValue: 1 << 0)
    static let mapWrite = Self(rawValue: 1 << 1)
    static let copySource = Self(rawValue: 1 << 2)
    static let copyDestination = Self(rawValue: 1 << 3)
    static let index = Self(rawValue: 1 << 4)
    static let vertex = Self(rawValue: 1 << 5)
    static let uniform = Self(rawValue: 1 << 6)
    static let storage = Self(rawValue: 1 << 7)
    static let indirect = Self(rawValue: 1 << 8)
    static let queryResolve = Self(rawValue: 1 << 9)
    static let invalid = Self(rawValue: 1 << 10)
}

enum SwiftCanvasAlphaMode: UInt8 {
    case opaque = 0
    case premultiplied
}

enum SwiftCanvasToneMappingMode: UInt8 {
    case standard = 0
    case extended
}

struct SwiftColorWrite: OptionSet, Sendable {
    let rawValue: UInt8
    static let red = Self(rawValue: 1 << 0)
    static let green = Self(rawValue: 1 << 1)
    static let blue = Self(rawValue: 1 << 2)
    static let alpha = Self(rawValue: 1 << 3)
    static let invalid = Self(rawValue: 1 << 4)
    static let all: Self = [.red, .green, .blue, .alpha]
}

enum SwiftCompareFunction: UInt8 {
    case never = 0
    case less
    case equal
    case lessEqual
    case greater
    case notEqual
    case greaterEqual
    case always
}

enum SwiftCompilationMessageType: UInt8 {
    case error = 0
    case warning
    case info
}

enum SwiftComponentSwizzle: UInt8 {
    case zero = 0
    case one
    case r
    case g
    case b
    case a
}

enum SwiftCullMode: UInt8 {
    case none = 0
    case front
    case back
}

enum SwiftDeviceLostReason: UInt8 {
    case destroyed = 0
    case unknown
}

enum SwiftErrorFilter: UInt8 {
    case outOfMemory = 0
    case validation
    case `internal`
}

enum SwiftErrorType: UInt8 {
    case validation = 0
    case outOfMemory
    case `internal`
}

enum SwiftFeatureName: UInt8, CaseIterable, Hashable, Sendable {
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

enum SwiftFilterMode: UInt8 {
    case nearest = 0
    case linear
}

enum SwiftFrontFace: UInt8 {
    case ccw = 0
    case cw
}

enum SwiftIndexFormat: UInt8 {
    case uint16 = 0
    case uint32
}

enum SwiftLoadOp: UInt8 {
    case load = 0
    case clear
}

struct SwiftMapMode: OptionSet, Sendable {
    let rawValue: UInt8
    static let read = Self(rawValue: 1 << 0)
    static let write = Self(rawValue: 1 << 1)
}

enum SwiftBufferMapState: UInt8 {
    case unmapped = 0
    case pending
    case mapped
}

enum SwiftMipmapFilterMode: UInt8 {
    case nearest = 0
    case linear
}

enum SwiftPipelineErrorReason: UInt8 {
    case validation = 0
    case `internal`
}

enum SwiftPowerPreference: UInt8 {
    case lowPower = 0
    case highPerformance
}

enum SwiftPredefinedColorSpace: UInt8 {
    case srgb = 0
    case srgbLinear
    case displayP3
    case displayP3Linear
}

enum SwiftPrimitiveTopology: UInt8 {
    case pointList = 0
    case lineList
    case lineStrip
    case triangleList
    case triangleStrip
}

enum SwiftQueryType: UInt8 {
    case occlusion = 0
    case timestamp
}

enum SwiftSamplerBindingType: UInt8 {
    case filtering = 0
    case nonFiltering
    case comparison
}

struct SwiftShaderStage: OptionSet, Sendable, Hashable {
    let rawValue: UInt8
    static let vertex = Self(rawValue: 1 << 0)
    static let fragment = Self(rawValue: 1 << 1)
    static let compute = Self(rawValue: 1 << 2)
}

enum SwiftStencilOperation: UInt8 {
    case keep = 0
    case zero
    case replace
    case invert
    case incrementClamp
    case decrementClamp
    case incrementWrap
    case decrementWrap
}

enum SwiftStorageTextureAccess: UInt8 {
    case writeOnly = 0
    case readOnly
    case readWrite
}

enum SwiftStoreOp: UInt8 {
    case store = 0
    case discard
}

enum SwiftTextureAspect: UInt8 {
    case all = 0
    case stencilOnly
    case depthOnly
}

enum SwiftTextureDimension: UInt8 {
    case d1 = 0
    case d2
    case d3
}

enum SwiftTextureFormat: UInt8, CaseIterable, Hashable, Sendable {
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

enum SwiftTextureSampleType: UInt8 {
    case float = 0
    case unfilterableFloat
    case depth
    case sint
    case uint
}

struct SwiftTextureUsage: OptionSet, Sendable {
    let rawValue: UInt8
    static let copySource = Self(rawValue: 1 << 0)
    static let copyDestination = Self(rawValue: 1 << 1)
    static let textureBinding = Self(rawValue: 1 << 2)
    static let storageBinding = Self(rawValue: 1 << 3)
    static let renderAttachment = Self(rawValue: 1 << 4)
    static let transient = Self(rawValue: 1 << 5)
    static let invalid = Self(rawValue: 1 << 6)
}

enum SwiftTextureViewDimension: UInt8 {
    case d1 = 0
    case d2
    case d2Array
    case cube
    case cubeArray
    case d3
}

enum SwiftVertexFormat: UInt8 {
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

enum SwiftVertexStepMode: UInt8 {
    case vertex = 0
    case instance
}

enum SwiftDispatchEventsResult: UInt8 {
    case notNeeded = 0
    case dispatched
    case timedOut
    case failed
}

internal struct SwiftLimitsValues: Sendable {
    var maxTextureDimension1D: UInt32 = 8192
    var maxTextureDimension2D: UInt32 = 8192
    var maxTextureDimension3D: UInt32 = 2048
    var maxTextureArrayLayers: UInt32 = 256
    var maxBindGroups: UInt32 = 4
    var maxBindGroupsPlusVertexBuffers: UInt32 = 24
    var maxBindingsPerBindGroup: UInt32 = 1000
    var maxDynamicUniformBuffersPerPipelineLayout: UInt32 = 8
    var maxDynamicStorageBuffersPerPipelineLayout: UInt32 = 4
    var maxSampledTexturesPerShaderStage: UInt32 = 16
    var maxSamplersPerShaderStage: UInt32 = 16
    var maxStorageBuffersPerShaderStage: UInt32 = 8
    var maxStorageTexturesPerShaderStage: UInt32 = 4
    var maxUniformBuffersPerShaderStage: UInt32 = 12
    var maxUniformBufferBindingSize: UInt64 = 65536
    var maxStorageBufferBindingSize: UInt64 = 134_217_728
    var minUniformBufferOffsetAlignment: UInt32 = 256
    var minStorageBufferOffsetAlignment: UInt32 = 256
    var maxVertexBuffers: UInt32 = 8
    var maxBufferSize: UInt64 = 268_435_456
    var maxVertexAttributes: UInt32 = 16
    var maxVertexBufferArrayStride: UInt32 = 2048
    var maxInterStageShaderVariables: UInt32 = 16
    var maxColorAttachments: UInt32 = 8
    var maxColorAttachmentBytesPerSample: UInt32 = 32
    var maxComputeWorkgroupStorageSize: UInt32 = 16384
    var maxComputeInvocationsPerWorkgroup: UInt32 = 256
    var maxComputeWorkgroupSizeX: UInt32 = 256
    var maxComputeWorkgroupSizeY: UInt32 = 256
    var maxComputeWorkgroupSizeZ: UInt32 = 64
    var maxComputeWorkgroupsPerDimension: UInt32 = 65535
    var maxStorageBuffersInFragmentStage: UInt32 = 8
    var maxStorageTexturesInFragmentStage: UInt32 = 4
    var maxStorageBuffersInVertexStage: UInt32 = 8
    var maxStorageTexturesInVertexStage: UInt32 = 4
    var maxImmediateSize: UInt32 = 64
}

// MARK: - Pure-Swift Descriptor Value Types

internal struct SwiftWebGPUAdapterInfo: Sendable {
    let name: String
    let isFallbackAdapter: Bool
    let subgroupMinSize: UInt32
    let subgroupMaxSize: UInt32
    let hasUnifiedMemory: Bool
}

internal struct SwiftWebGPUCompilationMessage: Sendable {
    let message: String
    let typeRaw: UInt8
    let lineNum: UInt64
    let linePos: UInt64
    let offset: UInt64
    let length: UInt64
}

internal struct SwiftWebGPUShaderCompilationHint {
    let entryPoint: String
    let layout: SwiftWebGPUPipelineLayout
}

internal struct SwiftWebGPUBindGroupLayoutEntryDesc: Sendable {
    let binding: UInt32
    let visibilityRaw: UInt8
    let bindingKind: UInt8 // 0=buffer, 1=sampler, 2=texture, 3=storageTexture, 4=externalTexture, 255=invalid
    let bufferTypeRaw: UInt8
    let hasDynamicOffset: Bool
    let minBindingSize: UInt64
    let samplerTypeRaw: UInt8
    let textureSampleTypeRaw: UInt8
    let viewDimensionRaw: UInt8
    let multisampled: Bool
    let storageAccessRaw: UInt8
    let storageFormatRaw: UInt8
}

internal struct SwiftWebGPUBindGroupEntryDesc {
    let binding: UInt32
    let resourceKind: UInt8 // 0=buffer, 1=sampler, 2=textureView, 3=texture, 4=externalTexture
    let buffer: SwiftWebGPUBuffer?
    let bufferOffset: UInt64
    let hasBufferSize: Bool
    let bufferSize: UInt64
    let sampler: SwiftWebGPUSampler?
    let textureView: SwiftWebGPUTextureView?
    let texture: SwiftWebGPUTexture?
    let externalTexture: SwiftWebGPUExternalTexture?
}

internal struct SwiftWebGPUConstantEntryDesc: Sendable {
    let key: String
    let value: Double
}

internal struct SwiftWebGPUVertexAttributeDesc: Sendable {
    let formatRaw: UInt8
    let offset: UInt64
    let shaderLocation: UInt32
}

internal struct SwiftWebGPUVertexBufferLayoutDesc: Sendable {
    let present: Bool
    let arrayStride: UInt64
    let stepModeRaw: UInt8
    let attributes: [SwiftWebGPUVertexAttributeDesc]
}

internal struct SwiftWebGPUColorTargetDesc: Sendable {
    let present: Bool
    let formatRaw: UInt8
    let writeMaskRaw: UInt8
    let hasBlend: Bool
    let colorOpRaw: UInt8
    let colorSrcRaw: UInt8
    let colorDstRaw: UInt8
    let alphaOpRaw: UInt8
    let alphaSrcRaw: UInt8
    let alphaDstRaw: UInt8
}

internal struct SwiftWebGPUDepthStencilDesc: Sendable {
    let formatRaw: UInt8
    let hasDepthWriteEnabled: Bool
    let depthWriteEnabled: Bool
    let hasDepthCompare: Bool
    let depthCompareRaw: UInt8
    let stencilFrontCompareRaw: UInt8
    let stencilFrontFailOpRaw: UInt8
    let stencilFrontDepthFailOpRaw: UInt8
    let stencilFrontPassOpRaw: UInt8
    let stencilBackCompareRaw: UInt8
    let stencilBackFailOpRaw: UInt8
    let stencilBackDepthFailOpRaw: UInt8
    let stencilBackPassOpRaw: UInt8
    let stencilReadMask: UInt32
    let stencilWriteMask: UInt32
    let depthBias: Int32
    let depthBiasSlopeScale: Float
    let depthBiasClamp: Float
}

internal struct SwiftWebGPURenderPassColorAttachmentDesc {
    let present: Bool
    let view: SwiftWebGPUTextureView?
    let texture: SwiftWebGPUTexture?
    let hasDepthSlice: Bool
    let depthSlice: UInt32
    let resolveView: SwiftWebGPUTextureView?
    let resolveTexture: SwiftWebGPUTexture?
    let clearR: Double
    let clearG: Double
    let clearB: Double
    let clearA: Double
    let loadOpRaw: UInt8
    let storeOpRaw: UInt8
}

internal struct SwiftWebGPURenderPassDepthStencilAttachmentDesc {
    let view: SwiftWebGPUTextureView?
    let texture: SwiftWebGPUTexture?
    let depthClearValue: Float
    let hasDepthLoadOp: Bool
    let depthLoadOpRaw: UInt8
    let hasDepthStoreOp: Bool
    let depthStoreOpRaw: UInt8
    let depthReadOnly: Bool
    let stencilClearValue: UInt32
    let hasStencilLoadOp: Bool
    let stencilLoadOpRaw: UInt8
    let hasStencilStoreOp: Bool
    let stencilStoreOpRaw: UInt8
    let stencilReadOnly: Bool
}
