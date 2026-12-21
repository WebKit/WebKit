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

// The Swift WGSL compiler's side of WGSLModule.mm. `WGSL.` names the C++ namespace (an imported declaration shadows
// the module name), so the Swift module's declarations are used unqualified.

private import CxxStdlib
internal import WGSL
import WebGPU_Internal.WGSLInterop

private typealias Interop = WebGPU.WGSLInterop

@_expose(Cxx)
func wgslStaticCheck(
    _ source: borrowing WTF.String,
    _ configuration: WebGPU.WGSLInterop.Configuration,
    _ checkResult: inout WebGPU.WGSLInterop.StaticCheckResult
) -> WGSLShaderModule? {
    let swiftConfiguration = Configuration(
        maxBuffersPlusVertexBuffersForVertexStage: configuration.maxBuffersPlusVertexBuffersForVertexStage,
        maxBuffersForFragmentStage: configuration.maxBuffersForFragmentStage,
        maxBuffersForComputeStage: configuration.maxBuffersForComputeStage,
        maximumCombinedWorkgroupVariablesSize: configuration.maximumCombinedWorkgroupVariablesSize,
        identifierCharacterClasses: icuIdentifierCharacterClasses,
        supportedExtensions: Extensions(rawValue: configuration.supportedExtensions)
    )

    switch staticCheck(makeSourceText(source), configuration: swiftConfiguration) {
    case .failure(let failedCheck):
        for error in failedCheck.errors {
            checkResult.errors.append(consuming: makeMessage(error))
        }
        for warning in failedCheck.warnings {
            checkResult.warnings.append(consuming: makeMessage(warning))
        }
        return nil
    case .success(let module):
        for warning in module.warnings {
            checkResult.warnings.append(consuming: makeMessage(warning))
        }
        for entryPoint in module.entryPoints {
            checkResult.entryPoints.append(consuming: makeEntryPointIO(entryPoint))
        }
        return WGSLShaderModule(module)
    }
}

@_expose(Cxx)
func wgslRecommendedCompileStackSize() -> UInt64 {
    UInt64(CompileThread.recommendedStackSize ?? 0)
}

// Used on one thread at a time; released on any thread.
@_expose(Cxx)
final class WGSLShaderModule {
    private var module: CheckedModule

    fileprivate init(_ module: consuming CheckedModule) {
        self.module = module
    }

    @_expose(Cxx)
    func memoryFootprint() -> Int {
        module.memoryFootprint
    }

    @_expose(Cxx)
    func compile(
        _ entryPoint: borrowing WTF.String,
        _ layout: inout WGSL.PipelineLayout,
        _ hasExplicitLayout: Bool,
        _ constants: borrowing WebGPU.WGSLInterop.PipelineConstants,
        _ appleGPUFamily: UInt32,
        _ shaderValidationEnabled: Bool,
        _ applySampleMask: Bool
    ) -> WebGPU.WGSLInterop.CompilationResult {
        let name = makeName(entryPoint)
        let pipelineConstants = makePipelineConstants(constants)
        let deviceState = DeviceState(
            appleGPUFamily: appleGPUFamily,
            shaderValidationEnabled: shaderValidationEnabled,
            applySampleMask: applySampleMask
        )

        let compilation =
            hasExplicitLayout
            ? module.compileEntryPoint(
                name,
                layout: &layout,
                access: CxxPipelineLayoutAccess.self,
                constants: pipelineConstants,
                deviceState: deviceState
            )
            : module.compileEntryPoint(name, constants: pipelineConstants, deviceState: deviceState)

        var result = Interop.CompilationResult()
        switch compilation {
        case .prepareFailed(let error):
            result.failure = .PrepareFailed
            result.errorMessage = makeWTFString(error.utf16)
        case .entryPointNotFound:
            result.failure = .EntryPointNotFound
        case .invalidPipelineConstant:
            result.failure = .InvalidPipelineConstant
        case .generateFailed(let error):
            result.failure = .GenerateFailed
            result.errorMessage = makeWTFString(error.utf16)
        case .compiled(let information, let library):
            result.failure = .None
            result.entryPoint = makeCompiledEntryPoint(information)
            result.msl = makeWTFString(utf8: library.msl.utf8)
            result.resolvedOverrideCount = UInt64(library.resolvedOverrides.count)
            if information.typedEntryPoint == .compute && information.specializationConstants.count == library.resolvedOverrides.count {
                if let size = module.evaluateWorkgroupSize(entryPoint: name, overrides: library.resolvedOverrides).size {
                    var workgroupSize = Interop.WorkgroupSize()
                    workgroupSize.width = size.width
                    workgroupSize.height = size.height
                    workgroupSize.depth = size.depth
                    result.workgroupSize = .init(workgroupSize)
                }
            }
        }
        return result
    }
}

// MARK: - The explicit layout, read and written in place

private enum CxxPipelineLayoutAccess: PipelineLayoutAccess {
    static func bindGroupLayoutCount(of layout: borrowing WGSL.PipelineLayout) -> Int {
        Interop.bindGroupLayoutCount(layout)
    }

    static func entryCount(of layout: borrowing WGSL.PipelineLayout, bindGroupLayout group: Int) -> Int {
        Interop.entryCount(layout, group)
    }

    static func entry(of layout: borrowing WGSL.PipelineLayout, bindGroupLayout group: Int, index: Int) -> ExplicitBindGroupLayoutEntry {
        ExplicitBindGroupLayoutEntry(
            binding: Interop.entryBinding(layout, group, index),
            visibility: ShaderStages(rawValue: Interop.entryVisibility(layout, group, index)),
            bindingMember: makeBindingMember(layout, group, index),
            vertex: makeStageSlots(Interop.entryStageSlots(layout, group, index, .Vertex)),
            fragment: makeStageSlots(Interop.entryStageSlots(layout, group, index, .Fragment)),
            compute: makeStageSlots(Interop.entryStageSlots(layout, group, index, .Compute))
        )
    }

    static func setMinBindingSize(_ size: UInt64, in layout: inout WGSL.PipelineLayout, bindGroupLayout group: Int, index: Int) {
        Interop.setMinBindingSize(&layout, group, index, size)
    }
}

private func makeStageSlots(_ slots: borrowing Interop.StageSlots) -> StageSlots {
    StageSlots(
        argumentBufferIndex: Optional(fromCxx: slots.argumentBufferIndex),
        argumentBufferSizeIndex: Optional(fromCxx: slots.argumentBufferSizeIndex),
        bufferDynamicOffset: Optional(fromCxx: slots.bufferDynamicOffset)
    )
}

private func makeBindingMember(_ layout: borrowing WGSL.PipelineLayout, _ group: Int, _ index: Int) -> BindingMember {
    switch Interop.entryBindingMemberKind(layout, group, index) {
    case .Buffer:
        let buffer = Interop.entryBufferBinding(layout, group, index)
        let type: BufferBindingType =
            switch buffer.type {
            case .Uniform: .uniform
            case .Storage: .storage
            case .ReadOnlyStorage: .readOnlyStorage
            @unknown default: preconditionFailure("unknown WGSL::BufferBindingType")
            }
        return .buffer(BufferBindingLayout(type: type, hasDynamicOffset: buffer.hasDynamicOffset, minBindingSize: buffer.minBindingSize))
    case .Sampler:
        let type: SamplerBindingType =
            switch Interop.entrySamplerBinding(layout, group, index).type {
            case .Filtering: .filtering
            case .NonFiltering: .nonFiltering
            case .Comparison: .comparison
            @unknown default: preconditionFailure("unknown WGSL::SamplerBindingType")
            }
        return .sampler(type)
    case .Texture:
        let texture = Interop.entryTextureBinding(layout, group, index)
        return .texture(
            TextureBindingLayout(
                sampleType: makeSampleType(texture.sampleType),
                viewDimension: makeViewDimension(texture.viewDimension),
                multisampled: texture.multisampled
            )
        )
    case .StorageTexture:
        let storageTexture = Interop.entryStorageTextureBinding(layout, group, index)
        guard let format = TexelFormat(rawValue: storageTexture.format.rawValue) else {
            preconditionFailure("unknown WGSL::TexelFormat")
        }
        let access: StorageTextureAccess =
            switch storageTexture.access {
            case .WriteOnly: .writeOnly
            case .ReadOnly: .readOnly
            case .ReadWrite: .readWrite
            @unknown default: preconditionFailure("unknown WGSL::StorageTextureAccess")
            }
        return .storageTexture(
            StorageTextureBindingLayout(access: access, format: format, viewDimension: makeViewDimension(storageTexture.viewDimension))
        )
    case .ExternalTexture:
        return .externalTexture
    @unknown default:
        preconditionFailure("unknown WebGPU::WGSLInterop::BindingMemberKind")
    }
}

private func makeSampleType(_ sampleType: WGSL.TextureSampleType) -> TextureSampleType {
    switch sampleType {
    case .Float: .float
    case .UnfilterableFloat: .unfilterableFloat
    case .Depth: .depth
    case .SignedInt: .signedInt
    case .UnsignedInt: .unsignedInt
    @unknown default: preconditionFailure("unknown WGSL::TextureSampleType")
    }
}

private func makeViewDimension(_ viewDimension: WGSL.TextureViewDimension) -> TextureViewDimension {
    switch viewDimension {
    case .OneDimensional: .oneDimensional
    case .TwoDimensional: .twoDimensional
    case .TwoDimensionalArray: .twoDimensionalArray
    case .Cube: .cube
    case .CubeArray: .cubeArray
    case .ThreeDimensional: .threeDimensional
    @unknown default: preconditionFailure("unknown WGSL::TextureViewDimension")
    }
}

// MARK: - Swift values to C++ plain data

private func makeMessage(_ message: CompilationMessage) -> Interop.Message {
    var result = Interop.Message()
    result.message = makeWTFString(message.utf16)
    result.lineNumber = message.span.line
    result.lineOffset = message.span.lineOffset
    result.offset = message.span.offset
    result.length = message.span.length
    return result
}

private func makeStage(_ stage: ShaderStage) -> WGSL.ShaderStage {
    switch stage {
    case .vertex: .Vertex
    case .fragment: .Fragment
    case .compute: .Compute
    }
}

private func makeIOScalar(_ scalar: IOScalar) -> Interop.IOType.Scalar {
    switch scalar {
    case .i32: .I32
    case .u32: .U32
    case .f16: .F16
    case .f32: .F32
    case .bool: .Bool
    case .other: .Other
    }
}

private func makeIOLocation(_ location: IOLocation) -> Interop.IOLocation {
    var result = Interop.IOLocation()
    result.location = location.location
    switch location.type {
    case .missing:
        result.type.shape = .Missing
    case .other:
        result.type.shape = .Other
    case .scalar(let scalar):
        result.type.shape = .Scalar
        result.type.scalar = makeIOScalar(scalar)
        result.type.vectorSize = 1
    case .vector(let scalar, let size):
        result.type.shape = .Vector
        result.type.scalar = makeIOScalar(scalar)
        result.type.vectorSize = size
    }
    if let interpolation = location.interpolation {
        var cxxInterpolation = WGSL.AST.Interpolation()
        cxxInterpolation.type =
            switch interpolation.type {
            case .flat: .Flat
            case .linear: .Linear
            case .perspective: .Perspective
            }
        cxxInterpolation.sampling =
            switch interpolation.sampling {
            case .center: .Center
            case .centroid: .Centroid
            case .either: .Either
            case .first: .First
            case .sample: .Sample
            }
        result.interpolation = .init(cxxInterpolation)
    }
    return result
}

private func makeIOLocations(_ locations: [IOLocation]) -> Interop.IOLocations {
    var result = Interop.IOLocations()
    for location in locations {
        result.append(consuming: makeIOLocation(location))
    }
    return result
}

private func makeEntryPointIO(_ entryPoint: EntryPointIO) -> Interop.EntryPointIO {
    var result = Interop.EntryPointIO()
    result.name = makeWTFString(entryPoint.name.utf16)
    result.stage = makeStage(entryPoint.stage)
    result.stageIn = makeIOLocations(entryPoint.stageIn)
    if let vertexOutputs = entryPoint.vertexOutputs {
        result.vertexOutputs = .init(makeIOLocations(vertexOutputs))
    }
    result.fragmentInputs = makeIOLocations(entryPoint.fragmentInputs)
    if let fragmentOutputs = entryPoint.fragmentOutputs {
        result.fragmentOutputs = .init(makeIOLocations(fragmentOutputs))
    }
    result.usesFrontFacingInInput = entryPoint.usesFrontFacingInInput
    result.usesSampleIndexInInput = entryPoint.usesSampleIndexInInput
    result.usesSampleMaskInInput = entryPoint.usesSampleMaskInInput
    result.usesSampleMaskInOutput = entryPoint.usesSampleMaskInOutput
    result.usesFragDepth = entryPoint.usesFragDepth
    result.usesDualSourceBlending = entryPoint.usesDualSourceBlending
    result.usesPrimitiveIndexInInput = entryPoint.usesPrimitiveIndexInInput
    result.usesSubgroupInvocationIdInInput = entryPoint.usesSubgroupInvocationIdInInput
    result.usesSubgroupSizeInInput = entryPoint.usesSubgroupSizeInInput
    result.clipDistancesCount = entryPoint.clipDistancesCount
    return result
}

private func makeCompiledEntryPoint(_ information: EntryPointInformation) -> Interop.CompiledEntryPoint {
    var result = Interop.CompiledEntryPoint()
    result.originalName = makeWTFString(information.originalName.utf16)
    result.mangledName = makeWTFString(utf8: ContiguousArray(information.mangledName.utf8))
    switch information.typedEntryPoint {
    case .vertex(let invariantIsPresent):
        result.typedEntryPoint = .Vertex
        result.invariantIsPresent = invariantIsPresent
    case .fragment:
        result.typedEntryPoint = .Fragment
    case .compute:
        result.typedEntryPoint = .Compute
    }
    if let defaultLayout = information.defaultLayout {
        result.defaultLayout = .init(makePipelineLayout(defaultLayout))
    }
    for constant in information.specializationConstants {
        var cxxConstant = Interop.SpecializationConstant()
        cxxConstant.key = makeWTFString(constant.key.utf16)
        cxxConstant.type =
            switch constant.type {
            case .boolean: .Boolean
            case .float: .Float
            case .int: .Int
            case .unsigned: .Unsigned
            case .half: .Half
            }
        result.specializationConstants.append(consuming: cxxConstant)
    }
    result.sizeForWorkgroupVariables = information.sizeForWorkgroupVariables
    result.bindingCount = information.bindingCount
    result.requiredImmediateSlots = information.requiredImmediateSlots
    result.immediateSize = information.immediateSize
    result.usesInvariant = information.usesInvariant
    result.usesWorkgroupIndex = information.usesWorkgroupIndex
    result.usesGlobalInvocationIndex = information.usesGlobalInvocationIndex
    return result
}

private func makePipelineLayout(_ layout: PipelineLayout) -> WGSL.PipelineLayout {
    var result = WGSL.PipelineLayout()
    for bindGroupLayout in layout.bindGroupLayouts {
        var entries = Interop.BindGroupLayoutEntries()
        for entry in bindGroupLayout.entries {
            entries.append(consuming: makeBindGroupLayoutEntry(entry))
        }
        Interop.appendBindGroupLayout(&result, bindGroupLayout.group, entries)
    }
    return result
}

private func makeBindGroupLayoutEntry(_ entry: BindGroupLayoutEntry) -> Interop.BindGroupLayoutEntry {
    var result = Interop.BindGroupLayoutEntry()
    result.binding = entry.binding
    result.webBinding = entry.webBinding
    result.visibility = entry.visibility.rawValue
    switch entry.bindingMember {
    case .buffer(let buffer):
        result.kind = .Buffer
        result.buffer.type =
            switch buffer.type {
            case .uniform: .Uniform
            case .storage: .Storage
            case .readOnlyStorage: .ReadOnlyStorage
            }
        result.buffer.hasDynamicOffset = buffer.hasDynamicOffset
        result.buffer.minBindingSize = buffer.minBindingSize
    case .sampler(let type):
        result.kind = .Sampler
        result.sampler.type =
            switch type {
            case .filtering: .Filtering
            case .nonFiltering: .NonFiltering
            case .comparison: .Comparison
            }
    case .texture(let texture):
        result.kind = .Texture
        result.texture.sampleType = makeCxxSampleType(texture.sampleType)
        result.texture.viewDimension = makeCxxViewDimension(texture.viewDimension)
        result.texture.multisampled = texture.multisampled
    case .storageTexture(let storageTexture):
        result.kind = .StorageTexture
        result.storageTexture.access =
            switch storageTexture.access {
            case .writeOnly: .WriteOnly
            case .readOnly: .ReadOnly
            case .readWrite: .ReadWrite
            }
        guard let format = WGSL.TexelFormat(rawValue: storageTexture.format.rawValue) else {
            preconditionFailure("TexelFormat out of sync with WGSL::TexelFormat")
        }
        result.storageTexture.format = format
        result.storageTexture.viewDimension = makeCxxViewDimension(storageTexture.viewDimension)
    case .externalTexture:
        result.kind = .ExternalTexture
    }
    result.name = makeWTFString(utf8: ContiguousArray(entry.name.utf8))
    result.vertex = makeCxxStageSlots(entry.vertex)
    result.fragment = makeCxxStageSlots(entry.fragment)
    result.compute = makeCxxStageSlots(entry.compute)
    return result
}

private func makeCxxStageSlots(_ slots: StageSlots) -> Interop.StageSlots {
    var result = Interop.StageSlots()
    if let index = slots.argumentBufferIndex {
        result.argumentBufferIndex = .init(index)
    }
    if let index = slots.argumentBufferSizeIndex {
        result.argumentBufferSizeIndex = .init(index)
    }
    if let offset = slots.bufferDynamicOffset {
        result.bufferDynamicOffset = .init(offset)
    }
    return result
}

private func makeCxxSampleType(_ sampleType: TextureSampleType) -> WGSL.TextureSampleType {
    switch sampleType {
    case .float: .Float
    case .unfilterableFloat: .UnfilterableFloat
    case .depth: .Depth
    case .signedInt: .SignedInt
    case .unsignedInt: .UnsignedInt
    }
}

private func makeCxxViewDimension(_ viewDimension: TextureViewDimension) -> WGSL.TextureViewDimension {
    switch viewDimension {
    case .oneDimensional: .OneDimensional
    case .twoDimensional: .TwoDimensional
    case .twoDimensionalArray: .TwoDimensionalArray
    case .cube: .Cube
    case .cubeArray: .CubeArray
    case .threeDimensional: .ThreeDimensional
    }
}

private func makePipelineConstants(_ constants: borrowing Interop.PipelineConstants) -> [PipelineConstant] {
    var result: [PipelineConstant] = []
    for index in 0..<constants.size() {
        let entry = Interop.pipelineConstant(constants, index)
        result.append(PipelineConstant(key: makeName(entry.key), value: entry.value))
    }
    return result
}

// MARK: - Identifier classification

// The running OS's ICU XID tables, so that identifiers lex as ICU's u_stringHasBinaryProperty classifies them.
// Built once per process.
private let icuIdentifierCharacterClasses = IdentifierCharacterClasses(
    xidStartRanges: makeIdentifierRanges(xidContinue: false),
    xidContinueRanges: makeIdentifierRanges(xidContinue: true)
)

private func makeIdentifierRanges(xidContinue: Bool) -> [UInt32] {
    let ranges = Interop.icuIdentifierRanges(xidContinue)
    var copy = ContiguousArray<UInt32>(repeating: 0, count: Int(ranges.size()))
    var destination = copy.mutableSpan
    Interop.copyIdentifierRanges(ranges, &destination)
    return Array(copy)
}

// MARK: - Strings

private func makeSourceText(_ string: borrowing WTF.String) -> SourceText {
    let length = Int(string.length())
    if string.is8Bit() {
        var codeUnits = ContiguousArray<UInt8>(repeating: 0, count: length)
        var destination = codeUnits.mutableSpan
        Interop.copyLatin1CodeUnits(string, &destination)
        return SourceText(latin1: codeUnits)
    }
    var codeUnits = ContiguousArray<UInt16>(repeating: 0, count: length)
    var destination = codeUnits.mutableSpan
    Interop.copyUTF16CodeUnits(string, &destination)
    return SourceText(utf16: codeUnits)
}

private func makeName(_ string: borrowing WTF.String) -> Name {
    let length = Int(string.length())
    if string.is8Bit() {
        var codeUnits = ContiguousArray<UInt8>(repeating: 0, count: length)
        var destination = codeUnits.mutableSpan
        Interop.copyLatin1CodeUnits(string, &destination)
        return Name(latin1: codeUnits)
    }
    var codeUnits = ContiguousArray<UInt16>(repeating: 0, count: length)
    var destination = codeUnits.mutableSpan
    Interop.copyUTF16CodeUnits(string, &destination)
    return Name(utf16: codeUnits)
}

private func makeWTFString(_ utf16: ContiguousArray<UInt16>) -> WTF.String {
    Interop.makeStringFromUTF16(utf16.span)
}

private func makeWTFString(utf8 bytes: ContiguousArray<UInt8>) -> WTF.String {
    Interop.makeStringFromUTF8(bytes.span)
}

// MARK: - std::span as Span, before Swift 6.5

#if !compiler(>=6.5)
private func withUnsafeElements<Element, Result>(of span: Span<Element>, _ body: (UnsafeBufferPointer<Element>) -> Result) -> Result {
    #if compiler(>=6.4)
    span.withUnsafeBufferPointer { unsafe body($0) }
    #else
    unsafe span.withUnsafeBufferPointer { unsafe body($0) }
    #endif
}

private func withUnsafeElements<Element, Result>(
    of span: inout MutableSpan<Element>,
    _ body: (UnsafeMutableBufferPointer<Element>) -> Result
) -> Result {
    #if compiler(>=6.4)
    span.withUnsafeMutableBufferPointer { unsafe body($0) }
    #else
    unsafe span.withUnsafeMutableBufferPointer { unsafe body($0) }
    #endif
}

extension WebGPU.WGSLInterop {
    fileprivate static func copyIdentifierRanges(_ ranges: borrowing IdentifierRanges, _ destination: inout MutableSpan<UInt32>) {
        let ranges = copy ranges
        unsafe withUnsafeElements(of: &destination) { unsafe copyIdentifierRanges(ranges, .init($0)) }
    }

    fileprivate static func copyLatin1CodeUnits(_ string: borrowing WTF.String, _ destination: inout MutableSpan<UInt8>) {
        let string = copy string
        unsafe withUnsafeElements(of: &destination) { unsafe copyLatin1CodeUnits(string, .init($0)) }
    }

    fileprivate static func copyUTF16CodeUnits(_ string: borrowing WTF.String, _ destination: inout MutableSpan<UInt16>) {
        let string = copy string
        unsafe withUnsafeElements(of: &destination) { unsafe copyUTF16CodeUnits(string, .init($0)) }
    }

    fileprivate static func makeStringFromUTF8(_ utf8: Span<UInt8>) -> WTF.String {
        unsafe withUnsafeElements(of: utf8) { unsafe makeStringFromUTF8(.init($0)) }
    }

    fileprivate static func makeStringFromUTF16(_ utf16: Span<UInt16>) -> WTF.String {
        unsafe withUnsafeElements(of: utf16) { unsafe makeStringFromUTF16(.init($0)) }
    }
}
#endif
