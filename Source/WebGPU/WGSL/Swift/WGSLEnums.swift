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
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

struct SourcePosition: Equatable, Hashable, Sendable {
    var line: UInt32
    var lineOffset: UInt32
    var offset: UInt32

    static let zero = SourcePosition(line: 0, lineOffset: 0, offset: 0)
    static let start = SourcePosition(line: 1, lineOffset: 0, offset: 0)
}

struct SourceSpan: Equatable, Hashable, Sendable {
    var line: UInt32
    var lineOffset: UInt32
    var offset: UInt32
    var length: UInt32

    static let empty = SourceSpan(line: 0, lineOffset: 0, offset: 0, length: 0)

    init(line: UInt32, lineOffset: UInt32, offset: UInt32, length: UInt32) {
        self.line = line
        self.lineOffset = lineOffset
        self.offset = offset
        self.length = length
    }

    init(start: SourcePosition, end: SourcePosition) {
        self.line = start.line
        self.lineOffset = start.lineOffset
        self.offset = start.offset
        self.length = end.offset >= start.offset ? end.offset - start.offset : 0
    }
}

struct CompilationMessage: Error, Equatable, Sendable {
    var message: String
    var span: SourceSpan

    init(_ message: String, _ span: SourceSpan) {
        self.message = message
        self.span = span
    }
}

struct FailedCheck: Sendable {
    var errors: [CompilationMessage]
    var warnings: [CompilationMessage]

    init(errors: [CompilationMessage] = [], warnings: [CompilationMessage] = []) {
        self.errors = errors
        self.warnings = warnings
    }

    init(error: CompilationMessage, warnings: [CompilationMessage] = []) {
        self.errors = [error]
        self.warnings = warnings
    }
}

// MARK: - WGSL Enums (matching WGSL/WGSLEnums.h underlying values)

enum AddressSpace: UInt8, CaseIterable, Hashable, Sendable {
    case function = 0
    case handle = 1
    case immediate = 2
    case `private` = 3
    case storage = 4
    case uniform = 5
    case workgroup = 6

    var name: String {
        switch self {
        case .function: "function"
        case .handle: "handle"
        case .immediate: "immediate"
        case .private: "private"
        case .storage: "storage"
        case .uniform: "uniform"
        case .workgroup: "workgroup"
        }
    }

    static func parse(_ s: String) -> AddressSpace? {
        switch s {
        case "function": .function
        case "handle": .handle
        case "immediate": .immediate
        case "private": .private
        case "storage": .storage
        case "uniform": .uniform
        case "workgroup": .workgroup
        default: nil
        }
    }

    var defaultAccessMode: AccessMode {
        switch self {
        case .function, .private, .workgroup:
            .readWrite
        case .uniform, .storage, .handle, .immediate:
            .read
        }
    }
}

enum AccessMode: UInt8, CaseIterable, Hashable, Sendable {
    case read = 1 // 1 << 0
    case write = 2 // 1 << 1
    case readWrite = 3 // (1 << 1) | (1 << 0)

    var name: String {
        switch self {
        case .read: "read"
        case .write: "write"
        case .readWrite: "read_write"
        }
    }

    static func parse(_ s: String) -> AccessMode? {
        switch s {
        case "read": .read
        case "write": .write
        case "read_write": .readWrite
        default: nil
        }
    }
}

enum TexelFormat: UInt8, CaseIterable, Hashable, Sendable {
    case bgra8unorm = 0
    case r16float
    case r16sint
    case r16snorm
    case r16uint
    case r16unorm
    case r32float
    case r32sint
    case r32uint
    case r8sint
    case r8snorm
    case r8uint
    case r8unorm
    case rg11b10ufloat
    case rg16float
    case rg16sint
    case rg16snorm
    case rg16uint
    case rg16unorm
    case rg32float
    case rg32sint
    case rg32uint
    case rg8sint
    case rg8snorm
    case rg8uint
    case rg8unorm
    case rgb10a2uint
    case rgb10a2unorm
    case rgba16float
    case rgba16sint
    case rgba16snorm
    case rgba16uint
    case rgba16unorm
    case rgba32float
    case rgba32sint
    case rgba32uint
    case rgba8sint
    case rgba8snorm
    case rgba8uint
    case rgba8unorm

    var name: String {
        switch self {
        case .bgra8unorm: "bgra8unorm"
        case .r16float: "r16float"
        case .r16sint: "r16sint"
        case .r16snorm: "r16snorm"
        case .r16uint: "r16uint"
        case .r16unorm: "r16unorm"
        case .r32float: "r32float"
        case .r32sint: "r32sint"
        case .r32uint: "r32uint"
        case .r8sint: "r8sint"
        case .r8snorm: "r8snorm"
        case .r8uint: "r8uint"
        case .r8unorm: "r8unorm"
        case .rg11b10ufloat: "rg11b10ufloat"
        case .rg16float: "rg16float"
        case .rg16sint: "rg16sint"
        case .rg16snorm: "rg16snorm"
        case .rg16uint: "rg16uint"
        case .rg16unorm: "rg16unorm"
        case .rg32float: "rg32float"
        case .rg32sint: "rg32sint"
        case .rg32uint: "rg32uint"
        case .rg8sint: "rg8sint"
        case .rg8snorm: "rg8snorm"
        case .rg8uint: "rg8uint"
        case .rg8unorm: "rg8unorm"
        case .rgb10a2uint: "rgb10a2uint"
        case .rgb10a2unorm: "rgb10a2unorm"
        case .rgba16float: "rgba16float"
        case .rgba16sint: "rgba16sint"
        case .rgba16snorm: "rgba16snorm"
        case .rgba16uint: "rgba16uint"
        case .rgba16unorm: "rgba16unorm"
        case .rgba32float: "rgba32float"
        case .rgba32sint: "rgba32sint"
        case .rgba32uint: "rgba32uint"
        case .rgba8sint: "rgba8sint"
        case .rgba8snorm: "rgba8snorm"
        case .rgba8uint: "rgba8uint"
        case .rgba8unorm: "rgba8unorm"
        }
    }

    private static let byName: [String: TexelFormat] = {
        var dict: [String: TexelFormat] = [:]
        dict.reserveCapacity(TexelFormat.allCases.count)
        for fmt in TexelFormat.allCases {
            dict[fmt.name] = fmt
        }
        return dict
    }()

    static func parse(_ s: String) -> TexelFormat? {
        byName[s]
    }
}

enum InterpolationType: UInt8, Hashable, Sendable {
    case flat = 0
    case linear = 1
    case perspective = 2

    var name: String {
        switch self {
        case .flat: "flat"
        case .linear: "linear"
        case .perspective: "perspective"
        }
    }

    static func parse(_ s: String) -> InterpolationType? {
        switch s {
        case "flat": .flat
        case "linear": .linear
        case "perspective": .perspective
        default: nil
        }
    }
}

enum InterpolationSampling: UInt8, Hashable, Sendable {
    case center = 0
    case centroid = 1
    case either = 2
    case first = 3
    case sample = 4

    var name: String {
        switch self {
        case .center: "center"
        case .centroid: "centroid"
        case .either: "either"
        case .first: "first"
        case .sample: "sample"
        }
    }

    static func parse(_ s: String) -> InterpolationSampling? {
        switch s {
        case "center": .center
        case "centroid": .centroid
        case "either": .either
        case "first": .first
        case "sample": .sample
        default: nil
        }
    }
}

struct Interpolation: Equatable, Hashable, Sendable {
    var type: InterpolationType
    var sampling: InterpolationSampling
}

enum ShaderStage: UInt8, Hashable, Sendable {
    case vertex = 1 // 1 << 0
    case fragment = 2 // 1 << 1
    case compute = 4 // 1 << 2

    var name: String {
        switch self {
        case .vertex: "vertex"
        case .fragment: "fragment"
        case .compute: "compute"
        }
    }
}

struct ShaderStageSet: OptionSet, Hashable, Sendable {
    let rawValue: UInt8

    static let vertex = ShaderStageSet(rawValue: ShaderStage.vertex.rawValue)
    static let fragment = ShaderStageSet(rawValue: ShaderStage.fragment.rawValue)
    static let compute = ShaderStageSet(rawValue: ShaderStage.compute.rawValue)
    static let all: ShaderStageSet = [.vertex, .fragment, .compute]

    func contains(_ stage: ShaderStage) -> Bool {
        (rawValue & stage.rawValue) != 0
    }
}

enum SeverityControl: UInt8, Hashable, Sendable {
    case error = 0
    case info = 1
    case off = 2
    case warning = 3

    var name: String {
        switch self {
        case .error: "error"
        case .info: "info"
        case .off: "off"
        case .warning: "warning"
        }
    }

    static func parse(_ s: String) -> SeverityControl? {
        switch s {
        case "error": .error
        case "info": .info
        case "off": .off
        case "warning": .warning
        default: nil
        }
    }
}

enum TriggeringRule: UInt8, Hashable, Sendable {
    case derivativeUniformity = 0
    case subgroupUniformity = 1

    var name: String {
        switch self {
        case .derivativeUniformity: "derivative_uniformity"
        case .subgroupUniformity: "subgroup_uniformity"
        }
    }

    static func parse(_ s: String) -> TriggeringRule? {
        switch s {
        case "derivative_uniformity": .derivativeUniformity
        case "subgroup_uniformity": .subgroupUniformity
        default: nil
        }
    }
}

enum Builtin: UInt8, CaseIterable, Hashable, Sendable {
    case clipDistances = 0
    case fragDepth
    case frontFacing
    case globalInvocationId
    case globalInvocationIndex
    case instanceIndex
    case localInvocationId
    case localInvocationIndex
    case numSubgroups
    case numWorkgroups
    case position
    case primitiveIndex
    case sampleIndex
    case sampleMask
    case subgroupId
    case subgroupInvocationId
    case subgroupSize
    case threadsPerThreadgroup
    case vertexIndex
    case workgroupId
    case workgroupIndex

    var name: String {
        switch self {
        case .clipDistances: "clip_distances"
        case .fragDepth: "frag_depth"
        case .frontFacing: "front_facing"
        case .globalInvocationId: "global_invocation_id"
        case .globalInvocationIndex: "global_invocation_index"
        case .instanceIndex: "instance_index"
        case .localInvocationId: "local_invocation_id"
        case .localInvocationIndex: "local_invocation_index"
        case .numSubgroups: "num_subgroups"
        case .numWorkgroups: "num_workgroups"
        case .position: "position"
        case .primitiveIndex: "primitive_index"
        case .sampleIndex: "sample_index"
        case .sampleMask: "sample_mask"
        case .subgroupId: "subgroup_id"
        case .subgroupInvocationId: "subgroup_invocation_id"
        case .subgroupSize: "subgroup_size"
        case .threadsPerThreadgroup: "threads_per_threadgroup"
        case .vertexIndex: "vertex_index"
        case .workgroupId: "workgroup_id"
        case .workgroupIndex: "workgroup_index"
        }
    }

    private static let byName: [String: Builtin] = {
        var dict: [String: Builtin] = [:]
        for b in Builtin.allCases {
            dict[b.name] = b
        }
        return dict
    }()

    static func parse(_ s: String) -> Builtin? {
        byName[s]
    }
}

enum DepthMode: UInt8, Hashable, Sendable {
    case any = 0
    case less = 1
    case greater = 2
}

enum Extension: UInt8, CaseIterable, Hashable, Sendable {
    case clipDistances = 1 // 1 << 0
    case f16 = 2 // 1 << 1
    case primitiveIndex = 4 // 1 << 2
    case subgroups = 8 // 1 << 3
    case dualSourceBlending = 16 // 1 << 4

    var name: String {
        switch self {
        case .clipDistances: "clip_distances"
        case .dualSourceBlending: "dual_source_blending"
        case .f16: "f16"
        case .primitiveIndex: "primitive_index"
        case .subgroups: "subgroups"
        }
    }

    var webGPUFeatureName: String {
        switch self {
        case .clipDistances: "clip-distances"
        case .dualSourceBlending: "dual-source-blending"
        case .f16: "shader-f16"
        case .primitiveIndex: "primitive-index"
        case .subgroups: "subgroups"
        }
    }

    static func parse(_ s: String) -> Extension? {
        switch s {
        case "clip_distances": .clipDistances
        case "dual_source_blending": .dualSourceBlending
        case "f16": .f16
        case "primitive_index": .primitiveIndex
        case "subgroups": .subgroups
        default: nil
        }
    }
}

struct ExtensionSet: OptionSet, Hashable, Sendable {
    var rawValue: UInt8

    static let clipDistances = ExtensionSet(rawValue: Extension.clipDistances.rawValue)
    static let f16 = ExtensionSet(rawValue: Extension.f16.rawValue)
    static let primitiveIndex = ExtensionSet(rawValue: Extension.primitiveIndex.rawValue)
    static let subgroups = ExtensionSet(rawValue: Extension.subgroups.rawValue)
    static let dualSourceBlending = ExtensionSet(rawValue: Extension.dualSourceBlending.rawValue)

    func contains(_ ext: Extension) -> Bool {
        (rawValue & ext.rawValue) != 0
    }

    mutating func insert(_ ext: Extension) {
        rawValue |= ext.rawValue
    }

    var extensions: [Extension] {
        // Order matching ENUM_Extension in WGSLEnums.h: ClipDistances, DualSourceBlending, F16, PrimitiveIndex, Subgroups
        let ordered: [Extension] = [.clipDistances, .dualSourceBlending, .f16, .primitiveIndex, .subgroups]
        return ordered.filter { contains($0) }
    }
}

enum LanguageFeature: UInt16, CaseIterable, Hashable, Sendable {
    case packed4x8IntegerDotProduct = 1 // 1 << 0
    case pointerCompositeAccess = 2 // 1 << 1
    case readonlyAndReadwriteStorageTextures = 4 // 1 << 2
    case textureFormatsTier1 = 8 // 1 << 3
    case unrestrictedPointerParameters = 16 // 1 << 4
    case subgroupId = 32 // 1 << 5
    case subgroupUniformity = 64 // 1 << 6
    case fragmentDepth = 128 // 1 << 7
    case linearIndexing = 256 // 1 << 8
    case swizzleAssignment = 512 // 1 << 9
    case textureAndSamplerLet = 1024 // 1 << 10
    case uniformBufferStandardLayout = 2048 // 1 << 11
    case bufferView = 4096 // 1 << 12
    case immediateAddressSpace = 8192 // 1 << 13

    var name: String {
        switch self {
        case .bufferView: "buffer_view"
        case .fragmentDepth: "fragment_depth"
        case .immediateAddressSpace: "immediate_address_space"
        case .linearIndexing: "linear_indexing"
        case .packed4x8IntegerDotProduct: "packed_4x8_integer_dot_product"
        case .pointerCompositeAccess: "pointer_composite_access"
        case .readonlyAndReadwriteStorageTextures: "readonly_and_readwrite_storage_textures"
        case .subgroupId: "subgroup_id"
        case .subgroupUniformity: "subgroup_uniformity"
        case .swizzleAssignment: "swizzle_assignment"
        case .textureAndSamplerLet: "texture_and_sampler_let"
        case .textureFormatsTier1: "texture_formats_tier1"
        case .uniformBufferStandardLayout: "uniform_buffer_standard_layout"
        case .unrestrictedPointerParameters: "unrestricted_pointer_parameters"
        }
    }

    private static let byName: [String: LanguageFeature] = {
        var dict: [String: LanguageFeature] = [:]
        for f in LanguageFeature.allCases {
            dict[f.name] = f
        }
        return dict
    }()

    static func parse(_ s: String) -> LanguageFeature? {
        byName[s]
    }
}

struct LanguageFeatureSet: OptionSet, Hashable, Sendable {
    var rawValue: UInt16

    mutating func insert(_ feature: LanguageFeature) {
        rawValue |= feature.rawValue
    }
}

struct Packing: OptionSet, Hashable, Sendable {
    let rawValue: UInt8

    static let packed = Packing(rawValue: 1 << 0)
    static let unpacked = Packing(rawValue: 1 << 1)
    static let either: Packing = [.packed, .unpacked]

    static let pStruct = Packing(rawValue: 1 << 2)
    static let pArray = Packing(rawValue: 1 << 3)
    static let vec3 = Packing(rawValue: 1 << 4)

    static let packedStruct: Packing = [.packed, .pStruct]
    static let packedArray: Packing = [.packed, .pArray]
    static let packedVec3: Packing = [.packed, .vec3]
}

enum Evaluation: UInt8, Comparable, Hashable, Sendable {
    case constant = 1
    case override = 2
    case runtime = 3

    static func < (lhs: Evaluation, rhs: Evaluation) -> Bool {
        lhs.rawValue < rhs.rawValue
    }

    var name: String {
        switch self {
        case .constant: "constant"
        case .override: "override"
        case .runtime: "runtime"
        }
    }
}

struct Behaviors: OptionSet, Hashable, Sendable {
    let rawValue: UInt8

    static let `return` = Behaviors(rawValue: 1 << 0)
    static let `break` = Behaviors(rawValue: 1 << 1)
    static let `continue` = Behaviors(rawValue: 1 << 2)
    static let next = Behaviors(rawValue: 1 << 3)
}

// MARK: - API / Pipeline Layout / Reflection Types

struct WGSLConfiguration: Hashable, Sendable {
    var maxBuffersPlusVertexBuffersForVertexStage: UInt32 = 8
    var maxBuffersForFragmentStage: UInt32 = 8
    var maxBuffersForComputeStage: UInt32 = 8
    var maximumCombinedWorkgroupVariablesSize: UInt32 = 16384
    var supportedFeatures: Set<String> = []
    var supportedExtensions: ExtensionSet? = nil

    func buffersForStage(_ stage: ShaderStage) -> UInt32 {
        switch stage {
        case .compute: maxBuffersForComputeStage
        case .vertex: maxBuffersPlusVertexBuffersForVertexStage
        case .fragment: maxBuffersForFragmentStage
        }
    }
}

struct WGSLDeviceState: Hashable, Sendable {
    var appleGPUFamily: UInt32 = 4
    var shaderValidationEnabled: Bool = false
    var usesInvariant: Bool = false
    var applySampleMask: Bool = false
}

enum WGSLBufferBindingType: UInt8, Hashable, Sendable {
    case uniform = 0
    case storage = 1
    case readOnlyStorage = 2
}

struct WGSLBufferBindingLayout: Hashable, Sendable {
    var type: WGSLBufferBindingType
    var hasDynamicOffset: Bool
    var minBindingSize: UInt64
}

enum WGSLSamplerBindingType: UInt8, Hashable, Sendable {
    case filtering = 0
    case nonFiltering = 1
    case comparison = 2
}

struct WGSLSamplerBindingLayout: Hashable, Sendable {
    var type: WGSLSamplerBindingType
}

enum WGSLTextureSampleType: UInt8, Hashable, Sendable {
    case float = 0
    case unfilterableFloat = 1
    case depth = 2
    case signedInt = 3
    case unsignedInt = 4

    var diagnosticName: String {
        switch self {
        case .float: "Float"
        case .unfilterableFloat: "UnfilterableFloat"
        case .depth: "Depth"
        case .signedInt: "SignedInt"
        case .unsignedInt: "UnsignedInt"
        }
    }
}

enum WGSLTextureViewDimension: UInt8, Hashable, Sendable {
    case oneDimensional = 0
    case twoDimensional = 1
    case twoDimensionalArray = 2
    case cube = 3
    case cubeArray = 4
    case threeDimensional = 5

    var diagnosticName: String {
        switch self {
        case .oneDimensional: "1d"
        case .twoDimensional: "2d"
        case .twoDimensionalArray: "2d_array"
        case .cube: "cube"
        case .cubeArray: "cube-array"
        case .threeDimensional: "3d"
        }
    }
}

struct WGSLTextureBindingLayout: Hashable, Sendable {
    var sampleType: WGSLTextureSampleType
    var viewDimension: WGSLTextureViewDimension
    var multisampled: Bool
}

enum WGSLStorageTextureAccess: UInt8, Hashable, Sendable {
    case writeOnly = 0
    case readOnly = 1
    case readWrite = 2
}

struct WGSLStorageTextureBindingLayout: Hashable, Sendable {
    var access: WGSLStorageTextureAccess
    var format: TexelFormat
    var viewDimension: WGSLTextureViewDimension
}

enum WGSLBindingMember: Hashable, Sendable {
    case buffer(WGSLBufferBindingLayout)
    case sampler(WGSLSamplerBindingLayout)
    case texture(WGSLTextureBindingLayout)
    case storageTexture(WGSLStorageTextureBindingLayout)
    case externalTexture
}

struct WGSLBindGroupLayoutEntry: Hashable, Sendable {
    var binding: UInt32
    var webBinding: UInt32
    var visibility: ShaderStageSet
    var bindingMember: WGSLBindingMember
    var name: String = ""
    var vertexArgumentBufferIndex: UInt32? = nil
    var vertexArgumentBufferSizeIndex: UInt32? = nil
    var vertexBufferDynamicOffset: UInt32? = nil
    var fragmentArgumentBufferIndex: UInt32? = nil
    var fragmentArgumentBufferSizeIndex: UInt32? = nil
    var fragmentBufferDynamicOffset: UInt32? = nil
    var computeArgumentBufferIndex: UInt32? = nil
    var computeArgumentBufferSizeIndex: UInt32? = nil
    var computeBufferDynamicOffset: UInt32? = nil
}

struct WGSLBindGroupLayout: Hashable, Sendable {
    var group: UInt32
    var entries: [WGSLBindGroupLayoutEntry]
}

final class WGSLPipelineLayout {
    var bindGroupLayouts: [WGSLBindGroupLayout]
    // Tracks updated minBindingSize for caller write-back: (groupIndex, entryIndex, newMinBindingSize)
    var updatedMinBindingSizes: [(groupIndex: UInt32, entryIndex: UInt32, newMinBindingSize: UInt64)] = []

    init(bindGroupLayouts: [WGSLBindGroupLayout] = []) {
        self.bindGroupLayouts = bindGroupLayouts
    }
}

enum SpecializationConstantType: UInt8, Hashable, Sendable {
    case boolean = 0
    case float = 1
    case int = 2
    case unsigned = 3
    case half = 4
}

struct SpecializationConstantInfo {
    var mangledName: String
    var type: SpecializationConstantType
}

enum TypedEntryPointInfo {
    case vertex(invariantIsPresent: Bool)
    case fragment
    case compute(widthExprId: UInt32, heightExprId: UInt32, depthExprId: UInt32)
}

struct EntryPointInformation {
    var originalName: String = ""
    var mangledName: String = ""
    var defaultLayout: WGSLPipelineLayout? = nil
    var specializationConstants: [String: SpecializationConstantInfo] = [:]
    var typedEntryPoint: TypedEntryPointInfo = .fragment
    var sizeForWorkgroupVariables: UInt64 = 0
    var bindingCount: UInt64 = 0
    var requiredImmediateSlots: UInt64 = 0
    var immediateSize: UInt32 = 0
    var usesInvariant: Bool = false
    var usesWorkgroupIndex: Bool = false
    var usesGlobalInvocationIndex: Bool = false
}

func roundUpToMultipleOf(_ alignment: UInt64, _ value: UInt64) -> UInt64 {
    if alignment <= 1 {
        return value
    }
    let remainder = value % alignment
    if remainder == 0 {
        return value
    }
    let (res, overflow) = value.addingReportingOverflow(alignment - remainder)
    return overflow ? UInt64.max : res
}

func roundUpToMultipleOfUInt32(_ alignment: UInt32, _ value: UInt32) -> (value: UInt32, overflowed: Bool) {
    if alignment <= 1 {
        return (value, false)
    }
    let remainder = value % alignment
    if remainder == 0 {
        return (value, false)
    }
    let add = alignment - remainder
    let (res, overflow) = value.addingReportingOverflow(add)
    return (res, overflow)
}

func vertexBufferIndexForBindGroup(_ groupIndex: UInt32, maxIndex: UInt32) -> UInt32 {
    groupIndex > maxIndex ? groupIndex : (maxIndex - groupIndex)
}
