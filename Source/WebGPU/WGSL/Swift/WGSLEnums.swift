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

/// Source location within a WGSL shader string.
public struct SourcePosition: Equatable, Hashable, Sendable {
    /// 1-based line number.
    public var line: UInt32
    /// 0-based column offset within the line.
    public var lineOffset: UInt32
    /// 0-based code-unit offset from the start of the shader.
    public var offset: UInt32

    /// Zeroed position sentinel.
    public static let zero = SourcePosition(line: 0, lineOffset: 0, offset: 0)
    /// Starting position of a shader file.
    public static let start = SourcePosition(line: 1, lineOffset: 0, offset: 0)

    /// Creates a source position.
    public init(line: UInt32, lineOffset: UInt32, offset: UInt32) {
        self.line = line
        self.lineOffset = lineOffset
        self.offset = offset
    }
}

/// Source range within a WGSL shader string.
public struct SourceSpan: Equatable, Hashable, Sendable {
    /// 1-based line number of the start of the span.
    public var line: UInt32
    /// 0-based column offset within the starting line.
    public var lineOffset: UInt32
    /// 0-based code-unit offset from the start of the shader.
    public var offset: UInt32
    /// Length of the span in code units.
    public var length: UInt32

    /// Empty source span sentinel.
    public static let empty = SourceSpan(line: 0, lineOffset: 0, offset: 0, length: 0)

    /// Creates a source span from explicit line, column, offset, and length.
    public init(line: UInt32, lineOffset: UInt32, offset: UInt32, length: UInt32) {
        self.line = line
        self.lineOffset = lineOffset
        self.offset = offset
        self.length = length
    }

    /// Creates a source span from start and end positions.
    public init(start: SourcePosition, end: SourcePosition) {
        self.line = start.line
        self.lineOffset = start.lineOffset
        self.offset = start.offset
        self.length = end.offset >= start.offset ? end.offset - start.offset : 0
    }
}

/// Compiler diagnostic error or warning message with source span.
public struct CompilationMessage: Error, Equatable, Sendable {
    /// Human-readable diagnostic text.
    public var message: String
    /// Source span associated with the diagnostic.
    public var span: SourceSpan

    /// Creates a compilation message.
    public init(_ message: String, _ span: SourceSpan) {
        self.message = message
        self.span = span
    }
}

/// Diagnostic collection returned when WGSL static checking fails.
public struct FailedCheck: Sendable {
    /// Compilation errors encountered.
    public var errors: [CompilationMessage]
    /// Compilation warnings encountered before failure.
    public var warnings: [CompilationMessage]

    /// Creates a failed check result from lists of errors and warnings.
    public init(errors: [CompilationMessage] = [], warnings: [CompilationMessage] = []) {
        self.errors = errors
        self.warnings = warnings
    }

    /// Creates a failed check result from a single error and optional warnings.
    public init(error: CompilationMessage, warnings: [CompilationMessage] = []) {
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

/// WGSL storage texture texel format.
public enum TexelFormat: UInt8, CaseIterable, Hashable, Sendable {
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

/// WGSL `@interpolate` type qualifier.
public enum InterpolationType: UInt8, Hashable, Sendable {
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

/// WGSL `@interpolate` sampling qualifier.
public enum InterpolationSampling: UInt8, Hashable, Sendable {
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

/// WGSL `@interpolate(type, sampling)` attribute value.
public struct Interpolation: Equatable, Hashable, Sendable {
    /// Interpolation type.
    public var type: InterpolationType
    /// Interpolation sampling mode.
    public var sampling: InterpolationSampling

    /// Creates an interpolation attribute value.
    public init(type: InterpolationType, sampling: InterpolationSampling) {
        self.type = type
        self.sampling = sampling
    }
}

/// WGSL pipeline shader stage.
public enum ShaderStage: UInt8, Hashable, Sendable {
    case vertex = 1 // 1 << 0
    case fragment = 2 // 1 << 1
    case compute = 4 // 1 << 2

    /// Lowercase WGSL stage attribute name.
    public var name: String {
        switch self {
        case .vertex: "vertex"
        case .fragment: "fragment"
        case .compute: "compute"
        }
    }
}

/// Bitset of WGSL shader stages.
public struct ShaderStageSet: OptionSet, Hashable, Sendable {
    /// Underlying stage bitmask.
    public let rawValue: UInt8

    /// Creates a shader stage bitset from a raw bitmask.
    public init(rawValue: UInt8) {
        self.rawValue = rawValue
    }

    /// Vertex shader stage bit.
    public static let vertex = ShaderStageSet(rawValue: ShaderStage.vertex.rawValue)
    /// Fragment shader stage bit.
    public static let fragment = ShaderStageSet(rawValue: ShaderStage.fragment.rawValue)
    /// Compute shader stage bit.
    public static let compute = ShaderStageSet(rawValue: ShaderStage.compute.rawValue)
    /// All shader stages.
    public static let all: ShaderStageSet = [.vertex, .fragment, .compute]

    /// Returns whether the set includes `stage`.
    public func contains(_ stage: ShaderStage) -> Bool {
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

/// WGSL `enable` extension identifier.
public enum Extension: UInt8, CaseIterable, Hashable, Sendable {
    case clipDistances = 1 // 1 << 0
    case f16 = 2 // 1 << 1
    case primitiveIndex = 4 // 1 << 2
    case subgroups = 8 // 1 << 3
    case dualSourceBlending = 16 // 1 << 4

    /// WGSL extension spelling.
    public var name: String {
        switch self {
        case .clipDistances: "clip_distances"
        case .dualSourceBlending: "dual_source_blending"
        case .f16: "f16"
        case .primitiveIndex: "primitive_index"
        case .subgroups: "subgroups"
        }
    }

    /// Corresponding WebGPU feature name.
    public var webGPUFeatureName: String {
        switch self {
        case .clipDistances: "clip-distances"
        case .dualSourceBlending: "dual-source-blending"
        case .f16: "shader-f16"
        case .primitiveIndex: "primitive-index"
        case .subgroups: "subgroups"
        }
    }

    /// Parses a WGSL extension name.
    public static func parse(_ s: String) -> Extension? {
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

/// Bitset of enabled or supported WGSL extensions.
public struct ExtensionSet: OptionSet, Hashable, Sendable {
    /// Underlying extension bitmask.
    public var rawValue: UInt8

    /// Creates an extension set from a raw bitmask.
    public init(rawValue: UInt8) {
        self.rawValue = rawValue
    }

    /// `clip_distances` extension bit.
    public static let clipDistances = ExtensionSet(rawValue: Extension.clipDistances.rawValue)
    /// `f16` extension bit.
    public static let f16 = ExtensionSet(rawValue: Extension.f16.rawValue)
    /// `primitive_index` extension bit.
    public static let primitiveIndex = ExtensionSet(rawValue: Extension.primitiveIndex.rawValue)
    /// `subgroups` extension bit.
    public static let subgroups = ExtensionSet(rawValue: Extension.subgroups.rawValue)
    /// `dual_source_blending` extension bit.
    public static let dualSourceBlending = ExtensionSet(rawValue: Extension.dualSourceBlending.rawValue)

    /// Returns whether `ext` is present in this set.
    public func contains(_ ext: Extension) -> Bool {
        (rawValue & ext.rawValue) != 0
    }

    /// Inserts `ext` into this set.
    public mutating func insert(_ ext: Extension) {
        rawValue |= ext.rawValue
    }

    /// Ordered list of extensions contained in this set.
    public var extensions: [Extension] {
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

/// Device limits and feature configuration for WGSL static checking.
public struct WGSLConfiguration: Hashable, Sendable {
    /// Maximum buffer + vertex buffer slots for the vertex stage.
    public var maxBuffersPlusVertexBuffersForVertexStage: UInt32
    /// Maximum buffer slots for the fragment stage.
    public var maxBuffersForFragmentStage: UInt32
    /// Maximum buffer slots for the compute stage.
    public var maxBuffersForComputeStage: UInt32
    /// Maximum combined workgroup storage size in bytes.
    public var maximumCombinedWorkgroupVariablesSize: UInt32
    /// Optional legacy feature-name set.
    public var supportedFeatures: Set<String>
    /// Optional precomputed extension bitset.
    public var supportedExtensions: ExtensionSet?

    /// Creates a WGSL compiler configuration.
    public init(
        maxBuffersPlusVertexBuffersForVertexStage: UInt32 = 8,
        maxBuffersForFragmentStage: UInt32 = 8,
        maxBuffersForComputeStage: UInt32 = 8,
        maximumCombinedWorkgroupVariablesSize: UInt32 = 16384,
        supportedFeatures: Set<String> = [],
        supportedExtensions: ExtensionSet? = nil
    ) {
        self.maxBuffersPlusVertexBuffersForVertexStage = maxBuffersPlusVertexBuffersForVertexStage
        self.maxBuffersForFragmentStage = maxBuffersForFragmentStage
        self.maxBuffersForComputeStage = maxBuffersForComputeStage
        self.maximumCombinedWorkgroupVariablesSize = maximumCombinedWorkgroupVariablesSize
        self.supportedFeatures = supportedFeatures
        self.supportedExtensions = supportedExtensions
    }

    /// Returns the buffer limit for `stage`.
    public func buffersForStage(_ stage: ShaderStage) -> UInt32 {
        switch stage {
        case .compute: maxBuffersForComputeStage
        case .vertex: maxBuffersPlusVertexBuffersForVertexStage
        case .fragment: maxBuffersForFragmentStage
        }
    }
}

/// Target Metal device state controlling code generation.
public struct WGSLDeviceState: Hashable, Sendable {
    /// Apple GPU family number.
    public var appleGPUFamily: UInt32
    /// Whether Metal shader validation is active.
    public var shaderValidationEnabled: Bool
    /// Whether invariant position output is required.
    public var usesInvariant: Bool
    /// Whether fragment sample-mask application is required.
    public var applySampleMask: Bool

    /// Creates a Metal device codegen state.
    public init(
        appleGPUFamily: UInt32 = 4,
        shaderValidationEnabled: Bool = false,
        usesInvariant: Bool = false,
        applySampleMask: Bool = false
    ) {
        self.appleGPUFamily = appleGPUFamily
        self.shaderValidationEnabled = shaderValidationEnabled
        self.usesInvariant = usesInvariant
        self.applySampleMask = applySampleMask
    }
}

/// WGSL buffer binding access kind.
public enum WGSLBufferBindingType: UInt8, Hashable, Sendable {
    case uniform = 0
    case storage = 1
    case readOnlyStorage = 2
}

/// Buffer binding layout descriptor.
public struct WGSLBufferBindingLayout: Hashable, Sendable {
    /// Buffer binding access type.
    public var type: WGSLBufferBindingType
    /// Whether this binding uses a dynamic offset.
    public var hasDynamicOffset: Bool
    /// Minimum buffer binding size in bytes.
    public var minBindingSize: UInt64

    /// Creates a buffer binding layout.
    public init(type: WGSLBufferBindingType, hasDynamicOffset: Bool, minBindingSize: UInt64) {
        self.type = type
        self.hasDynamicOffset = hasDynamicOffset
        self.minBindingSize = minBindingSize
    }
}

/// WGSL sampler binding kind.
public enum WGSLSamplerBindingType: UInt8, Hashable, Sendable {
    case filtering = 0
    case nonFiltering = 1
    case comparison = 2
}

/// Sampler binding layout descriptor.
public struct WGSLSamplerBindingLayout: Hashable, Sendable {
    /// Sampler binding type.
    public var type: WGSLSamplerBindingType

    /// Creates a sampler binding layout.
    public init(type: WGSLSamplerBindingType) {
        self.type = type
    }
}

/// WGSL sampled texture element kind.
public enum WGSLTextureSampleType: UInt8, Hashable, Sendable {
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

/// WGSL texture view dimensionality.
public enum WGSLTextureViewDimension: UInt8, Hashable, Sendable {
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

/// Sampled texture binding layout descriptor.
public struct WGSLTextureBindingLayout: Hashable, Sendable {
    /// Texture sample type.
    public var sampleType: WGSLTextureSampleType
    /// Texture view dimension.
    public var viewDimension: WGSLTextureViewDimension
    /// Whether the texture is multisampled.
    public var multisampled: Bool

    /// Creates a texture binding layout.
    public init(sampleType: WGSLTextureSampleType, viewDimension: WGSLTextureViewDimension, multisampled: Bool) {
        self.sampleType = sampleType
        self.viewDimension = viewDimension
        self.multisampled = multisampled
    }
}

/// WGSL storage texture access mode.
public enum WGSLStorageTextureAccess: UInt8, Hashable, Sendable {
    case writeOnly = 0
    case readOnly = 1
    case readWrite = 2
}

/// Storage texture binding layout descriptor.
public struct WGSLStorageTextureBindingLayout: Hashable, Sendable {
    /// Storage texture access mode.
    public var access: WGSLStorageTextureAccess
    /// Storage texture texel format.
    public var format: TexelFormat
    /// Texture view dimension.
    public var viewDimension: WGSLTextureViewDimension

    /// Creates a storage texture binding layout.
    public init(access: WGSLStorageTextureAccess, format: TexelFormat, viewDimension: WGSLTextureViewDimension) {
        self.access = access
        self.format = format
        self.viewDimension = viewDimension
    }
}

/// Resource kind for a single bind group layout entry.
public enum WGSLBindingMember: Hashable, Sendable {
    case buffer(WGSLBufferBindingLayout)
    case sampler(WGSLSamplerBindingLayout)
    case texture(WGSLTextureBindingLayout)
    case storageTexture(WGSLStorageTextureBindingLayout)
    case externalTexture
}

/// Single binding entry within a WGSL bind group layout.
public struct WGSLBindGroupLayoutEntry: Hashable, Sendable {
    /// Shader `@binding(n)` index.
    public var binding: UInt32
    /// Original WebGPU binding index.
    public var webBinding: UInt32
    /// Stages in which this binding is visible.
    public var visibility: ShaderStageSet
    /// Bound resource kind and layout.
    public var bindingMember: WGSLBindingMember
    /// Optional generated Metal argument-buffer field name.
    public var name: String
    /// Vertex stage argument-buffer slot index.
    public var vertexArgumentBufferIndex: UInt32?
    /// Vertex stage runtime-sized array length slot index.
    public var vertexArgumentBufferSizeIndex: UInt32?
    /// Vertex stage dynamic-offset index.
    public var vertexBufferDynamicOffset: UInt32?
    /// Fragment stage argument-buffer slot index.
    public var fragmentArgumentBufferIndex: UInt32?
    /// Fragment stage runtime-sized array length slot index.
    public var fragmentArgumentBufferSizeIndex: UInt32?
    /// Fragment stage dynamic-offset index.
    public var fragmentBufferDynamicOffset: UInt32?
    /// Compute stage argument-buffer slot index.
    public var computeArgumentBufferIndex: UInt32?
    /// Compute stage runtime-sized array length slot index.
    public var computeArgumentBufferSizeIndex: UInt32?
    /// Compute stage dynamic-offset index.
    public var computeBufferDynamicOffset: UInt32?

    /// Creates a bind group layout entry.
    public init(
        binding: UInt32,
        webBinding: UInt32 = 0,
        visibility: ShaderStageSet,
        bindingMember: WGSLBindingMember,
        name: String = "",
        vertexArgumentBufferIndex: UInt32? = nil,
        vertexArgumentBufferSizeIndex: UInt32? = nil,
        vertexBufferDynamicOffset: UInt32? = nil,
        fragmentArgumentBufferIndex: UInt32? = nil,
        fragmentArgumentBufferSizeIndex: UInt32? = nil,
        fragmentBufferDynamicOffset: UInt32? = nil,
        computeArgumentBufferIndex: UInt32? = nil,
        computeArgumentBufferSizeIndex: UInt32? = nil,
        computeBufferDynamicOffset: UInt32? = nil
    ) {
        self.binding = binding
        self.webBinding = webBinding
        self.visibility = visibility
        self.bindingMember = bindingMember
        self.name = name
        self.vertexArgumentBufferIndex = vertexArgumentBufferIndex
        self.vertexArgumentBufferSizeIndex = vertexArgumentBufferSizeIndex
        self.vertexBufferDynamicOffset = vertexBufferDynamicOffset
        self.fragmentArgumentBufferIndex = fragmentArgumentBufferIndex
        self.fragmentArgumentBufferSizeIndex = fragmentArgumentBufferSizeIndex
        self.fragmentBufferDynamicOffset = fragmentBufferDynamicOffset
        self.computeArgumentBufferIndex = computeArgumentBufferIndex
        self.computeArgumentBufferSizeIndex = computeArgumentBufferSizeIndex
        self.computeBufferDynamicOffset = computeBufferDynamicOffset
    }
}

/// Bind group layout descriptor passed to or derived by `WGSLCompiledModule.prepare`.
public struct WGSLBindGroupLayout: Hashable, Sendable {
    /// `@group(n)` index.
    public var group: UInt32
    /// Entries belonging to this bind group.
    public var entries: [WGSLBindGroupLayoutEntry]

    /// Creates a bind group layout.
    public init(group: UInt32, entries: [WGSLBindGroupLayoutEntry]) {
        self.group = group
        self.entries = entries
    }
}

final class WGSLPipelineLayout {
    var bindGroupLayouts: [WGSLBindGroupLayout]
    // Tracks updated minBindingSize for caller write-back: (groupIndex, entryIndex, newMinBindingSize)
    var updatedMinBindingSizes: [(groupIndex: UInt32, entryIndex: UInt32, newMinBindingSize: UInt64)] = []

    init(bindGroupLayouts: [WGSLBindGroupLayout] = []) {
        self.bindGroupLayouts = bindGroupLayouts
    }
}

/// Scalar type of a WGSL pipeline-override constant.
public enum SpecializationConstantType: UInt8, Hashable, Sendable {
    case boolean = 0
    case float = 1
    case int = 2
    case unsigned = 3
    case half = 4
}

/// Metadata for a single WGSL pipeline-override constant.
public struct SpecializationConstantInfo: Hashable, Sendable {
    /// Mangled Metal constant identifier.
    public var mangledName: String
    /// Scalar type of the constant.
    public var type: SpecializationConstantType

    /// Creates a specialization constant metadata entry.
    public init(mangledName: String, type: SpecializationConstantType) {
        self.mangledName = mangledName
        self.type = type
    }
}

/// Stage-specific reflection metadata for a prepared entry point.
public enum TypedEntryPointInfo: Hashable, Sendable {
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
