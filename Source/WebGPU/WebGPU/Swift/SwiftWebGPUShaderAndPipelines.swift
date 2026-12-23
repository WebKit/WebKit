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

internal import Dispatch
internal import Foundation
internal import Metal
internal import Synchronization
#if canImport(wgsl)
internal import wgsl
#endif

// MARK: - SwiftWebGPUPipelineCache

final class SwiftWebGPUPipelineCache: Sendable {
    private struct LibraryKey: Hashable, Sendable {
        let msl: String
        let appleGPUFamily: UInt32
        let usesInvariant: Bool
    }

    private let lock = Mutex<[LibraryKey: any MTLLibrary]>([:])
    private let compileQueue = DispatchQueue(label: "com.apple.WebGPU.SwiftPipelineCompile", qos: .userInitiated, attributes: .concurrent)

    func compileOptions(appleGPUFamily: UInt32, usesInvariant: Bool) -> MTLCompileOptions {
        let options = MTLCompileOptions()
        options.mathMode = .relaxed
        options.mathFloatingPointFunctions = .fast
        options.preserveInvariance = usesInvariant
        _ = appleGPUFamily
        return options
    }

    func librarySync(device: any MTLDevice, msl: String, appleGPUFamily: UInt32, usesInvariant: Bool) -> (any MTLLibrary)? {
        let key = LibraryKey(msl: msl, appleGPUFamily: appleGPUFamily, usesInvariant: usesInvariant)
        if let hit = lock.withLock({ $0[key] }) {
            return hit
        }
        let options = compileOptions(appleGPUFamily: appleGPUFamily, usesInvariant: usesInvariant)
        guard let lib = try? device.makeLibrary(source: msl, options: options) else {
            return nil
        }
        lock.withLock { cache in
            if cache.count >= 256 {
                cache.removeAll(keepingCapacity: true)
            }
            cache[key] = lib
        }
        return lib
    }

    func runAsync(_ work: @escaping @Sendable () -> Void) {
        compileQueue.async(execute: work)
    }
}

// MARK: - SwiftWebGPUShaderModule (Calls Swift WGSL Directly — Zero C++ or ObjC Bridge!)

public final class SwiftWebGPUShaderModule: Sendable {
    private struct MutableFields: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        #if canImport(wgsl)
        let wgslModule: WGSLCompiledModule?
        #endif
        var labelStorage: String
    }

    private let mutableLock: Mutex<MutableFields>
    #if canImport(wgsl)
    let entryPoints: [WGSLStaticEntryPoint]
    #endif
    let diagnostics: [SwiftWebGPUCompilationMessage]
    let defaultVertexEntryPoint: String?
    let defaultFragmentEntryPoint: String?
    let defaultComputeEntryPoint: String?
    public let isValid: Bool

    var deviceRef: SwiftWebGPUDevice? { mutableLock.withLock { $0.deviceRef } }
    #if canImport(wgsl)
    var wgslModule: WGSLCompiledModule? { mutableLock.withLock { $0.wgslModule } }

    init(
        device: SwiftWebGPUDevice,
        wgslModule: WGSLCompiledModule?,
        entryPoints: [WGSLStaticEntryPoint],
        diagnostics: [SwiftWebGPUCompilationMessage],
        label: String,
        isValid: Bool
    ) {
        self.mutableLock = Mutex(MutableFields(deviceRef: device, wgslModule: wgslModule, labelStorage: label))
        self.entryPoints = entryPoints
        self.diagnostics = diagnostics
        self.isValid = isValid

        let vertexEps = entryPoints.filter { $0.stage == .vertex }
        let fragmentEps = entryPoints.filter { $0.stage == .fragment }
        let computeEps = entryPoints.filter { $0.stage == .compute }
        self.defaultVertexEntryPoint = vertexEps.count == 1 ? vertexEps[0].originalName : nil
        self.defaultFragmentEntryPoint = fragmentEps.count == 1 ? fragmentEps[0].originalName : nil
        self.defaultComputeEntryPoint = computeEps.count == 1 ? computeEps[0].originalName : nil
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUShaderModule {
        SwiftWebGPUShaderModule(device: device, wgslModule: nil, entryPoints: [], diagnostics: [], label: "", isValid: false)
    }
    #else
    init(device: SwiftWebGPUDevice, diagnostics: [SwiftWebGPUCompilationMessage], label: String, isValid: Bool) {
        self.mutableLock = Mutex(MutableFields(deviceRef: device, labelStorage: label))
        self.diagnostics = diagnostics
        self.defaultVertexEntryPoint = nil
        self.defaultFragmentEntryPoint = nil
        self.defaultComputeEntryPoint = nil
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUShaderModule {
        SwiftWebGPUShaderModule(device: device, diagnostics: [], label: "", isValid: false)
    }
    #endif

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        code: String,
        hints: [SwiftWebGPUShaderCompilationHint]
    ) -> SwiftWebGPUShaderModule {
        #if canImport(wgsl)
        _ = hints
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        var extensions = ExtensionSet()
        if device.hasFeature(.clipDistances) { extensions.insert(.clipDistances) }
        if device.hasFeature(.shaderF16) { extensions.insert(.f16) }
        if device.hasFeature(.primitiveIndex) { extensions.insert(.primitiveIndex) }
        if device.hasFeature(.subgroups) { extensions.insert(.subgroups) }
        if device.hasFeature(.dualSourceBlending) { extensions.insert(.dualSourceBlending) }

        let limits = device.limitsValue
        let config = WGSLConfiguration(
            maxBuffersPlusVertexBuffersForVertexStage: limits.maxBindGroupsPlusVertexBuffers,
            maxBuffersForFragmentStage: limits.maxBindGroups,
            maxBuffersForComputeStage: limits.maxBindGroups,
            maximumCombinedWorkgroupVariablesSize: limits.maxComputeWorkgroupStorageSize,
            supportedFeatures: [],
            supportedExtensions: extensions
        )

        func makeDiagnostic(_ msg: CompilationMessage, type: SwiftCompilationMessageType) -> SwiftWebGPUCompilationMessage {
            SwiftWebGPUCompilationMessage(
                message: msg.message,
                typeRaw: type.rawValue,
                lineNum: UInt64(msg.span.line),
                linePos: UInt64(msg.span.lineOffset),
                offset: UInt64(msg.span.offset),
                length: UInt64(msg.span.length)
            )
        }

        switch WGSLCompiler.staticCheck(source: code, configuration: config, cachingEnabled: true) {
        case .success(let mod, let warnings, let entryPoints):
            let messages = warnings.map { makeDiagnostic($0, type: .warning) }
            return SwiftWebGPUShaderModule(
                device: device,
                wgslModule: mod,
                entryPoints: entryPoints,
                diagnostics: messages,
                label: label,
                isValid: true
            )
        case .failure(let failed):
            var messages: [SwiftWebGPUCompilationMessage] = []
            messages.reserveCapacity(failed.errors.count + failed.warnings.count)
            for err in failed.errors {
                messages.append(makeDiagnostic(err, type: .error))
            }
            for warn in failed.warnings {
                messages.append(makeDiagnostic(warn, type: .warning))
            }
            let errMsg = failed.errors.first?.message ?? "WGSL compilation failed"
            device.generateValidationError("GPUShaderModule: \(errMsg)")
            return SwiftWebGPUShaderModule(
                device: device,
                wgslModule: nil,
                entryPoints: [],
                diagnostics: messages,
                label: label,
                isValid: false
            )
        }
        #else
        _ = (label, code, hints)
        return createInvalid(device: device)
        #endif
    }

    #if canImport(wgsl)
    func resolveEntryPoint(_ requested: String?, stage: ShaderStage) -> String? {
        if let requested, !requested.isEmpty {
            return entryPoints.contains(where: { $0.originalName == requested && $0.stage == stage }) ? requested : nil
        }
        switch stage {
        case .vertex: return defaultVertexEntryPoint
        case .fragment: return defaultFragmentEntryPoint
        case .compute: return defaultComputeEntryPoint
        }
    }
    #endif

    public func device() -> SwiftWebGPUDevice? {
        deviceRef
    }

    public func setLabel(_ label: String) {
        mutableLock.withLock { $0.labelStorage = label }
    }

    public func compilationInfo(_ completion: @escaping @Sendable ([SwiftWebGPUCompilationMessage]) -> Void) {
        let msgs = diagnostics
        if let instance = deviceRef?.instanceRef {
            instance.scheduleWork {
                completion(msgs)
            }
        } else {
            completion(msgs)
        }
    }
}

#if canImport(wgsl)
private func buildWGSLConstants(
    _ constants: [SwiftWebGPUConstantEntryDesc],
    specConstants: [String: SpecializationConstantInfo]
) -> (values: [String: WGSLConstantValue]?, error: String?) {
    var result: [String: WGSLConstantValue] = [:]
    result.reserveCapacity(constants.count)
    for c in constants {
        guard let sc = specConstants[c.key] else {
            return (nil, "Unknown override constant '\(c.key)'")
        }
        if !c.value.isFinite {
            return (nil, "Non-finite value for override constant '\(c.key)'")
        }
        switch sc.type {
        case .boolean:
            result[c.key] = .bool(c.value != 0)
        case .float:
            guard abs(c.value) <= Double(Float.greatestFiniteMagnitude) else {
                return (nil, "Float override constant '\(c.key)' out of range")
            }
            result[c.key] = .f32(Float(c.value))
        case .int:
            guard c.value >= Double(Int32.min) && c.value <= Double(Int32.max) else {
                return (nil, "Int32 override constant '\(c.key)' out of range")
            }
            result[c.key] = .i32(Int32(c.value))
        case .unsigned:
            guard c.value >= 0 && c.value <= Double(UInt32.max) else {
                return (nil, "UInt32 override constant '\(c.key)' out of range")
            }
            result[c.key] = .u32(UInt32(c.value))
        case .half:
            guard abs(c.value) <= 65504.0 else {
                return (nil, "Float16 override constant '\(c.key)' out of range")
            }
            result[c.key] = .f16(Float16(c.value))
        }
    }
    return (result, nil)
}
#endif

// MARK: - SwiftWebGPUComputePipeline

public final class SwiftWebGPUComputePipeline: Sendable {
    private struct MutableFields: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        let mtlPipelineState: (any MTLComputePipelineState)?
        var labelStorage: String
    }

    private let mutableLock: Mutex<MutableFields>
    let pipelineLayout: SwiftWebGPUPipelineLayout
    let threadsPerThreadgroup: MTLSize
    let immediateSize: UInt32
    public let isValid: Bool

    var deviceRef: SwiftWebGPUDevice? { mutableLock.withLock { $0.deviceRef } }
    var mtlPipelineState: (any MTLComputePipelineState)? { mutableLock.withLock { $0.mtlPipelineState } }

    init(
        device: SwiftWebGPUDevice,
        mtlPipelineState: (any MTLComputePipelineState)?,
        pipelineLayout: SwiftWebGPUPipelineLayout,
        threadsPerThreadgroup: MTLSize,
        immediateSize: UInt32,
        label: String,
        isValid: Bool
    ) {
        self.mutableLock = Mutex(
            MutableFields(deviceRef: device, mtlPipelineState: mtlPipelineState, labelStorage: label)
        )
        self.pipelineLayout = pipelineLayout
        self.threadsPerThreadgroup = threadsPerThreadgroup
        self.immediateSize = immediateSize
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUComputePipeline {
        SwiftWebGPUComputePipeline(
            device: device,
            mtlPipelineState: nil,
            pipelineLayout: SwiftWebGPUPipelineLayout.createInvalid(device: device),
            threadsPerThreadgroup: MTLSize(width: 1, height: 1, depth: 1),
            immediateSize: 0,
            label: "",
            isValid: false
        )
    }

    private static func compile(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        module: SwiftWebGPUShaderModule,
        entryPoint: String?,
        constants: [SwiftWebGPUConstantEntryDesc]
    ) -> (pipeline: SwiftWebGPUComputePipeline?, reason: SwiftPipelineErrorReason, error: String?) {
        #if canImport(wgsl)
        if device.isLost() || device.isDestroyed {
            return (nil, .validation, "Device is lost")
        }
        guard module.isValid, module.deviceRef === device, let wgslModule = module.wgslModule else {
            return (nil, .validation, "Invalid shader module")
        }
        guard let epName = module.resolveEntryPoint(entryPoint, stage: .compute) else {
            return (nil, .validation, "Compute entry point not found")
        }

        let explicitLayout: SwiftWebGPUPipelineLayout? = if let layout, !layout.isAutogenerated { layout } else { nil }
        if let explicitLayout, !explicitLayout.isValid || explicitLayout.deviceRef !== device {
            return (nil, .validation, "Invalid pipeline layout")
        }

        let req = WGSLPrepareRequest(
            entryPointName: epName,
            bindGroupLayouts: explicitLayout?.toWGSLLayoutGroups()
        )
        let prepared: WGSLPreparedModule
        let epInfo: WGSLPreparedEntryPoint
        switch wgslModule.prepare(requests: [req]) {
        case .success(let prepMod, let eps, _):
            guard let found = eps.first(where: { $0.originalName == epName }) else {
                return (nil, .validation, "Compute entry point metadata missing")
            }
            prepared = prepMod
            epInfo = found
        case .failure(let err):
            return (nil, .validation, err.message)
        }

        let (constValues, constErr) = buildWGSLConstants(constants, specConstants: epInfo.specializationConstants)
        guard let constValues, constErr == nil else {
            return (nil, .validation, constErr ?? "Invalid specialization constants")
        }

        guard case .compute(let wgWidthExprID, let wgHeightExprID, let wgDepthExprID) = epInfo.typedEntryPoint,
            let wgSize = wgslModule.evaluateWorkgroupSize(
                widthExprID: wgWidthExprID,
                heightExprID: wgHeightExprID,
                depthExprID: wgDepthExprID,
                constants: constValues
            ),
            wgSize.width > 0, wgSize.height > 0, wgSize.depth > 0
        else {
            return (nil, .validation, "Invalid compute workgroup_size")
        }
        let limits = device.limitsValue
        if wgSize.width > Int64(limits.maxComputeWorkgroupSizeX)
            || wgSize.height > Int64(limits.maxComputeWorkgroupSizeY)
            || wgSize.depth > Int64(limits.maxComputeWorkgroupSizeZ)
            || (wgSize.width * wgSize.height * wgSize.depth) > Int64(limits.maxComputeInvocationsPerWorkgroup)
        {
            return (nil, .validation, "Compute workgroup_size exceeds device limits")
        }
        if epInfo.sizeForWorkgroupVariables > UInt64(limits.maxComputeWorkgroupStorageSize) {
            return (nil, .validation, "Compute workgroup storage size exceeds device limits")
        }

        let mslString: String
        switch prepared.generate(
            constants: constValues,
            deviceState: WGSLDeviceState(
                appleGPUFamily: device.capabilities.appleGPUFamily,
                shaderValidationEnabled: device.capabilities.supportsShaderValidation,
                usesInvariant: epInfo.usesInvariant,
                applySampleMask: false
            )
        ) {
        case .success(let mslUTF8, _):
            mslString = String(decoding: mslUTF8, as: UTF8.self)
        case .failure(let err):
            return (nil, .validation, err.message)
        }

        guard
            let library = device.pipelineCache.librarySync(
                device: device.mtlDevice,
                msl: mslString,
                appleGPUFamily: device.capabilities.appleGPUFamily,
                usesInvariant: epInfo.usesInvariant
            )
        else {
            return (nil, .internal, "Failed to compile Metal library")
        }
        guard let fn = library.makeFunction(name: epInfo.mangledName) else {
            return (nil, .internal, "Failed to locate compute function '\(epInfo.mangledName)' in Metal library")
        }

        let psoDesc = MTLComputePipelineDescriptor()
        psoDesc.computeFunction = fn
        if !label.isEmpty { psoDesc.label = label }
        guard let (pso, _) = try? device.mtlDevice.makeComputePipelineState(descriptor: psoDesc, options: []) else {
            return (nil, .internal, "Failed to create Metal compute pipeline state")
        }

        let effectiveLayout: SwiftWebGPUPipelineLayout
        if let explicitLayout {
            effectiveLayout = explicitLayout
        } else {
            let defaultGroups = epInfo.defaultLayout ?? []
            let maxGroup = defaultGroups.map { Int($0.group) }.max() ?? -1
            var bgls: [SwiftWebGPUBindGroupLayout] = []
            if maxGroup >= 0 {
                let emptyBGL = SwiftWebGPUBindGroupLayout.create(device: device, label: "", entries: [])
                bgls = Array(repeating: emptyBGL, count: maxGroup + 1)
                for groupIdx in 0...maxGroup {
                    let matching = defaultGroups.filter { Int($0.group) == groupIdx }
                    if !matching.isEmpty {
                        bgls[groupIdx] = SwiftWebGPUBindGroupLayout.createFromWGSLGroups(
                            device: device,
                            groupIndex: UInt32(groupIdx),
                            groups: matching
                        )
                    }
                }
            }
            effectiveLayout = SwiftWebGPUPipelineLayout(
                device: device,
                bindGroupLayouts: bgls,
                isAutogenerated: true,
                isAutoImmediateSize: true,
                immediateSize: epInfo.immediateSize,
                label: label,
                isValid: true
            )
        }

        let pipeline = SwiftWebGPUComputePipeline(
            device: device,
            mtlPipelineState: pso,
            pipelineLayout: effectiveLayout,
            threadsPerThreadgroup: MTLSize(width: Int(wgSize.width), height: Int(wgSize.height), depth: Int(wgSize.depth)),
            immediateSize: epInfo.immediateSize,
            label: label,
            isValid: true
        )
        return (pipeline, .validation, nil)
        #else
        _ = (device, label, layout, module, entryPoint, constants)
        return (nil, .validation, "WGSL unavailable")
        #endif
    }

    static func createSync(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        module: SwiftWebGPUShaderModule,
        entryPoint: String?,
        constants: [SwiftWebGPUConstantEntryDesc]
    ) -> SwiftWebGPUComputePipeline {
        let res = compile(device: device, label: label, layout: layout, module: module, entryPoint: entryPoint, constants: constants)
        if let pipeline = res.pipeline {
            return pipeline
        }
        if let err = res.error {
            if res.reason == .internal {
                device.generateInternalError("GPUComputePipeline: \(err)")
            } else {
                device.generateValidationError("GPUComputePipeline: \(err)")
            }
        }
        return createInvalid(device: device)
    }

    static func createAsync(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        module: SwiftWebGPUShaderModule,
        entryPoint: String?,
        constants: [SwiftWebGPUConstantEntryDesc],
        completion: @escaping @Sendable (SwiftWebGPUComputePipeline?, UInt8, String?) -> Void
    ) {
        let instance = device.instanceRef
        instance?.enterPendingAsyncWork()
        device.pipelineCache.runAsync {
            let res = compile(device: device, label: label, layout: layout, module: module, entryPoint: entryPoint, constants: constants)
            if let instance {
                instance.scheduleWork {
                    completion(res.pipeline, res.reason.rawValue, res.error)
                }
                instance.leavePendingAsyncWork()
            } else {
                completion(res.pipeline, res.reason.rawValue, res.error)
            }
        }
    }

    public func getBindGroupLayout(index: UInt32) -> SwiftWebGPUBindGroupLayout {
        guard let device = deviceRef else {
            return SwiftWebGPUBindGroupLayout.createInvalid(device: nil)
        }
        guard isValid, Int(index) < pipelineLayout.bindGroupLayouts.count else {
            device.generateValidationError("GPUComputePipeline.getBindGroupLayout: index \(index) out of range")
            return SwiftWebGPUBindGroupLayout.createInvalid(device: device)
        }
        return pipelineLayout.bindGroupLayouts[Int(index)]
    }

    public func setLabel(_ label: String) {
        mutableLock.withLock { $0.labelStorage = label }
    }
}

// MARK: - SwiftWebGPURenderPipeline

public final class SwiftWebGPURenderPipeline: Sendable {
    private struct MutableFields: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        let mtlPipelineState: (any MTLRenderPipelineState)?
        let mtlDepthStencilState: (any MTLDepthStencilState)?
        var labelStorage: String
    }

    private let mutableLock: Mutex<MutableFields>
    let pipelineLayout: SwiftWebGPUPipelineLayout
    let primitiveType: MTLPrimitiveType
    let cullMode: MTLCullMode
    let frontFacingWinding: MTLWinding
    let depthClipMode: MTLDepthClipMode
    let depthBias: Float
    let depthBiasSlopeScale: Float
    let depthBiasClamp: Float
    let sampleCount: UInt32
    let colorFormats: [SwiftTextureFormat?]
    let depthStencilFormat: SwiftTextureFormat?
    let depthWriteEnabled: Bool
    let stencilWriteEnabled: Bool
    let immediateSize: UInt32
    public let isValid: Bool

    var deviceRef: SwiftWebGPUDevice? { mutableLock.withLock { $0.deviceRef } }
    var mtlPipelineState: (any MTLRenderPipelineState)? { mutableLock.withLock { $0.mtlPipelineState } }
    var mtlDepthStencilState: (any MTLDepthStencilState)? { mutableLock.withLock { $0.mtlDepthStencilState } }

    init(
        device: SwiftWebGPUDevice,
        mtlPipelineState: (any MTLRenderPipelineState)?,
        mtlDepthStencilState: (any MTLDepthStencilState)?,
        pipelineLayout: SwiftWebGPUPipelineLayout,
        primitiveType: MTLPrimitiveType,
        cullMode: MTLCullMode,
        frontFacingWinding: MTLWinding,
        depthClipMode: MTLDepthClipMode,
        depthBias: Float,
        depthBiasSlopeScale: Float,
        depthBiasClamp: Float,
        sampleCount: UInt32,
        colorFormats: [SwiftTextureFormat?],
        depthStencilFormat: SwiftTextureFormat?,
        depthWriteEnabled: Bool,
        stencilWriteEnabled: Bool,
        immediateSize: UInt32,
        label: String,
        isValid: Bool
    ) {
        self.mutableLock = Mutex(
            MutableFields(
                deviceRef: device,
                mtlPipelineState: mtlPipelineState,
                mtlDepthStencilState: mtlDepthStencilState,
                labelStorage: label
            )
        )
        self.pipelineLayout = pipelineLayout
        self.primitiveType = primitiveType
        self.cullMode = cullMode
        self.frontFacingWinding = frontFacingWinding
        self.depthClipMode = depthClipMode
        self.depthBias = depthBias
        self.depthBiasSlopeScale = depthBiasSlopeScale
        self.depthBiasClamp = depthBiasClamp
        self.sampleCount = sampleCount
        self.colorFormats = colorFormats
        self.depthStencilFormat = depthStencilFormat
        self.depthWriteEnabled = depthWriteEnabled
        self.stencilWriteEnabled = stencilWriteEnabled
        self.immediateSize = immediateSize
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPURenderPipeline {
        SwiftWebGPURenderPipeline(
            device: device,
            mtlPipelineState: nil,
            mtlDepthStencilState: nil,
            pipelineLayout: SwiftWebGPUPipelineLayout.createInvalid(device: device),
            primitiveType: .triangle,
            cullMode: .none,
            frontFacingWinding: .counterClockwise,
            depthClipMode: .clip,
            depthBias: 0,
            depthBiasSlopeScale: 0,
            depthBiasClamp: 0,
            sampleCount: 1,
            colorFormats: [],
            depthStencilFormat: nil,
            depthWriteEnabled: false,
            stencilWriteEnabled: false,
            immediateSize: 0,
            label: "",
            isValid: false
        )
    }

    private static func compile(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        vertexModule: SwiftWebGPUShaderModule,
        vertexEntryPoint: String?,
        vertexConstants: [SwiftWebGPUConstantEntryDesc],
        vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc],
        topology: SwiftPrimitiveTopology,
        stripIndexFormat: SwiftIndexFormat?,
        frontFace: SwiftFrontFace,
        cullMode: SwiftCullMode,
        unclippedDepth: Bool,
        depthStencil: SwiftWebGPUDepthStencilDesc?,
        sampleCount: UInt32,
        sampleMask: UInt32,
        alphaToCoverageEnabled: Bool,
        fragmentModule: SwiftWebGPUShaderModule?,
        fragmentEntryPoint: String?,
        fragmentConstants: [SwiftWebGPUConstantEntryDesc],
        colorTargets: [SwiftWebGPUColorTargetDesc]
    ) -> (pipeline: SwiftWebGPURenderPipeline?, reason: SwiftPipelineErrorReason, error: String?) {
        #if canImport(wgsl)
        _ = (stripIndexFormat, sampleMask)
        if device.isLost() || device.isDestroyed {
            return (nil, .validation, "Device is lost")
        }
        guard vertexModule.isValid, vertexModule.deviceRef === device, let vertWGSL = vertexModule.wgslModule else {
            return (nil, .validation, "Invalid vertex shader module")
        }
        guard let vEpName = vertexModule.resolveEntryPoint(vertexEntryPoint, stage: .vertex) else {
            return (nil, .validation, "Vertex entry point not found")
        }

        let explicitLayout: SwiftWebGPUPipelineLayout? = if let layout, !layout.isAutogenerated { layout } else { nil }
        if let explicitLayout, !explicitLayout.isValid || explicitLayout.deviceRef !== device {
            return (nil, .validation, "Invalid pipeline layout")
        }

        let layoutGroups: [WGSLBindGroupLayout]? = explicitLayout?.toWGSLLayoutGroups()
        let sameModule = (fragmentModule === vertexModule)
        var fEpName: String? = nil
        if let fragmentModule {
            guard fragmentModule.isValid, fragmentModule.deviceRef === device, fragmentModule.wgslModule != nil else {
                return (nil, .validation, "Invalid fragment shader module")
            }
            guard let resolvedFrag = fragmentModule.resolveEntryPoint(fragmentEntryPoint, stage: .fragment) else {
                return (nil, .validation, "Fragment entry point not found")
            }
            fEpName = resolvedFrag
        }

        var vertReqs = [WGSLPrepareRequest(entryPointName: vEpName, bindGroupLayouts: layoutGroups)]
        if sameModule, let fEpName {
            vertReqs.append(WGSLPrepareRequest(entryPointName: fEpName, bindGroupLayouts: layoutGroups))
        }
        let vertPrepared: WGSLPreparedModule
        let vertPreparedEntryPoints: [WGSLPreparedEntryPoint]
        let vertEpInfo: WGSLPreparedEntryPoint
        switch vertWGSL.prepare(requests: vertReqs) {
        case .success(let prepMod, let eps, _):
            guard let found = eps.first(where: { $0.originalName == vEpName }) else {
                return (nil, .validation, "Vertex entry point metadata missing")
            }
            vertPrepared = prepMod
            vertPreparedEntryPoints = eps
            vertEpInfo = found
        case .failure(let err):
            return (nil, .validation, err.message)
        }

        let (vConsts, vConstErr) = buildWGSLConstants(vertexConstants, specConstants: vertEpInfo.specializationConstants)
        guard let vConsts, vConstErr == nil else {
            return (nil, .validation, vConstErr ?? "Invalid vertex constants")
        }
        let vertMSL: String
        switch vertPrepared.generate(
            constants: vConsts,
            deviceState: WGSLDeviceState(
                appleGPUFamily: device.capabilities.appleGPUFamily,
                shaderValidationEnabled: device.capabilities.supportsShaderValidation,
                usesInvariant: vertEpInfo.usesInvariant,
                applySampleMask: false
            )
        ) {
        case .success(let mslUTF8, _):
            vertMSL = String(decoding: mslUTF8, as: UTF8.self)
        case .failure(let err):
            return (nil, .validation, err.message)
        }
        guard
            let vertLib = device.pipelineCache.librarySync(
                device: device.mtlDevice,
                msl: vertMSL,
                appleGPUFamily: device.capabilities.appleGPUFamily,
                usesInvariant: vertEpInfo.usesInvariant
            ), let vertFn = vertLib.makeFunction(name: vertEpInfo.mangledName)
        else {
            return (nil, .internal, "Failed to compile vertex Metal function")
        }

        var fragFn: (any MTLFunction)? = nil
        var fragEpInfo: WGSLPreparedEntryPoint? = nil
        if let fragmentModule, let fEpName {
            if sameModule {
                fragEpInfo = vertPreparedEntryPoints.first(where: { $0.originalName == fEpName })
                if let fInfo = fragEpInfo {
                    if fragmentConstants.isEmpty && vertexConstants.isEmpty {
                        fragFn = vertLib.makeFunction(name: fInfo.mangledName)
                    } else {
                        let (fConsts, fConstErr) = buildWGSLConstants(fragmentConstants, specConstants: fInfo.specializationConstants)
                        guard let fConsts, fConstErr == nil else {
                            return (nil, .validation, fConstErr ?? "Invalid fragment constants")
                        }
                        let fragMSL: String
                        switch vertPrepared.generate(
                            constants: fConsts,
                            deviceState: WGSLDeviceState(
                                appleGPUFamily: device.capabilities.appleGPUFamily,
                                shaderValidationEnabled: device.capabilities.supportsShaderValidation,
                                usesInvariant: fInfo.usesInvariant,
                                applySampleMask: false
                            )
                        ) {
                        case .success(let mslUTF8, _):
                            fragMSL = String(decoding: mslUTF8, as: UTF8.self)
                        case .failure(let err):
                            return (nil, .internal, err.message)
                        }
                        guard
                            let fLib = device.pipelineCache.librarySync(
                                device: device.mtlDevice,
                                msl: fragMSL,
                                appleGPUFamily: device.capabilities.appleGPUFamily,
                                usesInvariant: fInfo.usesInvariant
                            )
                        else {
                            return (nil, .internal, "Failed to compile fragment Metal library")
                        }
                        fragFn = fLib.makeFunction(name: fInfo.mangledName)
                    }
                }
            } else if let fragWGSL = fragmentModule.wgslModule {
                let fPrepared: WGSLPreparedModule
                let fInfo: WGSLPreparedEntryPoint
                switch fragWGSL.prepare(requests: [WGSLPrepareRequest(entryPointName: fEpName, bindGroupLayouts: layoutGroups)]) {
                case .success(let prepMod, let eps, _):
                    guard let found = eps.first(where: { $0.originalName == fEpName }) else {
                        return (nil, .validation, "Fragment entry point metadata missing")
                    }
                    fPrepared = prepMod
                    fInfo = found
                case .failure(let err):
                    return (nil, .validation, err.message)
                }
                fragEpInfo = fInfo
                let (fConsts, fConstErr) = buildWGSLConstants(fragmentConstants, specConstants: fInfo.specializationConstants)
                guard let fConsts, fConstErr == nil else {
                    return (nil, .validation, fConstErr ?? "Invalid fragment constants")
                }
                let fragMSL: String
                switch fPrepared.generate(
                    constants: fConsts,
                    deviceState: WGSLDeviceState(
                        appleGPUFamily: device.capabilities.appleGPUFamily,
                        shaderValidationEnabled: device.capabilities.supportsShaderValidation,
                        usesInvariant: fInfo.usesInvariant,
                        applySampleMask: false
                    )
                ) {
                case .success(let mslUTF8, _):
                    fragMSL = String(decoding: mslUTF8, as: UTF8.self)
                case .failure(let err):
                    return (nil, .internal, err.message)
                }
                guard
                    let fLib = device.pipelineCache.librarySync(
                        device: device.mtlDevice,
                        msl: fragMSL,
                        appleGPUFamily: device.capabilities.appleGPUFamily,
                        usesInvariant: fInfo.usesInvariant
                    )
                else {
                    return (nil, .internal, "Failed to compile fragment Metal library")
                }
                fragFn = fLib.makeFunction(name: fInfo.mangledName)
            }
            if fragFn == nil {
                return (nil, .internal, "Failed to locate fragment Metal function")
            }
        }

        let rpd = MTLRenderPipelineDescriptor()
        rpd.vertexFunction = vertFn
        rpd.fragmentFunction = fragFn
        rpd.rasterSampleCount = max(Int(sampleCount), 1)
        rpd.isAlphaToCoverageEnabled = alphaToCoverageEnabled
        rpd.inputPrimitiveTopology = SwiftWebGPUMetal.primitiveTopologyClass(topology)
        if !label.isEmpty { rpd.label = label }

        if !vertexBuffers.isEmpty {
            let vd = MTLVertexDescriptor()
            let vertexBufferBaseSlot = Int(device.limitsValue.maxBindGroups)
            for (slotIdx, vb) in vertexBuffers.enumerated() where vb.present {
                let metalBufferIdx = vertexBufferBaseSlot + slotIdx
                vd.layouts[metalBufferIdx].stride = Int(vb.arrayStride)
                let step = SwiftVertexStepMode(rawValue: vb.stepModeRaw) ?? .vertex
                vd.layouts[metalBufferIdx].stepFunction = vb.arrayStride == 0 ? .constant : (step == .instance ? .perInstance : .perVertex)
                vd.layouts[metalBufferIdx].stepRate = vb.arrayStride == 0 ? 0 : 1
                for attr in vb.attributes {
                    let loc = Int(attr.shaderLocation)
                    let fmt = SwiftVertexFormat(rawValue: attr.formatRaw) ?? .float32x4
                    vd.attributes[loc].format = SwiftWebGPUMetal.vertexFormat(fmt).mtl
                    vd.attributes[loc].offset = Int(attr.offset)
                    vd.attributes[loc].bufferIndex = metalBufferIdx
                }
            }
            rpd.vertexDescriptor = vd
        }

        var parsedColorFormats: [SwiftTextureFormat?] = []
        parsedColorFormats.reserveCapacity(colorTargets.count)
        for (idx, ct) in colorTargets.enumerated() {
            if !ct.present {
                parsedColorFormats.append(nil)
                continue
            }
            guard let fmt = SwiftTextureFormat(rawValue: ct.formatRaw) else {
                return (nil, .validation, "Invalid color target format")
            }
            parsedColorFormats.append(fmt)
            let ca = rpd.colorAttachments[idx]
            ca?.pixelFormat = SwiftWebGPUMetal.pixelFormat(fmt)
            ca?.writeMask = SwiftWebGPUMetal.colorWriteMask(SwiftColorWrite(rawValue: ct.writeMaskRaw))
            if ct.hasBlend {
                ca?.isBlendingEnabled = true
                ca?.rgbBlendOperation = SwiftWebGPUMetal.blendOperation(SwiftBlendOperation(rawValue: ct.colorOpRaw) ?? .add)
                ca?.sourceRGBBlendFactor = SwiftWebGPUMetal.blendFactor(SwiftBlendFactor(rawValue: ct.colorSrcRaw) ?? .one)
                ca?.destinationRGBBlendFactor = SwiftWebGPUMetal.blendFactor(SwiftBlendFactor(rawValue: ct.colorDstRaw) ?? .zero)
                ca?.alphaBlendOperation = SwiftWebGPUMetal.blendOperation(SwiftBlendOperation(rawValue: ct.alphaOpRaw) ?? .add)
                ca?.sourceAlphaBlendFactor = SwiftWebGPUMetal.blendFactor(SwiftBlendFactor(rawValue: ct.alphaSrcRaw) ?? .one)
                ca?.destinationAlphaBlendFactor = SwiftWebGPUMetal.blendFactor(SwiftBlendFactor(rawValue: ct.alphaDstRaw) ?? .zero)
            }
        }

        var dsState: (any MTLDepthStencilState)? = nil
        var parsedDSFormat: SwiftTextureFormat? = nil
        var depthWrites = false
        var stencilWrites = false
        if let ds = depthStencil {
            guard let dsFmt = SwiftTextureFormat(rawValue: ds.formatRaw), SwiftWebGPUMetal.isDepthOrStencilFormat(dsFmt) else {
                return (nil, .validation, "Invalid depth-stencil format")
            }
            parsedDSFormat = dsFmt
            let mtlDSFmt = SwiftWebGPUMetal.pixelFormat(dsFmt)
            if SwiftWebGPUMetal.isDepthFormat(dsFmt) {
                rpd.depthAttachmentPixelFormat = mtlDSFmt
            }
            if SwiftWebGPUMetal.isStencilFormat(dsFmt) {
                rpd.stencilAttachmentPixelFormat = mtlDSFmt
            }
            let dsd = MTLDepthStencilDescriptor()
            if ds.hasDepthCompare, let cmp = SwiftCompareFunction(rawValue: ds.depthCompareRaw) {
                dsd.depthCompareFunction = SwiftWebGPUMetal.compareFunction(cmp)
            }
            depthWrites = ds.hasDepthWriteEnabled ? ds.depthWriteEnabled : false
            dsd.isDepthWriteEnabled = depthWrites
            if SwiftWebGPUMetal.isStencilFormat(dsFmt) {
                let front = MTLStencilDescriptor()
                front.stencilCompareFunction = SwiftWebGPUMetal.compareFunction(
                    SwiftCompareFunction(rawValue: ds.stencilFrontCompareRaw) ?? .always
                )
                front.stencilFailureOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilFrontFailOpRaw) ?? .keep
                )
                front.depthFailureOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilFrontDepthFailOpRaw) ?? .keep
                )
                front.depthStencilPassOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilFrontPassOpRaw) ?? .keep
                )
                front.readMask = ds.stencilReadMask
                front.writeMask = ds.stencilWriteMask
                dsd.frontFaceStencil = front

                let back = MTLStencilDescriptor()
                back.stencilCompareFunction = SwiftWebGPUMetal.compareFunction(
                    SwiftCompareFunction(rawValue: ds.stencilBackCompareRaw) ?? .always
                )
                back.stencilFailureOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilBackFailOpRaw) ?? .keep
                )
                back.depthFailureOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilBackDepthFailOpRaw) ?? .keep
                )
                back.depthStencilPassOperation = SwiftWebGPUMetal.stencilOperation(
                    SwiftStencilOperation(rawValue: ds.stencilBackPassOpRaw) ?? .keep
                )
                back.readMask = ds.stencilReadMask
                back.writeMask = ds.stencilWriteMask
                dsd.backFaceStencil = back

                stencilWrites = ds.stencilWriteMask != 0
            }
            dsState = device.mtlDevice.makeDepthStencilState(descriptor: dsd)
        }

        guard let rps = try? device.mtlDevice.makeRenderPipelineState(descriptor: rpd) else {
            return (nil, .internal, "Failed to create Metal render pipeline state")
        }

        let effectiveLayout: SwiftWebGPUPipelineLayout
        if let explicitLayout {
            effectiveLayout = explicitLayout
        } else {
            let allGroups = (vertEpInfo.defaultLayout ?? []) + (fragEpInfo?.defaultLayout ?? [])
            let maxGroup = allGroups.map { Int($0.group) }.max() ?? -1
            var bgls: [SwiftWebGPUBindGroupLayout] = []
            if maxGroup >= 0 {
                let emptyBGL = SwiftWebGPUBindGroupLayout.create(device: device, label: "", entries: [])
                bgls = Array(repeating: emptyBGL, count: maxGroup + 1)
                for groupIdx in 0...maxGroup {
                    let matching = allGroups.filter { Int($0.group) == groupIdx }
                    if !matching.isEmpty {
                        bgls[groupIdx] = SwiftWebGPUBindGroupLayout.createFromWGSLGroups(
                            device: device,
                            groupIndex: UInt32(groupIdx),
                            groups: matching
                        )
                    }
                }
            }
            effectiveLayout = SwiftWebGPUPipelineLayout(
                device: device,
                bindGroupLayouts: bgls,
                isAutogenerated: true,
                isAutoImmediateSize: true,
                immediateSize: max(vertEpInfo.immediateSize, fragEpInfo?.immediateSize ?? 0),
                label: label,
                isValid: true
            )
        }

        let pipeline = SwiftWebGPURenderPipeline(
            device: device,
            mtlPipelineState: rps,
            mtlDepthStencilState: dsState,
            pipelineLayout: effectiveLayout,
            primitiveType: SwiftWebGPUMetal.primitiveType(topology),
            cullMode: SwiftWebGPUMetal.cullMode(cullMode),
            frontFacingWinding: SwiftWebGPUMetal.winding(frontFace),
            depthClipMode: unclippedDepth ? .clamp : .clip,
            depthBias: Float(depthStencil?.depthBias ?? 0),
            depthBiasSlopeScale: depthStencil?.depthBiasSlopeScale ?? 0,
            depthBiasClamp: depthStencil?.depthBiasClamp ?? 0,
            sampleCount: max(sampleCount, 1),
            colorFormats: parsedColorFormats,
            depthStencilFormat: parsedDSFormat,
            depthWriteEnabled: depthWrites,
            stencilWriteEnabled: stencilWrites,
            immediateSize: max(vertEpInfo.immediateSize, fragEpInfo?.immediateSize ?? 0),
            label: label,
            isValid: true
        )
        return (pipeline, .validation, nil)
        #else
        _ = (
            device, label, layout, vertexModule, vertexEntryPoint, vertexConstants, vertexBuffers,
            topology, stripIndexFormat, frontFace, cullMode, unclippedDepth, depthStencil,
            sampleCount, sampleMask, alphaToCoverageEnabled, fragmentModule, fragmentEntryPoint,
            fragmentConstants, colorTargets
        )
        return (nil, .validation, "WGSL unavailable")
        #endif
    }

    static func createSync(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        vertexModule: SwiftWebGPUShaderModule,
        vertexEntryPoint: String?,
        vertexConstants: [SwiftWebGPUConstantEntryDesc],
        vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc],
        topology: SwiftPrimitiveTopology,
        stripIndexFormat: SwiftIndexFormat?,
        frontFace: SwiftFrontFace,
        cullMode: SwiftCullMode,
        unclippedDepth: Bool,
        depthStencil: SwiftWebGPUDepthStencilDesc?,
        sampleCount: UInt32,
        sampleMask: UInt32,
        alphaToCoverageEnabled: Bool,
        fragmentModule: SwiftWebGPUShaderModule?,
        fragmentEntryPoint: String?,
        fragmentConstants: [SwiftWebGPUConstantEntryDesc],
        colorTargets: [SwiftWebGPUColorTargetDesc]
    ) -> SwiftWebGPURenderPipeline {
        let res = compile(
            device: device,
            label: label,
            layout: layout,
            vertexModule: vertexModule,
            vertexEntryPoint: vertexEntryPoint,
            vertexConstants: vertexConstants,
            vertexBuffers: vertexBuffers,
            topology: topology,
            stripIndexFormat: stripIndexFormat,
            frontFace: frontFace,
            cullMode: cullMode,
            unclippedDepth: unclippedDepth,
            depthStencil: depthStencil,
            sampleCount: sampleCount,
            sampleMask: sampleMask,
            alphaToCoverageEnabled: alphaToCoverageEnabled,
            fragmentModule: fragmentModule,
            fragmentEntryPoint: fragmentEntryPoint,
            fragmentConstants: fragmentConstants,
            colorTargets: colorTargets
        )
        if let pipeline = res.pipeline {
            return pipeline
        }
        if let err = res.error {
            if res.reason == .internal {
                device.generateInternalError("GPURenderPipeline: \(err)")
            } else {
                device.generateValidationError("GPURenderPipeline: \(err)")
            }
        }
        return createInvalid(device: device)
    }

    static func createAsync(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        vertexModule: SwiftWebGPUShaderModule,
        vertexEntryPoint: String?,
        vertexConstants: [SwiftWebGPUConstantEntryDesc],
        vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc],
        topology: SwiftPrimitiveTopology,
        stripIndexFormat: SwiftIndexFormat?,
        frontFace: SwiftFrontFace,
        cullMode: SwiftCullMode,
        unclippedDepth: Bool,
        depthStencil: SwiftWebGPUDepthStencilDesc?,
        sampleCount: UInt32,
        sampleMask: UInt32,
        alphaToCoverageEnabled: Bool,
        fragmentModule: SwiftWebGPUShaderModule?,
        fragmentEntryPoint: String?,
        fragmentConstants: [SwiftWebGPUConstantEntryDesc],
        colorTargets: [SwiftWebGPUColorTargetDesc],
        completion: @escaping @Sendable (SwiftWebGPURenderPipeline?, UInt8, String?) -> Void
    ) {
        let instance = device.instanceRef
        instance?.enterPendingAsyncWork()
        device.pipelineCache.runAsync {
            let res = compile(
                device: device,
                label: label,
                layout: layout,
                vertexModule: vertexModule,
                vertexEntryPoint: vertexEntryPoint,
                vertexConstants: vertexConstants,
                vertexBuffers: vertexBuffers,
                topology: topology,
                stripIndexFormat: stripIndexFormat,
                frontFace: frontFace,
                cullMode: cullMode,
                unclippedDepth: unclippedDepth,
                depthStencil: depthStencil,
                sampleCount: sampleCount,
                sampleMask: sampleMask,
                alphaToCoverageEnabled: alphaToCoverageEnabled,
                fragmentModule: fragmentModule,
                fragmentEntryPoint: fragmentEntryPoint,
                fragmentConstants: fragmentConstants,
                colorTargets: colorTargets
            )
            if let instance {
                instance.scheduleWork {
                    completion(res.pipeline, res.reason.rawValue, res.error)
                }
                instance.leavePendingAsyncWork()
            } else {
                completion(res.pipeline, res.reason.rawValue, res.error)
            }
        }
    }

    public func getBindGroupLayout(index: UInt32) -> SwiftWebGPUBindGroupLayout {
        guard let device = deviceRef else {
            return SwiftWebGPUBindGroupLayout.createInvalid(device: nil)
        }
        guard isValid, Int(index) < pipelineLayout.bindGroupLayouts.count else {
            device.generateValidationError("GPURenderPipeline.getBindGroupLayout: index \(index) out of range")
            return SwiftWebGPUBindGroupLayout.createInvalid(device: device)
        }
        return pipelineLayout.bindGroupLayouts[Int(index)]
    }

    public func setLabel(_ label: String) {
        mutableLock.withLock { $0.labelStorage = label }
    }
}
