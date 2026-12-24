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
internal import Synchronization
#if canImport(wgsl)
internal import wgsl

private func swiftTextureFormat(from texelFormat: TexelFormat) -> SwiftTextureFormat {
    switch texelFormat {
    case .bgra8unorm: .bgra8unorm
    case .r16float: .r16float
    case .r16sint: .r16sint
    case .r16snorm: .r16snorm
    case .r16uint: .r16uint
    case .r16unorm: .r16unorm
    case .r32float: .r32float
    case .r32sint: .r32sint
    case .r32uint: .r32uint
    case .r8sint: .r8sint
    case .r8snorm: .r8snorm
    case .r8uint: .r8uint
    case .r8unorm: .r8unorm
    case .rg11b10ufloat: .rg11b10ufloat
    case .rg16float: .rg16float
    case .rg16sint: .rg16sint
    case .rg16snorm: .rg16snorm
    case .rg16uint: .rg16uint
    case .rg16unorm: .rg16unorm
    case .rg32float: .rg32float
    case .rg32sint: .rg32sint
    case .rg32uint: .rg32uint
    case .rg8sint: .rg8sint
    case .rg8snorm: .rg8snorm
    case .rg8uint: .rg8uint
    case .rg8unorm: .rg8unorm
    case .rgb10a2uint: .rgb10a2uint
    case .rgb10a2unorm: .rgb10a2unorm
    case .rgba16float: .rgba16float
    case .rgba16sint: .rgba16sint
    case .rgba16snorm: .rgba16snorm
    case .rgba16uint: .rgba16uint
    case .rgba16unorm: .rgba16unorm
    case .rgba32float: .rgba32float
    case .rgba32sint: .rgba32sint
    case .rgba32uint: .rgba32uint
    case .rgba8sint: .rgba8sint
    case .rgba8snorm: .rgba8snorm
    case .rgba8uint: .rgba8uint
    case .rgba8unorm: .rgba8unorm
    }
}

private func wgslTexelFormat(from format: SwiftTextureFormat) -> TexelFormat {
    switch format {
    case .bgra8unorm: .bgra8unorm
    case .r16float: .r16float
    case .r16sint: .r16sint
    case .r16snorm: .r16snorm
    case .r16uint: .r16uint
    case .r16unorm: .r16unorm
    case .r32float: .r32float
    case .r32sint: .r32sint
    case .r32uint: .r32uint
    case .r8sint: .r8sint
    case .r8snorm: .r8snorm
    case .r8uint: .r8uint
    case .r8unorm: .r8unorm
    case .rg11b10ufloat: .rg11b10ufloat
    case .rg16float: .rg16float
    case .rg16sint: .rg16sint
    case .rg16snorm: .rg16snorm
    case .rg16uint: .rg16uint
    case .rg16unorm: .rg16unorm
    case .rg32float: .rg32float
    case .rg32sint: .rg32sint
    case .rg32uint: .rg32uint
    case .rg8sint: .rg8sint
    case .rg8snorm: .rg8snorm
    case .rg8uint: .rg8uint
    case .rg8unorm: .rg8unorm
    case .rgb10a2uint: .rgb10a2uint
    case .rgb10a2unorm: .rgb10a2unorm
    case .rgba16float: .rgba16float
    case .rgba16sint: .rgba16sint
    case .rgba16snorm: .rgba16snorm
    case .rgba16uint: .rgba16uint
    case .rgba16unorm: .rgba16unorm
    case .rgba32float: .rgba32float
    case .rgba32sint: .rgba32sint
    case .rgba32uint: .rgba32uint
    case .rgba8sint: .rgba8sint
    case .rgba8snorm: .rgba8snorm
    case .rgba8uint: .rgba8uint
    case .rgba8unorm: .rgba8unorm
    default: .rgba8unorm
    }
}

private func swiftBufferBindingType(_ t: WGSLBufferBindingType) -> SwiftBufferBindingType {
    switch t {
    case .uniform: .uniform
    case .storage: .storage
    case .readOnlyStorage: .readOnlyStorage
    }
}

private func wgslBufferBindingType(_ t: SwiftBufferBindingType) -> WGSLBufferBindingType {
    switch t {
    case .uniform: .uniform
    case .storage: .storage
    case .readOnlyStorage: .readOnlyStorage
    }
}

private func swiftSamplerBindingType(_ t: WGSLSamplerBindingType) -> SwiftSamplerBindingType {
    switch t {
    case .filtering: .filtering
    case .nonFiltering: .nonFiltering
    case .comparison: .comparison
    }
}

private func wgslSamplerBindingType(_ t: SwiftSamplerBindingType) -> WGSLSamplerBindingType {
    switch t {
    case .filtering: .filtering
    case .nonFiltering: .nonFiltering
    case .comparison: .comparison
    }
}

private func swiftTextureSampleType(_ t: WGSLTextureSampleType) -> SwiftTextureSampleType {
    switch t {
    case .float: .float
    case .unfilterableFloat: .unfilterableFloat
    case .depth: .depth
    case .signedInt: .sint
    case .unsignedInt: .uint
    }
}

private func wgslTextureSampleType(_ t: SwiftTextureSampleType) -> WGSLTextureSampleType {
    switch t {
    case .float: .float
    case .unfilterableFloat: .unfilterableFloat
    case .depth: .depth
    case .sint: .signedInt
    case .uint: .unsignedInt
    }
}

private func swiftTextureViewDimension(_ d: WGSLTextureViewDimension) -> SwiftTextureViewDimension {
    switch d {
    case .oneDimensional: .d1
    case .twoDimensional: .d2
    case .twoDimensionalArray: .d2Array
    case .cube: .cube
    case .cubeArray: .cubeArray
    case .threeDimensional: .d3
    }
}

private func wgslTextureViewDimension(_ d: SwiftTextureViewDimension) -> WGSLTextureViewDimension {
    switch d {
    case .d1: .oneDimensional
    case .d2: .twoDimensional
    case .d2Array: .twoDimensionalArray
    case .cube: .cube
    case .cubeArray: .cubeArray
    case .d3: .threeDimensional
    }
}

private func swiftStorageTextureAccess(_ a: WGSLStorageTextureAccess) -> SwiftStorageTextureAccess {
    switch a {
    case .writeOnly: .writeOnly
    case .readOnly: .readOnly
    case .readWrite: .readWrite
    }
}

private func wgslStorageTextureAccess(_ a: SwiftStorageTextureAccess) -> WGSLStorageTextureAccess {
    switch a {
    case .writeOnly: .writeOnly
    case .readOnly: .readOnly
    case .readWrite: .readWrite
    }
}
#endif

// MARK: - SwiftWebGPUBindGroupLayout

struct SwiftBGLEntry: Sendable {
    enum Kind: Sendable {
        case buffer(type: SwiftBufferBindingType, hasDynamicOffset: Bool, minBindingSize: UInt64)
        case sampler(type: SwiftSamplerBindingType)
        case texture(sampleType: SwiftTextureSampleType, viewDimension: SwiftTextureViewDimension, multisampled: Bool)
        case storageTexture(access: SwiftStorageTextureAccess, format: SwiftTextureFormat, viewDimension: SwiftTextureViewDimension)
        case externalTexture
    }

    let binding: UInt32
    var visibility: SwiftShaderStage
    let kind: Kind
    var vertexArgIndex: UInt32?
    var vertexSizeIndex: UInt32?
    var vertexDynamicOffsetIndex: UInt32?
    var fragmentArgIndex: UInt32?
    var fragmentSizeIndex: UInt32?
    var fragmentDynamicOffsetIndex: UInt32?
    var computeArgIndex: UInt32?
    var computeSizeIndex: UInt32?
    var computeDynamicOffsetIndex: UInt32?
}

public final class SwiftWebGPUBindGroupLayout: Sendable {
    private struct MutableFields: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        let vertexArgumentEncoder: SendableMetalRef<any MTLArgumentEncoder>?
        let fragmentArgumentEncoder: SendableMetalRef<any MTLArgumentEncoder>?
        let computeArgumentEncoder: SendableMetalRef<any MTLArgumentEncoder>?
        var labelStorage: String
    }

    private let mutableLock: Mutex<MutableFields>
    let entries: [SwiftBGLEntry]
    let entryByBinding: [UInt32: SwiftBGLEntry]
    let dynamicOffsetCount: Int
    let isAutoGenerated: Bool
    public let isValid: Bool

    var deviceRef: SwiftWebGPUDevice? { mutableLock.withLock { $0.deviceRef } }
    var vertexArgumentEncoder: (any MTLArgumentEncoder)? { mutableLock.withLock { $0.vertexArgumentEncoder }?.value }
    var fragmentArgumentEncoder: (any MTLArgumentEncoder)? { mutableLock.withLock { $0.fragmentArgumentEncoder }?.value }
    var computeArgumentEncoder: (any MTLArgumentEncoder)? { mutableLock.withLock { $0.computeArgumentEncoder }?.value }

    init(
        device: SwiftWebGPUDevice?,
        entries: [SwiftBGLEntry],
        vertexEncoder: (any MTLArgumentEncoder)?,
        fragmentEncoder: (any MTLArgumentEncoder)?,
        computeEncoder: (any MTLArgumentEncoder)?,
        isAutoGenerated: Bool,
        label: String,
        isValid: Bool
    ) {
        self.mutableLock = Mutex(
            MutableFields(
                deviceRef: device,
                vertexArgumentEncoder: vertexEncoder.map(SendableMetalRef.init),
                fragmentArgumentEncoder: fragmentEncoder.map(SendableMetalRef.init),
                computeArgumentEncoder: computeEncoder.map(SendableMetalRef.init),
                labelStorage: label
            )
        )
        self.entries = entries
        var map: [UInt32: SwiftBGLEntry] = [:]
        var dynCount = 0
        for e in entries {
            map[e.binding] = e
            if case .buffer(_, let hasDyn, _) = e.kind, hasDyn {
                dynCount += 1
            }
        }
        self.entryByBinding = map
        self.dynamicOffsetCount = dynCount
        self.isAutoGenerated = isAutoGenerated
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?) -> SwiftWebGPUBindGroupLayout {
        SwiftWebGPUBindGroupLayout(
            device: device,
            entries: [],
            vertexEncoder: nil,
            fragmentEncoder: nil,
            computeEncoder: nil,
            isAutoGenerated: false,
            label: "",
            isValid: false
        )
    }

    private static func makeArgumentEncoder(
        device: any MTLDevice,
        entries: [SwiftBGLEntry],
        stage: SwiftShaderStage
    ) -> (any MTLArgumentEncoder)? {
        var descriptors: [MTLArgumentDescriptor] = []
        for e in entries where e.visibility.contains(stage) {
            let argIdx: UInt32?
            let sizeIdx: UInt32?
            switch stage {
            case .vertex:
                argIdx = e.vertexArgIndex
                sizeIdx = e.vertexSizeIndex
            case .fragment:
                argIdx = e.fragmentArgIndex
                sizeIdx = e.fragmentSizeIndex
            default:
                argIdx = e.computeArgIndex
                sizeIdx = e.computeSizeIndex
            }
            guard let idx = argIdx else { continue }
            let desc = MTLArgumentDescriptor()
            desc.index = Int(idx)
            switch e.kind {
            case .buffer(let type, _, _):
                desc.dataType = .pointer
                desc.access = type == .storage ? .readWrite : .readOnly
                descriptors.append(desc)
                if let sIdx = sizeIdx {
                    let sDesc = MTLArgumentDescriptor()
                    sDesc.index = Int(sIdx)
                    sDesc.dataType = .uint
                    sDesc.access = .readOnly
                    descriptors.append(sDesc)
                }
            case .sampler:
                desc.dataType = .sampler
                desc.access = .readOnly
                descriptors.append(desc)
            case .texture(_, let dim, let ms):
                desc.dataType = .texture
                desc.textureType = SwiftWebGPUMetal.textureViewType(dim, sampleCount: ms ? 4 : 1)
                desc.access = .readOnly
                descriptors.append(desc)
            case .storageTexture(let access, _, let dim):
                desc.dataType = .texture
                desc.textureType = SwiftWebGPUMetal.textureViewType(dim, sampleCount: 1)
                desc.access =
                    switch access {
                    case .readOnly: .readOnly
                    case .writeOnly: .writeOnly
                    case .readWrite: .readWrite
                    }
                descriptors.append(desc)
            case .externalTexture:
                desc.dataType = .texture
                desc.textureType = .type2D
                desc.access = .readOnly
                descriptors.append(desc)
            }
        }
        guard !descriptors.isEmpty else { return nil }
        return device.makeArgumentEncoder(arguments: descriptors)
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        entries rawEntries: [SwiftWebGPUBindGroupLayoutEntryDesc]
    ) -> SwiftWebGPUBindGroupLayout {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if rawEntries.count > Int(device.limitsValue.maxBindingsPerBindGroup) {
            device.generateValidationError("GPUBindGroupLayoutDescriptor: too many bindings")
            return createInvalid(device: device)
        }

        var seenBindings: Set<UInt32> = []
        var parsed: [SwiftBGLEntry] = []
        parsed.reserveCapacity(rawEntries.count)
        var vIdx: UInt32 = 0
        var fIdx: UInt32 = 0
        var cIdx: UInt32 = 0
        var vDyn: UInt32 = 0
        var fDyn: UInt32 = 0
        var cDyn: UInt32 = 0

        let sorted = rawEntries.sorted { $0.binding < $1.binding }
        for raw in sorted {
            if !seenBindings.insert(raw.binding).inserted {
                device.generateValidationError("GPUBindGroupLayoutDescriptor: duplicate binding \(raw.binding)")
                return createInvalid(device: device)
            }
            let vis = SwiftShaderStage(rawValue: raw.visibilityRaw)
            let kind: SwiftBGLEntry.Kind
            let needsSizeSlot: Bool
            let isDynamic: Bool
            switch raw.bindingKind {
            case 0:
                let bType = SwiftBufferBindingType(rawValue: raw.bufferTypeRaw) ?? .uniform
                kind = .buffer(type: bType, hasDynamicOffset: raw.hasDynamicOffset, minBindingSize: raw.minBindingSize)
                needsSizeSlot = (bType == .storage || bType == .readOnlyStorage)
                isDynamic = raw.hasDynamicOffset
            case 1:
                kind = .sampler(type: SwiftSamplerBindingType(rawValue: raw.samplerTypeRaw) ?? .filtering)
                needsSizeSlot = false
                isDynamic = false
            case 2:
                kind = .texture(
                    sampleType: SwiftTextureSampleType(rawValue: raw.textureSampleTypeRaw) ?? .float,
                    viewDimension: SwiftTextureViewDimension(rawValue: raw.viewDimensionRaw) ?? .d2,
                    multisampled: raw.multisampled
                )
                needsSizeSlot = false
                isDynamic = false
            case 3:
                kind = .storageTexture(
                    access: SwiftStorageTextureAccess(rawValue: raw.storageAccessRaw) ?? .writeOnly,
                    format: SwiftTextureFormat(rawValue: raw.storageFormatRaw) ?? .rgba8unorm,
                    viewDimension: SwiftTextureViewDimension(rawValue: raw.viewDimensionRaw) ?? .d2
                )
                needsSizeSlot = false
                isDynamic = false
            case 4:
                kind = .externalTexture
                needsSizeSlot = false
                isDynamic = false
            default:
                device.generateValidationError("GPUBindGroupLayoutDescriptor: entry missing binding layout member")
                return createInvalid(device: device)
            }

            var entry = SwiftBGLEntry(binding: raw.binding, visibility: vis, kind: kind)
            if vis.contains(.vertex) {
                entry.vertexArgIndex = vIdx
                vIdx += 1
                if needsSizeSlot {
                    entry.vertexSizeIndex = vIdx
                    vIdx += 1
                }
                if isDynamic {
                    entry.vertexDynamicOffsetIndex = vDyn
                    vDyn += 1
                }
            }
            if vis.contains(.fragment) {
                entry.fragmentArgIndex = fIdx
                fIdx += 1
                if needsSizeSlot {
                    entry.fragmentSizeIndex = fIdx
                    fIdx += 1
                }
                if isDynamic {
                    entry.fragmentDynamicOffsetIndex = fDyn
                    fDyn += 1
                }
            }
            if vis.contains(.compute) {
                entry.computeArgIndex = cIdx
                cIdx += 1
                if needsSizeSlot {
                    entry.computeSizeIndex = cIdx
                    cIdx += 1
                }
                if isDynamic {
                    entry.computeDynamicOffsetIndex = cDyn
                    cDyn += 1
                }
            }
            parsed.append(entry)
        }

        let vEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .vertex)
        let fEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .fragment)
        let cEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .compute)
        return SwiftWebGPUBindGroupLayout(
            device: device,
            entries: parsed,
            vertexEncoder: vEnc,
            fragmentEncoder: fEnc,
            computeEncoder: cEnc,
            isAutoGenerated: false,
            label: label,
            isValid: true
        )
    }

    #if canImport(wgsl)
    static func createFromWGSLGroups(
        device: SwiftWebGPUDevice,
        groupIndex: UInt32,
        groups: [WGSLBindGroupLayout]
    ) -> SwiftWebGPUBindGroupLayout {
        var parsed: [SwiftBGLEntry] = []
        var indexByWebBinding: [UInt32: Int] = [:]
        var deferredArrayLengths: [(webBinding: UInt32, visibility: SwiftShaderStage, metalIndex: UInt32)] = []

        for group in groups {
            for e in group.entries {
                let vis = SwiftShaderStage(rawValue: e.visibility.rawValue)
                if !e.name.isEmpty && e.name.hasSuffix("_ArrayLength") {
                    deferredArrayLengths.append((webBinding: e.webBinding, visibility: vis, metalIndex: e.binding))
                    continue
                }
                let kind: SwiftBGLEntry.Kind =
                    switch e.bindingMember {
                    case .buffer(let b):
                        .buffer(
                            type: swiftBufferBindingType(b.type),
                            hasDynamicOffset: b.hasDynamicOffset,
                            minBindingSize: b.minBindingSize
                        )
                    case .sampler(let s):
                        .sampler(type: swiftSamplerBindingType(s.type))
                    case .texture(let t):
                        .texture(
                            sampleType: swiftTextureSampleType(t.sampleType),
                            viewDimension: swiftTextureViewDimension(t.viewDimension),
                            multisampled: t.multisampled
                        )
                    case .storageTexture(let st):
                        .storageTexture(
                            access: swiftStorageTextureAccess(st.access),
                            format: swiftTextureFormat(from: st.format),
                            viewDimension: swiftTextureViewDimension(st.viewDimension)
                        )
                    case .externalTexture:
                        .externalTexture
                    }
                let webBinding = e.webBinding
                if let existingIdx = indexByWebBinding[webBinding] {
                    parsed[existingIdx].visibility.formUnion(vis)
                    if vis.contains(.vertex) {
                        parsed[existingIdx].vertexArgIndex = e.vertexArgumentBufferIndex ?? e.binding
                        if let sz = e.vertexArgumentBufferSizeIndex { parsed[existingIdx].vertexSizeIndex = sz }
                        if let dyn = e.vertexBufferDynamicOffset { parsed[existingIdx].vertexDynamicOffsetIndex = dyn }
                    }
                    if vis.contains(.fragment) {
                        parsed[existingIdx].fragmentArgIndex = e.fragmentArgumentBufferIndex ?? e.binding
                        if let sz = e.fragmentArgumentBufferSizeIndex { parsed[existingIdx].fragmentSizeIndex = sz }
                        if let dyn = e.fragmentBufferDynamicOffset { parsed[existingIdx].fragmentDynamicOffsetIndex = dyn }
                    }
                    if vis.contains(.compute) {
                        parsed[existingIdx].computeArgIndex = e.computeArgumentBufferIndex ?? e.binding
                        if let sz = e.computeArgumentBufferSizeIndex { parsed[existingIdx].computeSizeIndex = sz }
                        if let dyn = e.computeBufferDynamicOffset { parsed[existingIdx].computeDynamicOffsetIndex = dyn }
                    }
                } else {
                    var entry = SwiftBGLEntry(binding: webBinding, visibility: vis, kind: kind)
                    if vis.contains(.vertex) {
                        entry.vertexArgIndex = e.vertexArgumentBufferIndex ?? e.binding
                        entry.vertexSizeIndex = e.vertexArgumentBufferSizeIndex
                        entry.vertexDynamicOffsetIndex = e.vertexBufferDynamicOffset
                    }
                    if vis.contains(.fragment) {
                        entry.fragmentArgIndex = e.fragmentArgumentBufferIndex ?? e.binding
                        entry.fragmentSizeIndex = e.fragmentArgumentBufferSizeIndex
                        entry.fragmentDynamicOffsetIndex = e.fragmentBufferDynamicOffset
                    }
                    if vis.contains(.compute) {
                        entry.computeArgIndex = e.computeArgumentBufferIndex ?? e.binding
                        entry.computeSizeIndex = e.computeArgumentBufferSizeIndex
                        entry.computeDynamicOffsetIndex = e.computeBufferDynamicOffset
                    }
                    indexByWebBinding[webBinding] = parsed.count
                    parsed.append(entry)
                }
            }
        }

        for lengthEntry in deferredArrayLengths {
            guard let ownerIdx = indexByWebBinding[lengthEntry.webBinding] else { continue }
            if lengthEntry.visibility.contains(.vertex) {
                parsed[ownerIdx].vertexSizeIndex = lengthEntry.metalIndex
            }
            if lengthEntry.visibility.contains(.fragment) {
                parsed[ownerIdx].fragmentSizeIndex = lengthEntry.metalIndex
            }
            if lengthEntry.visibility.contains(.compute) {
                parsed[ownerIdx].computeSizeIndex = lengthEntry.metalIndex
            }
        }

        parsed.sort { $0.binding < $1.binding }
        let vEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .vertex)
        let fEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .fragment)
        let cEnc = makeArgumentEncoder(device: device.mtlDevice, entries: parsed, stage: .compute)
        return SwiftWebGPUBindGroupLayout(
            device: device,
            entries: parsed,
            vertexEncoder: vEnc,
            fragmentEncoder: fEnc,
            computeEncoder: cEnc,
            isAutoGenerated: true,
            label: "AutoBindGroupLayout_\(groupIndex)",
            isValid: true
        )
    }

    func toWGSLLayoutGroup(groupIndex: UInt32) -> WGSLBindGroupLayout {
        let wgslEntries = entries.map { e -> WGSLBindGroupLayoutEntry in
            let member: WGSLBindingMember =
                switch e.kind {
                case .buffer(let t, let dyn, let minSz):
                    .buffer(WGSLBufferBindingLayout(type: wgslBufferBindingType(t), hasDynamicOffset: dyn, minBindingSize: minSz))
                case .sampler(let t):
                    .sampler(WGSLSamplerBindingLayout(type: wgslSamplerBindingType(t)))
                case .texture(let st, let vd, let ms):
                    .texture(
                        WGSLTextureBindingLayout(
                            sampleType: wgslTextureSampleType(st),
                            viewDimension: wgslTextureViewDimension(vd),
                            multisampled: ms
                        )
                    )
                case .storageTexture(let acc, let fmt, let vd):
                    .storageTexture(
                        WGSLStorageTextureBindingLayout(
                            access: wgslStorageTextureAccess(acc),
                            format: wgslTexelFormat(from: fmt),
                            viewDimension: wgslTextureViewDimension(vd)
                        )
                    )
                case .externalTexture:
                    .externalTexture
                }
            return WGSLBindGroupLayoutEntry(
                binding: e.binding,
                webBinding: 0,
                visibility: ShaderStageSet(rawValue: e.visibility.rawValue),
                bindingMember: member,
                name: "",
                vertexArgumentBufferIndex: e.vertexArgIndex,
                vertexArgumentBufferSizeIndex: e.vertexSizeIndex,
                vertexBufferDynamicOffset: e.vertexDynamicOffsetIndex,
                fragmentArgumentBufferIndex: e.fragmentArgIndex,
                fragmentArgumentBufferSizeIndex: e.fragmentSizeIndex,
                fragmentBufferDynamicOffset: e.fragmentDynamicOffsetIndex,
                computeArgumentBufferIndex: e.computeArgIndex,
                computeArgumentBufferSizeIndex: e.computeSizeIndex,
                computeBufferDynamicOffset: e.computeDynamicOffsetIndex
            )
        }
        return WGSLBindGroupLayout(group: groupIndex, entries: wgslEntries)
    }
    #endif

    public func setLabel(_ label: String) {
        mutableLock.withLock { $0.labelStorage = label }
    }
}

// MARK: - SwiftWebGPUPipelineLayout

public final class SwiftWebGPUPipelineLayout: Sendable {
    private struct MutableFields: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        var labelStorage: String
    }

    private let mutableLock: Mutex<MutableFields>
    let bindGroupLayouts: [SwiftWebGPUBindGroupLayout]
    let isAutogenerated: Bool
    let isAutoImmediateSize: Bool
    let immediateSize: UInt32
    public let isValid: Bool

    var deviceRef: SwiftWebGPUDevice? { mutableLock.withLock { $0.deviceRef } }

    init(
        device: SwiftWebGPUDevice,
        bindGroupLayouts: [SwiftWebGPUBindGroupLayout],
        isAutogenerated: Bool,
        isAutoImmediateSize: Bool,
        immediateSize: UInt32,
        label: String,
        isValid: Bool
    ) {
        self.mutableLock = Mutex(MutableFields(deviceRef: device, labelStorage: label))
        self.bindGroupLayouts = bindGroupLayouts
        self.isAutogenerated = isAutogenerated
        self.isAutoImmediateSize = isAutoImmediateSize
        self.immediateSize = immediateSize
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUPipelineLayout {
        SwiftWebGPUPipelineLayout(
            device: device,
            bindGroupLayouts: [],
            isAutogenerated: false,
            isAutoImmediateSize: false,
            immediateSize: 0,
            label: "",
            isValid: false
        )
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        bindGroupLayouts: [SwiftWebGPUBindGroupLayout],
        isAutogenerated: Bool,
        isAutoImmediateSize: Bool,
        immediateSize: UInt32
    ) -> SwiftWebGPUPipelineLayout {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if isAutogenerated && bindGroupLayouts.isEmpty {
            return SwiftWebGPUPipelineLayout(
                device: device,
                bindGroupLayouts: [],
                isAutogenerated: true,
                isAutoImmediateSize: isAutoImmediateSize,
                immediateSize: immediateSize,
                label: label,
                isValid: true
            )
        }
        if bindGroupLayouts.count > Int(device.limitsValue.maxBindGroups) {
            device.generateValidationError("GPUPipelineLayoutDescriptor: too many bindGroupLayouts")
            return createInvalid(device: device)
        }
        if immediateSize > device.limitsValue.maxImmediateSize || (immediateSize % 4) != 0 {
            device.generateValidationError("GPUPipelineLayoutDescriptor: invalid immediateSize")
            return createInvalid(device: device)
        }
        for bgl in bindGroupLayouts where !bgl.isValid || bgl.deviceRef !== device {
            device.generateValidationError("GPUPipelineLayoutDescriptor: invalid bindGroupLayout")
            return createInvalid(device: device)
        }
        return SwiftWebGPUPipelineLayout(
            device: device,
            bindGroupLayouts: bindGroupLayouts,
            isAutogenerated: isAutogenerated,
            isAutoImmediateSize: isAutoImmediateSize,
            immediateSize: immediateSize,
            label: label,
            isValid: true
        )
    }

    #if canImport(wgsl)
    func toWGSLLayoutGroups() -> [WGSLBindGroupLayout] {
        bindGroupLayouts.enumerated()
            .map { idx, bgl in
                bgl.toWGSLLayoutGroup(groupIndex: UInt32(idx))
            }
    }
    #endif

    public func setLabel(_ label: String) {
        mutableLock.withLock { $0.labelStorage = label }
    }
}

// MARK: - SwiftWebGPUBindGroup

struct SwiftBoundResourceUsage {
    let resource: any MTLResource
    let usage: MTLResourceUsage
    let stages: MTLRenderStages
}

public final class SwiftWebGPUBindGroup {
    weak var deviceRef: SwiftWebGPUDevice?
    let layout: SwiftWebGPUBindGroupLayout
    let vertexArgumentBuffer: (any MTLBuffer)?
    let fragmentArgumentBuffer: (any MTLBuffer)?
    let computeArgumentBuffer: (any MTLBuffer)?
    let resources: [SwiftBoundResourceUsage]
    let externalTextures: [SwiftWebGPUExternalTexture]
    public let isValid: Bool
    private var labelStorage: String = ""

    init(
        device: SwiftWebGPUDevice,
        layout: SwiftWebGPUBindGroupLayout,
        vertexBuffer: (any MTLBuffer)?,
        fragmentBuffer: (any MTLBuffer)?,
        computeBuffer: (any MTLBuffer)?,
        resources: [SwiftBoundResourceUsage],
        externalTextures: [SwiftWebGPUExternalTexture],
        label: String,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.layout = layout
        self.vertexArgumentBuffer = vertexBuffer
        self.fragmentArgumentBuffer = fragmentBuffer
        self.computeArgumentBuffer = computeBuffer
        self.resources = resources
        self.externalTextures = externalTextures
        self.labelStorage = label
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUBindGroup {
        SwiftWebGPUBindGroup(
            device: device,
            layout: SwiftWebGPUBindGroupLayout.createInvalid(device: device),
            vertexBuffer: nil,
            fragmentBuffer: nil,
            computeBuffer: nil,
            resources: [],
            externalTextures: [],
            label: "",
            isValid: false
        )
    }

    private static func encodeStage(
        device: SwiftWebGPUDevice,
        encoder: (any MTLArgumentEncoder)?,
        stage: SwiftShaderStage,
        layout: SwiftWebGPUBindGroupLayout,
        entries: [SwiftWebGPUBindGroupEntryDesc]
    ) -> (any MTLBuffer)? {
        guard let encoder, encoder.encodedLength > 0 else { return nil }
        guard let argBuf = device.makeBufferSafe(length: encoder.encodedLength, options: .storageModeShared) else {
            return nil
        }
        encoder.setArgumentBuffer(argBuf, offset: 0)
        for entryDesc in entries {
            guard let bglEntry = layout.entryByBinding[entryDesc.binding], bglEntry.visibility.contains(stage) else {
                continue
            }
            let argIdx: UInt32?
            let sizeIdx: UInt32?
            switch stage {
            case .vertex:
                argIdx = bglEntry.vertexArgIndex
                sizeIdx = bglEntry.vertexSizeIndex
            case .fragment:
                argIdx = bglEntry.fragmentArgIndex
                sizeIdx = bglEntry.fragmentSizeIndex
            default:
                argIdx = bglEntry.computeArgIndex
                sizeIdx = bglEntry.computeSizeIndex
            }
            guard let idx = argIdx else { continue }
            switch entryDesc.resourceKind {
            case 0: // Buffer
                if let buf = entryDesc.buffer, let mtlBuf = buf.mtlBuffer ?? device.placeholderBuffer() {
                    let offset = Int(min(entryDesc.bufferOffset, UInt64(mtlBuf.length)))
                    encoder.setBuffer(mtlBuf, offset: offset, index: Int(idx))
                    if let sIdx = sizeIdx {
                        let resolvedSize: UInt64
                        if entryDesc.hasBufferSize {
                            resolvedSize = entryDesc.bufferSize
                        } else if buf.size >= entryDesc.bufferOffset {
                            resolvedSize = buf.size - entryDesc.bufferOffset
                        } else {
                            resolvedSize = 0
                        }
                        encoder.setConstantUInt32(UInt32(min(resolvedSize, UInt64(UInt32.max))), at: Int(sIdx))
                    }
                }
            case 1: // Sampler
                if let samp = entryDesc.sampler, let mtlSamp = samp.mtlSamplerState ?? device.placeholderSampler() {
                    encoder.setSamplerState(mtlSamp, index: Int(idx))
                }
            case 2: // TextureView
                if let tv = entryDesc.textureView, let mtlTex = tv.mtlTexture ?? device.placeholderTexture() {
                    encoder.setTexture(mtlTex, index: Int(idx))
                }
            case 3: // Texture
                if let tex = entryDesc.texture, let mtlTex = tex.mtlTexture ?? device.placeholderTexture() {
                    encoder.setTexture(mtlTex, index: Int(idx))
                }
            case 4: // ExternalTexture
                if let ext = entryDesc.externalTexture, let mtlTex = ext.textures.0 ?? device.placeholderTexture() {
                    encoder.setTexture(mtlTex, index: Int(idx))
                }
            default:
                break
            }
        }
        return argBuf
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        layout: SwiftWebGPUBindGroupLayout,
        entries: [SwiftWebGPUBindGroupEntryDesc]
    ) -> SwiftWebGPUBindGroup {
        if device.isLost() || device.isDestroyed || !layout.isValid || layout.deviceRef !== device {
            device.generateValidationError("GPUBindGroupDescriptor: invalid bind group layout")
            return createInvalid(device: device)
        }
        if entries.count != layout.entries.count {
            device.generateValidationError("GPUBindGroupDescriptor: entry count mismatch with layout")
            return createInvalid(device: device)
        }

        var boundResources: [SwiftBoundResourceUsage] = []
        var extTextures: [SwiftWebGPUExternalTexture] = []
        for entryDesc in entries {
            guard let bglEntry = layout.entryByBinding[entryDesc.binding] else {
                device.generateValidationError("GPUBindGroupDescriptor: binding \(entryDesc.binding) not in layout")
                return createInvalid(device: device)
            }
            var stages: MTLRenderStages = []
            if bglEntry.visibility.contains(.vertex) { stages.insert(.vertex) }
            if bglEntry.visibility.contains(.fragment) { stages.insert(.fragment) }
            switch entryDesc.resourceKind {
            case 0:
                guard let buf = entryDesc.buffer, buf.isValid, buf.deviceRef === device else {
                    device.generateValidationError("GPUBindGroupDescriptor: invalid buffer binding")
                    return createInvalid(device: device)
                }
                if let mtlBuf = buf.mtlBuffer {
                    let u: MTLResourceUsage = if case .buffer(.storage, _, _) = bglEntry.kind { [.read, .write] } else { .read }
                    boundResources.append(SwiftBoundResourceUsage(resource: mtlBuf, usage: u, stages: stages))
                }
            case 1:
                guard let samp = entryDesc.sampler, samp.isValid, samp.deviceRef === device else {
                    device.generateValidationError("GPUBindGroupDescriptor: invalid sampler binding")
                    return createInvalid(device: device)
                }
            case 2:
                guard let tv = entryDesc.textureView, tv.isValid, tv.deviceRef === device else {
                    device.generateValidationError("GPUBindGroupDescriptor: invalid texture view binding")
                    return createInvalid(device: device)
                }
                if let mtlTex = tv.mtlTexture {
                    let u: MTLResourceUsage =
                        if case .storageTexture(let acc, _, _) = bglEntry.kind {
                            acc == .readOnly ? .read : (acc == .writeOnly ? .write : [.read, .write])
                        } else {
                            .read
                        }
                    boundResources.append(SwiftBoundResourceUsage(resource: mtlTex, usage: u, stages: stages))
                }
            case 3:
                guard let tex = entryDesc.texture, tex.isValid, tex.deviceRef === device else {
                    device.generateValidationError("GPUBindGroupDescriptor: invalid texture binding")
                    return createInvalid(device: device)
                }
                if let mtlTex = tex.mtlTexture {
                    boundResources.append(SwiftBoundResourceUsage(resource: mtlTex, usage: .read, stages: stages))
                }
            case 4:
                guard let ext = entryDesc.externalTexture, ext.isValid, ext.deviceRef === device else {
                    device.generateValidationError("GPUBindGroupDescriptor: invalid external texture binding")
                    return createInvalid(device: device)
                }
                extTextures.append(ext)
                if let t0 = ext.textures.0 {
                    boundResources.append(SwiftBoundResourceUsage(resource: t0, usage: .read, stages: stages))
                }
                if let t1 = ext.textures.1 {
                    boundResources.append(SwiftBoundResourceUsage(resource: t1, usage: .read, stages: stages))
                }
            default:
                break
            }
        }

        let vBuf = encodeStage(device: device, encoder: layout.vertexArgumentEncoder, stage: .vertex, layout: layout, entries: entries)
        let fBuf = encodeStage(device: device, encoder: layout.fragmentArgumentEncoder, stage: .fragment, layout: layout, entries: entries)
        let cBuf = encodeStage(device: device, encoder: layout.computeArgumentEncoder, stage: .compute, layout: layout, entries: entries)
        return SwiftWebGPUBindGroup(
            device: device,
            layout: layout,
            vertexBuffer: vBuf,
            fragmentBuffer: fBuf,
            computeBuffer: cBuf,
            resources: boundResources,
            externalTextures: extTextures,
            label: label,
            isValid: true
        )
    }

    public func updateExternalTextures(_ externalTexture: SwiftWebGPUExternalTexture) -> Bool {
        externalTextures.contains { $0 === externalTexture }
    }

    public func setLabel(_ label: String) {
        labelStorage = label
    }
}
