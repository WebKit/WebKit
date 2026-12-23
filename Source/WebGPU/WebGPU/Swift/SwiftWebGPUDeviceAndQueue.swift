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
public import IOSurface
internal import Metal
internal import Synchronization

// MARK: - SwiftImmediateBufferPool (GPU-Synchronized Reusable Immediate-Data Slab Ring)

internal final class SwiftImmediateBufferPool: Sendable {
    static let slabSize = 65536 // 256 slots x 256-byte alignment (valid on Apple Silicon and Intel macOS)
    static let slotStride = 256
    static let maxRetainedIdleSlabs = 8

    struct Slab: Sendable {
        let id: UInt64
        let buffer: SendableMetalRef<any MTLBuffer>
        var nextOffset: Int = 0
        var activeLeases: Int = 0 // includes +1 while this slab is the active bump slab
    }

    struct PoolState: Sendable {
        var nextID: UInt64 = 1
        var activeSlab: Slab?
        var retiredSlabs: [UInt64: Slab] = [:]
        var idleSlabs: [Slab] = []
    }

    private let lock = Mutex<PoolState>(PoolState())

    func allocate(
        mtlDevice: any MTLDevice,
        alreadyLeasedByEncoder: inout Set<UInt64>
    ) -> (slabID: UInt64, buffer: any MTLBuffer, offset: Int, acquiredNewLease: Bool)? {
        let fast: (UInt64, SendableMetalRef<any MTLBuffer>, Int, Bool)? = lock.withLock { state in
            if var active = state.activeSlab, active.nextOffset + Self.slotStride <= Self.slabSize {
                let offset = active.nextOffset
                active.nextOffset &+= Self.slotStride
                let isNewLease = alreadyLeasedByEncoder.insert(active.id).inserted
                if isNewLease {
                    active.activeLeases &+= 1
                }
                state.activeSlab = active
                return (active.id, active.buffer, offset, isNewLease)
            }
            if var oldActive = state.activeSlab {
                oldActive.activeLeases &-= 1
                state.activeSlab = nil
                if oldActive.activeLeases <= 0 {
                    oldActive.nextOffset = 0
                    oldActive.activeLeases = 0
                    if state.idleSlabs.count < Self.maxRetainedIdleSlabs {
                        state.idleSlabs.append(oldActive)
                    }
                } else {
                    state.retiredSlabs[oldActive.id] = oldActive
                }
            }
            if var recycled = state.idleSlabs.popLast() {
                recycled.nextOffset = Self.slotStride
                let isNewLease = alreadyLeasedByEncoder.insert(recycled.id).inserted
                recycled.activeLeases = 1 + (isNewLease ? 1 : 0)
                state.activeSlab = recycled
                return (recycled.id, recycled.buffer, 0, isNewLease)
            }
            return nil
        }
        if let (id, bufRef, offset, newLease) = fast {
            return (id, bufRef.value, offset, newLease)
        }

        guard let newMTL = mtlDevice.makeBuffer(length: Self.slabSize, options: .storageModeShared) else {
            return nil
        }
        newMTL.label = "WebGPU.SwiftImmediatePool"
        let newRef = SendableMetalRef(value: newMTL)
        let (id, bufRef, offset, newLease): (UInt64, SendableMetalRef<any MTLBuffer>, Int, Bool) = lock.withLock { state in
            if var active = state.activeSlab, active.nextOffset + Self.slotStride <= Self.slabSize {
                let offset = active.nextOffset
                active.nextOffset &+= Self.slotStride
                let isNewLease = alreadyLeasedByEncoder.insert(active.id).inserted
                if isNewLease {
                    active.activeLeases &+= 1
                }
                state.activeSlab = active
                if state.idleSlabs.count < Self.maxRetainedIdleSlabs {
                    let id = state.nextID
                    state.nextID &+= 1
                    state.idleSlabs.append(Slab(id: id, buffer: newRef, nextOffset: 0, activeLeases: 0))
                }
                return (active.id, active.buffer, offset, isNewLease)
            }
            let id = state.nextID
            state.nextID &+= 1
            let isNewLease = alreadyLeasedByEncoder.insert(id).inserted
            let slab = Slab(id: id, buffer: newRef, nextOffset: Self.slotStride, activeLeases: 1 + (isNewLease ? 1 : 0))
            state.activeSlab = slab
            return (id, newRef, 0, isNewLease)
        }
        return (id, bufRef.value, offset, newLease)
    }

    func releaseLease(slabID: UInt64) {
        lock.withLock { state in
            if var active = state.activeSlab, active.id == slabID {
                active.activeLeases = max(active.activeLeases - 1, 1)
                if active.activeLeases == 1 {
                    active.nextOffset = 0
                }
                state.activeSlab = active
                return
            }
            if var retired = state.retiredSlabs[slabID] {
                retired.activeLeases &-= 1
                if retired.activeLeases <= 0 {
                    state.retiredSlabs.removeValue(forKey: slabID)
                    retired.nextOffset = 0
                    retired.activeLeases = 0
                    if state.idleSlabs.count < Self.maxRetainedIdleSlabs {
                        state.idleSlabs.append(retired)
                    }
                } else {
                    state.retiredSlabs[slabID] = retired
                }
            }
        }
    }

    func purge() {
        lock.withLock { state in
            state.activeSlab = nil
            state.retiredSlabs.removeAll()
            state.idleSlabs.removeAll()
        }
    }
}

// MARK: - SwiftWebGPUDevice

public final class SwiftWebGPUDevice: Sendable {
    struct ErrorScope: Sendable {
        let filter: SwiftErrorFilter
        var capturedError: (type: SwiftErrorType, message: String)?
    }

    struct DeviceState: Sendable {
        var isDestroyed: Bool = false
        var isLost: Bool = false
        var lostReason: SwiftDeviceLostReason = .unknown
        var lostMessage: String = ""
        var lostCallback: (@Sendable (UInt8, String) -> Void)? = nil
        var errorScopes: [ErrorScope] = []
        var uncapturedErrorCallback: (@Sendable (UInt8, String) -> Void)? = nil
        var pauseErrorReporting: Bool = false
        var label: String = ""
    }

    struct PlaceholderState: Sendable {
        var buffer: SendableMetalRef<any MTLBuffer>?
        var texture: SendableMetalRef<any MTLTexture>?
        var sampler: (any MTLSamplerState)?
    }

    let mtlDevice: any MTLDevice
    let adapterRef: SwiftWebGPUAdapter
    private let instanceBox: Mutex<SwiftWeakBox<SwiftWebGPUInstance>>
    let bufferMemoryTracker: SwiftBufferMemoryTracker
    let capabilities: SwiftHardwareCapabilities
    let enabledFeatures: [SwiftFeatureName]
    let enabledFeatureSet: Set<SwiftFeatureName>
    let limitsValue: SwiftLimitsValues
    let defaultQueue: SwiftWebGPUQueue
    private let stateLock = Mutex<DeviceState>(DeviceState())
    private let placeholderLock = Mutex<PlaceholderState>(PlaceholderState())
    let pipelineCache = SwiftWebGPUPipelineCache()
    let immediateBufferPool = SwiftImmediateBufferPool()
    public let isValid: Bool

    var instanceRef: SwiftWebGPUInstance? { instanceBox.withLock { $0.value } }

    init(
        mtlDevice: any MTLDevice,
        commandQueue: any MTLCommandQueue,
        adapter: SwiftWebGPUAdapter,
        instance: SwiftWebGPUInstance,
        capabilities: SwiftHardwareCapabilities,
        enabledFeatures: [SwiftFeatureName],
        limits: SwiftLimitsValues,
        label: String
    ) {
        self.mtlDevice = mtlDevice
        self.adapterRef = adapter
        self.instanceBox = Mutex(SwiftWeakBox(value: instance))
        self.bufferMemoryTracker = instance.bufferMemoryTracker
        self.capabilities = capabilities
        self.enabledFeatures = enabledFeatures
        self.enabledFeatureSet = Set(enabledFeatures)
        self.limitsValue = limits
        self.defaultQueue = SwiftWebGPUQueue(mtlCommandQueue: commandQueue)
        self.isValid = true
        self.defaultQueue.setDevice(self)
        self.stateLock.withLock { $0.label = label }
    }

    deinit {
        destroy()
    }

    func maxTotalBufferSize() -> UInt64 {
        let recommendedMax = UInt64(mtlDevice.recommendedMaxWorkingSetSize)
        #if WTF_PLATFORM_MAC
        let processBudget: UInt64 = (4 * 1024 * 1024 * 1024) * 3 / 4
        #else
        let processBudget: UInt64 = min(UInt64(ProcessInfo.processInfo.physicalMemory), 1536 * 1024 * 1024) * 3 / 4
        #endif
        return recommendedMax > 0 ? min(processBudget, recommendedMax * 3 / 4) : processBudget
    }

    public var isDestroyed: Bool {
        stateLock.withLock { $0.isDestroyed }
    }

    public func isLost() -> Bool {
        stateLock.withLock { $0.isLost }
    }

    public func adapter() -> SwiftWebGPUAdapter {
        adapterRef
    }

    public func instance() -> SwiftWebGPUInstance? {
        instanceRef
    }

    public func featureRawValues() -> [UInt8] {
        enabledFeatures.map(\.rawValue)
    }

    public func limits() -> SwiftLimitsValues {
        limitsValue
    }

    public func queue() -> SwiftWebGPUQueue {
        defaultQueue
    }

    public func setLabel(_ label: String) {
        stateLock.withLock { $0.label = label }
    }

    public func hasFeature(_ f: SwiftFeatureName) -> Bool {
        enabledFeatureSet.contains(f)
    }

    func placeholderBuffer() -> (any MTLBuffer)? {
        placeholderLock.withLock { state -> SendableMetalRef<any MTLBuffer>? in
            if let existing = state.buffer { return existing }
            guard let buf = mtlDevice.makeBuffer(length: 64, options: .storageModePrivate) else { return nil }
            let ref = SendableMetalRef(value: buf)
            state.buffer = ref
            return ref
        }?
        .value
    }

    func placeholderTexture() -> (any MTLTexture)? {
        placeholderLock.withLock { state -> SendableMetalRef<any MTLTexture>? in
            if let existing = state.texture { return existing }
            let desc = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: 1, height: 1, mipmapped: false)
            desc.usage = [.shaderRead, .shaderWrite, .renderTarget]
            desc.storageMode = .private
            guard let tex = mtlDevice.makeTexture(descriptor: desc) else { return nil }
            let ref = SendableMetalRef(value: tex)
            state.texture = ref
            return ref
        }?
        .value
    }

    func placeholderSampler() -> (any MTLSamplerState)? {
        placeholderLock.withLock { state in
            if let existing = state.sampler { return existing }
            let desc = MTLSamplerDescriptor()
            let samp = mtlDevice.makeSamplerState(descriptor: desc)
            state.sampler = samp
            return samp
        }
    }

    func makeBufferSafe(length: Int, options: MTLResourceOptions) -> (any MTLBuffer)? {
        let allocLen = max(length, 4)
        return mtlDevice.makeBuffer(length: allocLen, options: options)
    }

    // MARK: - Error Scopes & Device Lost

    func generateError(_ type: SwiftErrorType, message: String) {
        let callbackToInvoke: (@Sendable (UInt8, String) -> Void)? = stateLock.withLock { state in
            if state.pauseErrorReporting {
                return nil
            }
            let targetFilter: SwiftErrorFilter =
                switch type {
                case .validation: .validation
                case .outOfMemory: .outOfMemory
                case .internal: .internal
                }
            for i in stride(from: state.errorScopes.count - 1, through: 0, by: -1)
            where state.errorScopes[i].filter == targetFilter {
                if state.errorScopes[i].capturedError == nil {
                    state.errorScopes[i].capturedError = (type, message)
                }
                return nil
            }
            if state.isLost {
                return nil
            }
            return state.uncapturedErrorCallback
        }
        callbackToInvoke?(type.rawValue, message)
    }

    public func generateValidationError(_ message: String) {
        generateError(.validation, message: message)
    }

    func generateOutOfMemoryError(_ message: String) {
        generateError(.outOfMemory, message: message)
    }

    func generateInternalError(_ message: String) {
        generateError(.internal, message: message)
    }

    public func pushErrorScope(filterRaw: UInt8) {
        guard let filter = SwiftErrorFilter(rawValue: filterRaw) else {
            generateValidationError("Invalid error filter")
            return
        }
        stateLock.withLock { state in
            state.errorScopes.append(ErrorScope(filter: filter, capturedError: nil))
        }
    }

    public func popErrorScope(completion: @escaping @Sendable (Bool, Bool, UInt8, String) -> Void) {
        let popped: (ok: Bool, err: (type: SwiftErrorType, message: String)?) = stateLock.withLock { state in
            guard let scope = state.errorScopes.popLast() else {
                return (false, nil)
            }
            return (true, scope.capturedError)
        }
        if let instance = instanceRef {
            instance.scheduleWork {
                if let err = popped.err {
                    completion(popped.ok, true, err.type.rawValue, err.message)
                } else {
                    completion(popped.ok, false, 0, "")
                }
            }
        } else {
            if let err = popped.err {
                completion(popped.ok, true, err.type.rawValue, err.message)
            } else {
                completion(popped.ok, false, 0, "")
            }
        }
    }

    public func setUncapturedErrorCallback(_ callback: (@Sendable (UInt8, String) -> Void)?) {
        stateLock.withLock { state in
            state.uncapturedErrorCallback = callback
        }
    }

    public func pauseAllErrorReporting(_ pause: Bool) {
        stateLock.withLock { state in
            state.pauseErrorReporting = pause
        }
    }

    public func resolveDeviceLostPromise(_ callback: @escaping @Sendable (UInt8, String) -> Void) {
        enum Action: Sendable {
            case invokeImmediately(SwiftDeviceLostReason, String)
            case invokePrevious(@Sendable (UInt8, String) -> Void)
            case none
        }
        let action: Action = stateLock.withLock { state in
            if state.isLost {
                return .invokeImmediately(state.lostReason, state.lostMessage)
            }
            let previous = state.lostCallback
            state.lostCallback = callback
            if let previous {
                return .invokePrevious(previous)
            }
            return .none
        }
        switch action {
        case .invokeImmediately(let reason, let msg):
            callback(reason.rawValue, msg)
        case .invokePrevious(let previous):
            previous(SwiftDeviceLostReason.destroyed.rawValue, "")
        case .none:
            break
        }
    }

    public func destroy() {
        let cb: (@Sendable (UInt8, String) -> Void)? = stateLock.withLock { state in
            if state.isDestroyed {
                return nil
            }
            state.isDestroyed = true
            state.isLost = true
            state.lostReason = .destroyed
            state.lostMessage = "Device was destroyed."
            state.uncapturedErrorCallback = nil
            let callback = state.lostCallback
            state.lostCallback = nil
            return callback
        }
        defaultQueue.invalidate()
        immediateBufferPool.purge()
        cb?(SwiftDeviceLostReason.destroyed.rawValue, "Device was destroyed.")
    }

    // MARK: - Resource Factories

    public func createBuffer(label: String, usageRaw: UInt16, size: UInt64, mappedAtCreation: Bool) -> SwiftWebGPUBuffer {
        SwiftWebGPUBuffer.create(
            device: self,
            label: label,
            usage: SwiftBufferUsage(rawValue: usageRaw),
            size: size,
            mappedAtCreation: mappedAtCreation
        )
    }

    public func createInvalidBuffer() -> SwiftWebGPUBuffer {
        SwiftWebGPUBuffer.createInvalid(device: self)
    }

    public func createTexture(
        label: String,
        usageRaw: UInt8,
        dimensionRaw: UInt8,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32,
        formatRaw: UInt8,
        mipLevelCount: UInt32,
        sampleCount: UInt32,
        viewFormatRaws: [UInt8]
    ) -> SwiftWebGPUTexture {
        SwiftWebGPUTexture.create(
            device: self,
            label: label,
            usage: SwiftTextureUsage(rawValue: usageRaw),
            dimension: SwiftTextureDimension(rawValue: dimensionRaw) ?? .d2,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers,
            format: SwiftTextureFormat(rawValue: formatRaw) ?? .r8unorm,
            mipLevelCount: mipLevelCount,
            sampleCount: sampleCount,
            viewFormats: viewFormatRaws.compactMap { SwiftTextureFormat(rawValue: $0) }
        )
    }

    public func createInvalidTexture() -> SwiftWebGPUTexture {
        SwiftWebGPUTexture.createInvalid(device: self)
    }

    public func createSampler(
        label: String,
        addressModeURaw: UInt8,
        addressModeVRaw: UInt8,
        addressModeWRaw: UInt8,
        magFilterRaw: UInt8,
        minFilterRaw: UInt8,
        mipmapFilterRaw: UInt8,
        lodMinClamp: Float,
        lodMaxClamp: Float,
        hasCompare: Bool,
        compareRaw: UInt8,
        maxAnisotropy: UInt16
    ) -> SwiftWebGPUSampler {
        SwiftWebGPUSampler.create(
            device: self,
            label: label,
            addressModeU: SwiftAddressMode(rawValue: addressModeURaw) ?? .clampToEdge,
            addressModeV: SwiftAddressMode(rawValue: addressModeVRaw) ?? .clampToEdge,
            addressModeW: SwiftAddressMode(rawValue: addressModeWRaw) ?? .clampToEdge,
            magFilter: SwiftFilterMode(rawValue: magFilterRaw) ?? .nearest,
            minFilter: SwiftFilterMode(rawValue: minFilterRaw) ?? .nearest,
            mipmapFilter: SwiftMipmapFilterMode(rawValue: mipmapFilterRaw) ?? .nearest,
            lodMinClamp: lodMinClamp,
            lodMaxClamp: lodMaxClamp,
            compare: hasCompare ? SwiftCompareFunction(rawValue: compareRaw) : nil,
            maxAnisotropy: maxAnisotropy
        )
    }

    public func createInvalidSampler() -> SwiftWebGPUSampler {
        SwiftWebGPUSampler.createInvalid(device: self)
    }

    public func importExternalTexture(
        label: String,
        ioSurface: IOSurfaceRef?,
        colorSpaceRaw: UInt8,
        visibleWidth: UInt32,
        visibleHeight: UInt32,
        linearHDRHeadroom: Float
    ) -> SwiftWebGPUExternalTexture {
        SwiftWebGPUExternalTexture.create(
            device: self,
            label: label,
            ioSurface: ioSurface,
            colorSpace: SwiftPredefinedColorSpace(rawValue: colorSpaceRaw) ?? .srgb,
            visibleWidth: visibleWidth,
            visibleHeight: visibleHeight,
            linearHDRHeadroom: linearHDRHeadroom
        )
    }

    public func createQuerySet(label: String, typeRaw: UInt8, count: UInt32) -> SwiftWebGPUQuerySet {
        SwiftWebGPUQuerySet.create(device: self, label: label, type: SwiftQueryType(rawValue: typeRaw) ?? .occlusion, count: count)
    }

    public func createInvalidQuerySet() -> SwiftWebGPUQuerySet {
        SwiftWebGPUQuerySet.createInvalid(device: self)
    }

    public func createBindGroupLayout(label: String, entries: [SwiftWebGPUBindGroupLayoutEntryDesc]) -> SwiftWebGPUBindGroupLayout {
        SwiftWebGPUBindGroupLayout.create(device: self, label: label, entries: entries)
    }

    public func createInvalidBindGroupLayout() -> SwiftWebGPUBindGroupLayout {
        SwiftWebGPUBindGroupLayout.createInvalid(device: self)
    }

    public func createPipelineLayout(
        label: String,
        bindGroupLayouts: [SwiftWebGPUBindGroupLayout],
        isAutogenerated: Bool,
        isAutoImmediateSize: Bool,
        immediateSize: UInt32
    ) -> SwiftWebGPUPipelineLayout {
        SwiftWebGPUPipelineLayout.create(
            device: self,
            label: label,
            bindGroupLayouts: bindGroupLayouts,
            isAutogenerated: isAutogenerated,
            isAutoImmediateSize: isAutoImmediateSize,
            immediateSize: immediateSize
        )
    }

    public func createInvalidPipelineLayout() -> SwiftWebGPUPipelineLayout {
        SwiftWebGPUPipelineLayout.createInvalid(device: self)
    }

    public func createBindGroup(
        label: String,
        layout: SwiftWebGPUBindGroupLayout,
        entries: [SwiftWebGPUBindGroupEntryDesc]
    ) -> SwiftWebGPUBindGroup {
        SwiftWebGPUBindGroup.create(device: self, label: label, layout: layout, entries: entries)
    }

    public func createInvalidBindGroup() -> SwiftWebGPUBindGroup {
        SwiftWebGPUBindGroup.createInvalid(device: self)
    }

    public func createShaderModule(label: String, code: String, hints: [SwiftWebGPUShaderCompilationHint]) -> SwiftWebGPUShaderModule {
        SwiftWebGPUShaderModule.create(device: self, label: label, code: code, hints: hints)
    }

    public func createInvalidShaderModule() -> SwiftWebGPUShaderModule {
        SwiftWebGPUShaderModule.createInvalid(device: self)
    }

    public func createComputePipeline(
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        module: SwiftWebGPUShaderModule,
        entryPoint: String?,
        constants: [SwiftWebGPUConstantEntryDesc]
    ) -> SwiftWebGPUComputePipeline {
        SwiftWebGPUComputePipeline.createSync(
            device: self,
            label: label,
            layout: layout,
            module: module,
            entryPoint: entryPoint,
            constants: constants
        )
    }

    public func createComputePipelineAsync(
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        module: SwiftWebGPUShaderModule,
        entryPoint: String?,
        constants: [SwiftWebGPUConstantEntryDesc],
        completion: @escaping @Sendable (SwiftWebGPUComputePipeline?, UInt8, String?) -> Void
    ) {
        SwiftWebGPUComputePipeline.createAsync(
            device: self,
            label: label,
            layout: layout,
            module: module,
            entryPoint: entryPoint,
            constants: constants,
            completion: completion
        )
    }

    public func createInvalidComputePipeline() -> SwiftWebGPUComputePipeline {
        SwiftWebGPUComputePipeline.createInvalid(device: self)
    }

    public func createRenderPipeline(
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        vertexModule: SwiftWebGPUShaderModule,
        vertexEntryPoint: String?,
        vertexConstants: [SwiftWebGPUConstantEntryDesc],
        vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc],
        topologyRaw: UInt8,
        hasStripIndexFormat: Bool,
        stripIndexFormatRaw: UInt8,
        frontFaceRaw: UInt8,
        cullModeRaw: UInt8,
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
        SwiftWebGPURenderPipeline.createSync(
            device: self,
            label: label,
            layout: layout,
            vertexModule: vertexModule,
            vertexEntryPoint: vertexEntryPoint,
            vertexConstants: vertexConstants,
            vertexBuffers: vertexBuffers,
            topology: SwiftPrimitiveTopology(rawValue: topologyRaw) ?? .triangleList,
            stripIndexFormat: hasStripIndexFormat ? SwiftIndexFormat(rawValue: stripIndexFormatRaw) : nil,
            frontFace: SwiftFrontFace(rawValue: frontFaceRaw) ?? .ccw,
            cullMode: SwiftCullMode(rawValue: cullModeRaw) ?? .none,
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
    }

    public func createRenderPipelineAsync(
        label: String,
        layout: SwiftWebGPUPipelineLayout?,
        vertexModule: SwiftWebGPUShaderModule,
        vertexEntryPoint: String?,
        vertexConstants: [SwiftWebGPUConstantEntryDesc],
        vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc],
        topologyRaw: UInt8,
        hasStripIndexFormat: Bool,
        stripIndexFormatRaw: UInt8,
        frontFaceRaw: UInt8,
        cullModeRaw: UInt8,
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
        SwiftWebGPURenderPipeline.createAsync(
            device: self,
            label: label,
            layout: layout,
            vertexModule: vertexModule,
            vertexEntryPoint: vertexEntryPoint,
            vertexConstants: vertexConstants,
            vertexBuffers: vertexBuffers,
            topology: SwiftPrimitiveTopology(rawValue: topologyRaw) ?? .triangleList,
            stripIndexFormat: hasStripIndexFormat ? SwiftIndexFormat(rawValue: stripIndexFormatRaw) : nil,
            frontFace: SwiftFrontFace(rawValue: frontFaceRaw) ?? .ccw,
            cullMode: SwiftCullMode(rawValue: cullModeRaw) ?? .none,
            unclippedDepth: unclippedDepth,
            depthStencil: depthStencil,
            sampleCount: sampleCount,
            sampleMask: sampleMask,
            alphaToCoverageEnabled: alphaToCoverageEnabled,
            fragmentModule: fragmentModule,
            fragmentEntryPoint: fragmentEntryPoint,
            fragmentConstants: fragmentConstants,
            colorTargets: colorTargets,
            completion: completion
        )
    }

    public func createInvalidRenderPipeline() -> SwiftWebGPURenderPipeline {
        SwiftWebGPURenderPipeline.createInvalid(device: self)
    }

    public func createCommandEncoder(label: String) -> SwiftWebGPUCommandEncoder {
        SwiftWebGPUCommandEncoder.create(device: self, label: label)
    }

    public func createInvalidCommandEncoder() -> SwiftWebGPUCommandEncoder {
        SwiftWebGPUCommandEncoder.createInvalid(device: self)
    }

    public func createInvalidCommandBuffer() -> SwiftWebGPUCommandBuffer {
        SwiftWebGPUCommandBuffer.createInvalid(device: self)
    }

    public func createRenderBundleEncoder(
        label: String,
        colorFormatRaws: [Int32],
        hasDepthStencilFormat: Bool,
        depthStencilFormatRaw: UInt8,
        sampleCount: UInt32,
        depthReadOnly: Bool,
        stencilReadOnly: Bool
    ) -> SwiftWebGPURenderBundleEncoder {
        let formats: [SwiftTextureFormat?] = colorFormatRaws.map { v in
            v < 0 ? nil : SwiftTextureFormat(rawValue: UInt8(v))
        }
        return SwiftWebGPURenderBundleEncoder.create(
            device: self,
            label: label,
            colorFormats: formats,
            depthStencilFormat: hasDepthStencilFormat ? SwiftTextureFormat(rawValue: depthStencilFormatRaw) : nil,
            sampleCount: sampleCount,
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly
        )
    }

    public func createInvalidRenderBundleEncoder(_ error: String) -> SwiftWebGPURenderBundleEncoder {
        SwiftWebGPURenderBundleEncoder.createInvalid(device: self, error: error)
    }

    public func createXRBinding() -> SwiftWebGPUXRBinding {
        SwiftWebGPUXRBinding(device: self)
    }
}

// MARK: - SwiftWebGPUQueue

public final class SwiftWebGPUQueue: Sendable {
    struct QueueState: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        var mtlCommandQueue: (any MTLCommandQueue)?
        var pendingBlitCommandBuffer: SendableMetalRef<any MTLCommandBuffer>?
        var pendingBlitEncoder: SendableMetalRef<any MTLBlitCommandEncoder>?
        var stagingBuffer: SendableMetalRef<any MTLBuffer>?
        var stagingBufferOffset: Int = 0
        var pendingStagingBytes: Int = 0
        var submittedCount: UInt64 = 0
        var completedCount: UInt64 = 0
        var workDoneCallbacks: [UInt64: [@Sendable (Bool) -> Void]] = [:]
        var label: String = ""
        var isValid: Bool = true
    }

    private static let stagingChunkSize = 64 * 1024
    private static let largeStagingThreshold = 1024 * 1024
    private static let maxPendingStagingBytes = 32 * 1024 * 1024

    private let lock = Mutex<QueueState>(QueueState())

    var deviceRef: SwiftWebGPUDevice? {
        lock.withLock { $0.deviceRef }
    }

    func setDevice(_ device: SwiftWebGPUDevice) {
        lock.withLock { $0.deviceRef = device }
    }

    init(mtlCommandQueue: any MTLCommandQueue) {
        lock.withLock { $0.mtlCommandQueue = mtlCommandQueue }
    }

    public var isValid: Bool {
        lock.withLock { $0.isValid && $0.mtlCommandQueue != nil }
    }

    public func device() -> SwiftWebGPUDevice? {
        deviceRef
    }

    public func setLabel(_ label: String) {
        lock.withLock { state in
            state.label = label
            state.mtlCommandQueue?.label = label
        }
    }

    func makeCommandBuffer() -> (any MTLCommandBuffer)? {
        lock.withLock { $0.mtlCommandQueue?.makeCommandBuffer() }
    }

    func invalidate() {
        let (pendingBlit, pendingCallbacks): (SendableMetalRef<any MTLBlitCommandEncoder>?, [@Sendable (Bool) -> Void]) = lock.withLock {
            state in
            state.isValid = false
            state.mtlCommandQueue = nil
            let blit = state.pendingBlitEncoder
            state.pendingBlitEncoder = nil
            state.pendingBlitCommandBuffer = nil
            state.stagingBuffer = nil
            state.stagingBufferOffset = 0
            state.pendingStagingBytes = 0
            var all: [@Sendable (Bool) -> Void] = []
            for (_, cbs) in state.workDoneCallbacks.sorted(by: { $0.key < $1.key }) {
                all.append(contentsOf: cbs)
            }
            state.workDoneCallbacks.removeAll()
            return (blit, all)
        }
        pendingBlit?.value.endEncoding()
        guard let instance = deviceRef?.instanceRef else {
            for cb in pendingCallbacks { cb(false) }
            return
        }
        for cb in pendingCallbacks {
            instance.scheduleWork { cb(false) }
        }
    }

    private func finalizePendingBlitEncoder() {
        let pending: (SendableMetalRef<any MTLCommandBuffer>, SendableMetalRef<any MTLBlitCommandEncoder>)? = lock.withLock { state in
            guard let cb = state.pendingBlitCommandBuffer, let blit = state.pendingBlitEncoder else {
                return nil
            }
            state.pendingBlitCommandBuffer = nil
            state.pendingBlitEncoder = nil
            state.stagingBuffer = nil
            state.stagingBufferOffset = 0
            state.pendingStagingBytes = 0
            return (cb, blit)
        }
        guard let (cbRef, blitRef) = pending else { return }
        blitRef.value.endEncoding()
        commitMTLCommandBuffer(cbRef.value)
    }

    private func isIdle() -> Bool {
        lock.withLock { state in
            state.submittedCount <= state.completedCount && state.pendingBlitCommandBuffer == nil
        }
    }

    private func reserveStagingAndEncodeBlit(
        device: SwiftWebGPUDevice,
        byteCount: Int,
        _ encode: (any MTLBlitCommandEncoder, any MTLBuffer, Int) -> Void
    ) -> Bool {
        let result: (Bool, Bool) = lock.withLock { state in
            guard state.isValid, let queue = state.mtlCommandQueue else {
                return (false, false)
            }
            let staging: any MTLBuffer
            let offset: Int
            if byteCount >= Self.largeStagingThreshold {
                guard let dedicated = device.makeBufferSafe(length: byteCount, options: .storageModeShared) else {
                    return (false, false)
                }
                staging = dedicated
                offset = 0
            } else {
                let alignedSize = (byteCount &+ 63) & ~63
                if let existing = state.stagingBuffer?.value, state.stagingBufferOffset &+ byteCount <= existing.length {
                    staging = existing
                    offset = state.stagingBufferOffset
                    state.stagingBufferOffset &+= alignedSize
                } else {
                    let allocSize = max(byteCount, Self.stagingChunkSize)
                    guard let fresh = device.makeBufferSafe(length: allocSize, options: .storageModeShared) else {
                        return (false, false)
                    }
                    state.stagingBuffer = SendableMetalRef(value: fresh)
                    state.stagingBufferOffset = alignedSize
                    staging = fresh
                    offset = 0
                }
            }

            let blit: any MTLBlitCommandEncoder
            if let existingBlit = state.pendingBlitEncoder?.value {
                blit = existingBlit
            } else {
                guard let cb = queue.makeCommandBuffer(), let freshBlit = cb.makeBlitCommandEncoder() else {
                    return (false, false)
                }
                state.pendingBlitCommandBuffer = SendableMetalRef(value: cb)
                state.pendingBlitEncoder = SendableMetalRef(value: freshBlit)
                blit = freshBlit
            }

            encode(blit, staging, offset)
            state.pendingStagingBytes &+= byteCount
            let shouldFlush = state.pendingStagingBytes >= Self.maxPendingStagingBytes
            return (true, shouldFlush)
        }
        if result.1 {
            finalizePendingBlitEncoder()
        }
        return result.0
    }

    func commitMTLCommandBuffer(_ mtlCommandBuffer: any MTLCommandBuffer, completion: (@Sendable (Bool) -> Void)? = nil) {
        let instance = deviceRef?.instanceRef
        let submissionIndex: UInt64 = lock.withLock { state in
            state.submittedCount &+= 1
            return state.submittedCount
        }
        instance?.enterPendingAsyncWork()
        instance?.retainInFlightCommandBuffer(mtlCommandBuffer)

        mtlCommandBuffer.addCompletedHandler { [weak self] cb in
            let succeeded = cb.status == .completed
            var callbacksToRun: [@Sendable (Bool) -> Void] = []
            if let self {
                callbacksToRun = self.lock.withLock { state in
                    if submissionIndex > state.completedCount {
                        state.completedCount = submissionIndex
                    }
                    var ready: [@Sendable (Bool) -> Void] = []
                    let readyKeys = state.workDoneCallbacks.keys.filter { $0 <= state.completedCount }.sorted()
                    for k in readyKeys {
                        if let list = state.workDoneCallbacks.removeValue(forKey: k) {
                            ready.append(contentsOf: list)
                        }
                    }
                    return ready
                }
            }
            if let instance {
                instance.releaseInFlightCommandBuffer(cb)
                if let completion {
                    instance.scheduleWork { completion(succeeded) }
                }
                for workDone in callbacksToRun {
                    instance.scheduleWork { workDone(succeeded) }
                }
                instance.leavePendingAsyncWork()
            } else {
                completion?(succeeded)
                for workDone in callbacksToRun { workDone(succeeded) }
            }
        }
        mtlCommandBuffer.commit()
    }

    public func submit(commandBuffers: [SwiftWebGPUCommandBuffer]) {
        guard let device = deviceRef, isValid else { return }

        var seen: Set<ObjectIdentifier> = []
        for cb in commandBuffers {
            let id = ObjectIdentifier(cb)
            if !seen.insert(id).inserted {
                device.generateValidationError("Duplicate command buffer in queue.submit")
                return
            }
            if !cb.isValid || cb.deviceRef !== device {
                device.generateValidationError(cb.lastErrorMessage ?? "Invalid command buffer submitted to queue")
                return
            }
            if cb.isSubmitted {
                device.generateValidationError("Command buffer was already submitted")
                return
            }
        }

        finalizePendingBlitEncoder()

        for cb in commandBuffers {
            cb.markSubmitted()
            guard cb.runPreCommitHandlers() else {
                device.generateValidationError(cb.lastErrorMessage ?? "Command buffer failed pre-commit validation")
                continue
            }
            let postHandlers = cb.takePostCommitHandlers()
            if let mtlCB = cb.mtlCommandBuffer {
                commitMTLCommandBuffer(mtlCB) { _ in
                    for h in postHandlers {
                        h()
                    }
                }
            } else {
                for h in postHandlers {
                    h()
                }
            }
        }
    }

    public func onSubmittedWorkDone(_ completion: @escaping @Sendable (Bool) -> Void) {
        finalizePendingBlitEncoder()
        guard let instance = deviceRef?.instanceRef else {
            completion(false)
            return
        }
        let immediateResult: Bool? = lock.withLock { state in
            if !state.isValid {
                return false
            }
            if state.submittedCount <= state.completedCount {
                return true
            }
            state.workDoneCallbacks[state.submittedCount, default: []].append(completion)
            return nil
        }
        if let result = immediateResult {
            instance.scheduleWork {
                completion(result)
            }
        }
    }

    func writeBuffer(_ buffer: SwiftWebGPUBuffer, bufferOffset: UInt64, byteCount: Int, copyInto: (any MTLBuffer, Int) -> Void) {
        guard let device = deviceRef, isValid else { return }
        guard buffer.isValid, buffer.deviceRef === device else {
            device.generateValidationError("GPUQueue.writeBuffer: invalid buffer")
            return
        }
        guard buffer.usage.contains(.copyDestination) else {
            device.generateValidationError("GPUQueue.writeBuffer: buffer missing CopyDestination usage")
            return
        }
        guard !buffer.isDestroyed else {
            device.generateValidationError("GPUQueue.writeBuffer: buffer is destroyed")
            return
        }
        guard buffer.mapStateEnum == .unmapped else {
            device.generateValidationError("GPUQueue.writeBuffer: buffer is mapped")
            return
        }
        guard (bufferOffset % 4) == 0, (byteCount % 4) == 0 else {
            device.generateValidationError("GPUQueue.writeBuffer: offset and size must be multiples of 4")
            return
        }
        let (endOffset, overflow) = bufferOffset.addingReportingOverflow(UInt64(byteCount))
        guard !overflow, endOffset <= buffer.size else {
            device.generateValidationError("GPUQueue.writeBuffer: write out of bounds")
            return
        }
        if byteCount == 0 { return }
        guard let dstMTL = buffer.mtlBuffer else { return }

        if dstMTL.storageMode == .shared && isIdle() {
            copyInto(dstMTL, Int(bufferOffset))
            buffer.markInitialized()
            return
        }

        let ok = reserveStagingAndEncodeBlit(device: device, byteCount: byteCount) { blit, staging, stagingOffset in
            copyInto(staging, stagingOffset)
            blit.copy(from: staging, sourceOffset: stagingOffset, to: dstMTL, destinationOffset: Int(bufferOffset), size: byteCount)
        }
        if !ok {
            device.generateOutOfMemoryError("GPUQueue.writeBuffer: failed to allocate staging buffer")
            return
        }
        buffer.markInitialized()
    }

    func writeTexture(
        texture: SwiftWebGPUTexture,
        mipLevel: UInt32,
        originX: UInt32,
        originY: UInt32,
        originZ: UInt32,
        aspectRaw: UInt8,
        totalLength: Int,
        dataOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32,
        copyInto: (any MTLBuffer, Int, Int, Int) -> Void
    ) {
        guard let device = deviceRef, isValid else { return }
        guard texture.isValid, texture.deviceRef === device, !texture.isDestroyed else {
            device.generateValidationError("GPUQueue.writeTexture: invalid or destroyed texture")
            return
        }
        guard texture.usage.contains(.copyDestination) else {
            device.generateValidationError("GPUQueue.writeTexture: texture missing CopyDestination usage")
            return
        }
        guard mipLevel < texture.mipLevelCount else {
            device.generateValidationError("GPUQueue.writeTexture: mipLevel out of bounds")
            return
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 {
            return
        }
        guard dataOffset <= UInt64(totalLength) else {
            device.generateValidationError("GPUQueue.writeTexture: dataOffset out of bounds")
            return
        }
        let block = SwiftWebGPUMetal.blockDimensions(texture.format)
        let blocksWide = (width + block.width - 1) / block.width
        let blocksHigh = (height + block.height - 1) / block.height
        let minRowBytes = UInt64(blocksWide) * UInt64(block.byteSize)
        let effectiveBPR: UInt64 = hasBytesPerRow ? UInt64(bytesPerRow) : minRowBytes
        let effectiveRPI: UInt64 = hasRowsPerImage ? UInt64(rowsPerImage) : UInt64(blocksHigh)
        if hasBytesPerRow && effectiveBPR < minRowBytes {
            device.generateValidationError("GPUQueue.writeTexture: bytesPerRow too small")
            return
        }
        if hasRowsPerImage && effectiveRPI < UInt64(blocksHigh) {
            device.generateValidationError("GPUQueue.writeTexture: rowsPerImage too small")
            return
        }
        let remainingBytes = totalLength - Int(dataOffset)
        guard remainingBytes > 0, let mtlTex = texture.mtlTexture else { return }

        let bytesPerImage = effectiveBPR * effectiveRPI
        let aspect = SwiftTextureAspect(rawValue: aspectRaw) ?? .all
        var options: MTLBlitOption = []
        if aspect == .depthOnly { options = .depthFromDepthStencil }
        if aspect == .stencilOnly { options = .stencilFromDepthStencil }

        let ok = reserveStagingAndEncodeBlit(device: device, byteCount: remainingBytes) { blit, staging, stagingOffset in
            copyInto(staging, stagingOffset, Int(dataOffset), remainingBytes)
            if texture.dimension == .d3 {
                blit.copy(
                    from: staging,
                    sourceOffset: stagingOffset,
                    sourceBytesPerRow: Int(effectiveBPR),
                    sourceBytesPerImage: Int(bytesPerImage),
                    sourceSize: MTLSize(width: Int(width), height: Int(height), depth: Int(depthOrArrayLayers)),
                    to: mtlTex,
                    destinationSlice: 0,
                    destinationLevel: Int(mipLevel),
                    destinationOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: Int(originZ)),
                    options: options
                )
            } else {
                for layer in 0..<Int(depthOrArrayLayers) {
                    let srcOff = layer * Int(bytesPerImage)
                    if srcOff >= remainingBytes { break }
                    blit.copy(
                        from: staging,
                        sourceOffset: stagingOffset &+ srcOff,
                        sourceBytesPerRow: Int(effectiveBPR),
                        sourceBytesPerImage: Int(bytesPerImage),
                        sourceSize: MTLSize(width: Int(width), height: Int(height), depth: 1),
                        to: mtlTex,
                        destinationSlice: Int(originZ) + layer,
                        destinationLevel: Int(mipLevel),
                        destinationOrigin: MTLOrigin(x: Int(originX), y: Int(originY), z: 0),
                        options: options
                    )
                }
            }
        }
        if !ok {
            device.generateOutOfMemoryError("GPUQueue.writeTexture: failed to allocate staging buffer")
            return
        }
        texture.markInitialized(mipLevel: mipLevel, baseSlice: originZ, sliceCount: depthOrArrayLayers)
    }

    public func writeBuffer(_ buffer: SwiftWebGPUBuffer, bufferOffset: UInt64, data: Span<UInt8>) {
        writeBuffer(buffer, bufferOffset: bufferOffset, byteCount: data.count) { mtlBuf, dstOff in
            mtlBuf.copyFromSpan(data, offset: dstOff)
        }
    }

    public func writeBuffer(_ buffer: SwiftWebGPUBuffer, bufferOffset: UInt64, data: [UInt8]) {
        writeBuffer(buffer, bufferOffset: bufferOffset, data: data.span)
    }

    public func writeTexture(
        texture: SwiftWebGPUTexture,
        mipLevel: UInt32,
        originX: UInt32,
        originY: UInt32,
        originZ: UInt32,
        aspectRaw: UInt8,
        data: Span<UInt8>,
        dataOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        writeTexture(
            texture: texture,
            mipLevel: mipLevel,
            originX: originX,
            originY: originY,
            originZ: originZ,
            aspectRaw: aspectRaw,
            totalLength: data.count,
            dataOffset: dataOffset,
            hasBytesPerRow: hasBytesPerRow,
            bytesPerRow: bytesPerRow,
            hasRowsPerImage: hasRowsPerImage,
            rowsPerImage: rowsPerImage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        ) { staging, dstOffset, srcOffset, count in
            staging.copyFromSpan(data, offset: dstOffset, sourceOffset: srcOffset, byteCount: count)
        }
    }

    public func writeTexture(
        texture: SwiftWebGPUTexture,
        mipLevel: UInt32,
        originX: UInt32,
        originY: UInt32,
        originZ: UInt32,
        aspectRaw: UInt8,
        data: [UInt8],
        dataOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        writeTexture(
            texture: texture,
            mipLevel: mipLevel,
            originX: originX,
            originY: originY,
            originZ: originZ,
            aspectRaw: aspectRaw,
            data: data.span,
            dataOffset: dataOffset,
            hasBytesPerRow: hasBytesPerRow,
            bytesPerRow: bytesPerRow,
            hasRowsPerImage: hasRowsPerImage,
            rowsPerImage: rowsPerImage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
    }

    public func copyExternalImageToTexture(
        ioSurface: IOSurfaceRef?,
        pixelData: [UInt8]?,
        pixelDataBytesPerRow: UInt32,
        sourceOriginX: UInt32,
        sourceOriginY: UInt32,
        flipY: Bool,
        destinationTexture: SwiftWebGPUTexture,
        destinationMipLevel: UInt32,
        destinationOriginX: UInt32,
        destinationOriginY: UInt32,
        destinationOriginZ: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let device = deviceRef, isValid else { return }
        guard destinationTexture.isValid, destinationTexture.deviceRef === device, !destinationTexture.isDestroyed else {
            device.generateValidationError("GPUQueue.copyExternalImageToTexture: invalid destination texture")
            return
        }
        guard destinationTexture.usage.contains(.copyDestination) && destinationTexture.usage.contains(.renderAttachment) else {
            device.generateValidationError("GPUQueue.copyExternalImageToTexture: destination missing CopyDestination | RenderAttachment")
            return
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 { return }
        guard let dstMTL = destinationTexture.mtlTexture else { return }

        if let pixelData, !pixelData.isEmpty {
            let bpr = pixelDataBytesPerRow > 0 ? pixelDataBytesPerRow : width * 4
            let uploadBytes: [UInt8]
            if flipY && height > 1 {
                var flipped: [UInt8] = []
                flipped.reserveCapacity(pixelData.count)
                let rowStride = Int(bpr)
                for row in stride(from: Int(height) - 1, through: 0, by: -1) {
                    let start = row * rowStride
                    let end = min(start + rowStride, pixelData.count)
                    if start < end {
                        flipped.append(contentsOf: pixelData[start..<end])
                    }
                }
                uploadBytes = flipped
            } else {
                uploadBytes = pixelData
            }
            writeTexture(
                texture: destinationTexture,
                mipLevel: destinationMipLevel,
                originX: destinationOriginX,
                originY: destinationOriginY,
                originZ: destinationOriginZ,
                aspectRaw: SwiftTextureAspect.all.rawValue,
                totalLength: uploadBytes.count,
                dataOffset: 0,
                hasBytesPerRow: true,
                bytesPerRow: bpr,
                hasRowsPerImage: true,
                rowsPerImage: height,
                width: width,
                height: height,
                depthOrArrayLayers: depthOrArrayLayers
            ) { staging, dstOffset, srcOffset, count in
                staging.copyFromBytes(uploadBytes, offset: dstOffset, sourceOffset: srcOffset, byteCount: count)
            }
            return
        }

        guard let surface = ioSurface else { return }
        finalizePendingBlitEncoder()
        let srcW = IOSurfaceGetWidth(surface)
        let srcH = IOSurfaceGetHeight(surface)
        let srcDesc = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: dstMTL.pixelFormat,
            width: max(srcW, 1),
            height: max(srcH, 1),
            mipmapped: false
        )
        srcDesc.usage = [.shaderRead]
        guard let srcTex = device.mtlDevice.makeTexture(descriptor: srcDesc, iosurface: surface, plane: 0),
            let cb = makeCommandBuffer(),
            let blit = cb.makeBlitCommandEncoder()
        else {
            return
        }
        let copyW = min(Int(width), max(0, srcW - Int(sourceOriginX)))
        let copyH = min(Int(height), max(0, srcH - Int(sourceOriginY)))
        if copyW > 0 && copyH > 0 {
            blit.copy(
                from: srcTex,
                sourceSlice: 0,
                sourceLevel: 0,
                sourceOrigin: MTLOrigin(x: Int(sourceOriginX), y: Int(sourceOriginY), z: 0),
                sourceSize: MTLSize(width: copyW, height: copyH, depth: 1),
                to: dstMTL,
                destinationSlice: Int(destinationOriginZ),
                destinationLevel: Int(destinationMipLevel),
                destinationOrigin: MTLOrigin(x: Int(destinationOriginX), y: Int(destinationOriginY), z: 0)
            )
        }
        blit.endEncoding()
        commitMTLCommandBuffer(cb)
        destinationTexture.markInitialized(mipLevel: destinationMipLevel, baseSlice: destinationOriginZ, sliceCount: depthOrArrayLayers)
    }
}
