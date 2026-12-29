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

#if ENABLE_GPU_PROCESS && ENABLE_WEBGPU && ENABLE_WEBGPU_SWIFT

internal import IOSurface
internal import Synchronization
internal import WebGPU
internal import WebKit_Internal
internal import wtf

// Safety: RemoteWebGPUSwiftCallbackBridge is ThreadSafeRefCounted and synchronizes
// its dispatcher pointer under m_lock.
private struct CallbackBridgeBox: @unchecked Sendable {
    let value: WebKit.RemoteWebGPUSwiftCallbackBridge
}

private struct BufferMapTrackingState {
    var isMapped: Bool
    var pendingMap: Bool
    var mapModeRaw: UInt8
}

// Safety: WorkQueueHeap is owned by RemoteWebGPUSwiftSession and accessed strictly on
// RemoteGPU's serial IPC::StreamConnectionWorkQueue (matching WebGPU::ObjectHeap).
private final class WorkQueueHeap: @unchecked Sendable {
    var adapters: [UInt64: SwiftWebGPUAdapter] = [:]
    var devices: [UInt64: SwiftWebGPUDevice] = [:]
    var queues: [UInt64: SwiftWebGPUQueue] = [:]
    var buffers: [UInt64: SwiftWebGPUBuffer] = [:]
    var bufferStates: [UInt64: BufferMapTrackingState] = [:]
    var textures: [UInt64: SwiftWebGPUTexture] = [:]
    var textureViews: [UInt64: SwiftWebGPUTextureView] = [:]
    var externalTextures: [UInt64: SwiftWebGPUExternalTexture] = [:]
    var samplers: [UInt64: SwiftWebGPUSampler] = [:]
    var querySets: [UInt64: SwiftWebGPUQuerySet] = [:]
    var bindGroupLayouts: [UInt64: SwiftWebGPUBindGroupLayout] = [:]
    var pipelineLayouts: [UInt64: SwiftWebGPUPipelineLayout] = [:]
    var bindGroups: [UInt64: SwiftWebGPUBindGroup] = [:]
    var shaderModules: [UInt64: SwiftWebGPUShaderModule] = [:]
    var computePipelines: [UInt64: SwiftWebGPUComputePipeline] = [:]
    var renderPipelines: [UInt64: SwiftWebGPURenderPipeline] = [:]
    var commandEncoders: [UInt64: SwiftWebGPUCommandEncoder] = [:]
    var computePassEncoders: [UInt64: SwiftWebGPUComputePassEncoder] = [:]
    var renderPassEncoders: [UInt64: SwiftWebGPURenderPassEncoder] = [:]
    var renderBundleEncoders: [UInt64: SwiftWebGPURenderBundleEncoder] = [:]
    var renderBundles: [UInt64: SwiftWebGPURenderBundle] = [:]
    var commandBuffers: [UInt64: SwiftWebGPUCommandBuffer] = [:]
    var presentationContexts: [UInt64: SwiftWebGPUPresentationContext] = [:]
    var xrBindings: [UInt64: SwiftWebGPUXRBinding] = [:]
    var xrProjectionLayers: [UInt64: SwiftWebGPUXRProjectionLayer] = [:]
    var xrSubImages: [UInt64: SwiftWebGPUXRSubImage] = [:]
    var xrViews: [UInt64: SwiftWebGPUXRView] = [:]

    func destroyDevicesAndClear() {
        for device in devices.values {
            device.destroy()
        }
        adapters.removeAll()
        devices.removeAll()
        queues.removeAll()
        buffers.removeAll()
        bufferStates.removeAll()
        textures.removeAll()
        textureViews.removeAll()
        externalTextures.removeAll()
        samplers.removeAll()
        querySets.removeAll()
        bindGroupLayouts.removeAll()
        pipelineLayouts.removeAll()
        bindGroups.removeAll()
        shaderModules.removeAll()
        computePipelines.removeAll()
        renderPipelines.removeAll()
        commandEncoders.removeAll()
        computePassEncoders.removeAll()
        renderPassEncoders.removeAll()
        renderBundleEncoders.removeAll()
        renderBundles.removeAll()
        commandBuffers.removeAll()
        presentationContexts.removeAll()
        xrBindings.removeAll()
        xrProjectionLayers.removeAll()
        xrSubImages.removeAll()
        xrViews.removeAll()
    }
}

private final class PendingWorkQueue: Sendable {
    private struct State: Sendable {
        var nextID: UInt64 = 1
        var items: [UInt64: SwiftWebGPUInstance.WorkItem] = [:]
    }

    private let lock = Mutex<State>(State())

    func enqueue(_ item: @escaping SwiftWebGPUInstance.WorkItem) -> UInt64 {
        lock.withLock { state in
            let id = state.nextID
            state.nextID &+= 1
            state.items[id] = item
            return id
        }
    }

    func take(_ id: UInt64) -> SwiftWebGPUInstance.WorkItem? {
        lock.withLock { $0.items.removeValue(forKey: id) }
    }

    func clear() {
        lock.withLock { $0.items.removeAll() }
    }
}

private func toSwiftString(_ s: WTF.String) -> String {
    String(s) ?? ""
}

#if HAVE_IOSURFACE
private func copyIOSurface(_ handle: WebKit.SwiftWebGPUIOSurfaceHandle?) -> IOSurfaceRef? {
    handle?.objcSurface().map { $0 as IOSurfaceRef }
}
#endif

private func toSwiftByteArray(_ vec: WebKit.SwiftWebGPUByteVector) -> [UInt8] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [UInt8] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        out.append(vec[i])
    }
    return out
}

private func toCxxByteVector(_ bytes: [UInt8]) -> WebKit.SwiftWebGPUByteVector {
    var vec = WebKit.SwiftWebGPUByteVector()
    for b in bytes {
        vec.append(consuming: b)
    }
    return vec
}

private func toSwiftUInt32Array(_ vec: WebKit.SwiftWebGPUUInt32Vector) -> [UInt32] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [UInt32] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        out.append(vec[i])
    }
    return out
}

private func toSwiftInt32Array(_ vec: WebKit.SwiftWebGPUInt32Vector) -> [Int32] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [Int32] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        out.append(vec[i])
    }
    return out
}

private func toSwiftUInt64Array(_ vec: WebKit.SwiftWebGPUUInt64Vector) -> [UInt64] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [UInt64] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        out.append(vec[i])
    }
    return out
}

private func toCxxLimits(_ l: SwiftLimitsValues) -> WebKit.SwiftWebGPULimitsData {
    WebKit.SwiftWebGPULimitsData(
        maxTextureDimension1D: l.maxTextureDimension1D,
        maxTextureDimension2D: l.maxTextureDimension2D,
        maxTextureDimension3D: l.maxTextureDimension3D,
        maxTextureArrayLayers: l.maxTextureArrayLayers,
        maxBindGroups: l.maxBindGroups,
        maxBindGroupsPlusVertexBuffers: l.maxBindGroupsPlusVertexBuffers,
        maxBindingsPerBindGroup: l.maxBindingsPerBindGroup,
        maxDynamicUniformBuffersPerPipelineLayout: l.maxDynamicUniformBuffersPerPipelineLayout,
        maxDynamicStorageBuffersPerPipelineLayout: l.maxDynamicStorageBuffersPerPipelineLayout,
        maxSampledTexturesPerShaderStage: l.maxSampledTexturesPerShaderStage,
        maxSamplersPerShaderStage: l.maxSamplersPerShaderStage,
        maxStorageBuffersPerShaderStage: l.maxStorageBuffersPerShaderStage,
        maxStorageTexturesPerShaderStage: l.maxStorageTexturesPerShaderStage,
        maxUniformBuffersPerShaderStage: l.maxUniformBuffersPerShaderStage,
        maxUniformBufferBindingSize: l.maxUniformBufferBindingSize,
        maxStorageBufferBindingSize: l.maxStorageBufferBindingSize,
        minUniformBufferOffsetAlignment: l.minUniformBufferOffsetAlignment,
        minStorageBufferOffsetAlignment: l.minStorageBufferOffsetAlignment,
        maxVertexBuffers: l.maxVertexBuffers,
        maxBufferSize: l.maxBufferSize,
        maxVertexAttributes: l.maxVertexAttributes,
        maxVertexBufferArrayStride: l.maxVertexBufferArrayStride,
        maxInterStageShaderVariables: l.maxInterStageShaderVariables,
        maxColorAttachments: l.maxColorAttachments,
        maxColorAttachmentBytesPerSample: l.maxColorAttachmentBytesPerSample,
        maxComputeWorkgroupStorageSize: l.maxComputeWorkgroupStorageSize,
        maxComputeInvocationsPerWorkgroup: l.maxComputeInvocationsPerWorkgroup,
        maxComputeWorkgroupSizeX: l.maxComputeWorkgroupSizeX,
        maxComputeWorkgroupSizeY: l.maxComputeWorkgroupSizeY,
        maxComputeWorkgroupSizeZ: l.maxComputeWorkgroupSizeZ,
        maxComputeWorkgroupsPerDimension: l.maxComputeWorkgroupsPerDimension,
        maxStorageBuffersInFragmentStage: l.maxStorageBuffersInFragmentStage,
        maxStorageTexturesInFragmentStage: l.maxStorageTexturesInFragmentStage,
        maxStorageBuffersInVertexStage: l.maxStorageBuffersInVertexStage,
        maxStorageTexturesInVertexStage: l.maxStorageTexturesInVertexStage,
        maxImmediateSize: l.maxImmediateSize
    )
}

private func toSwiftLimits(_ d: WebKit.SwiftWebGPULimitsData) -> SwiftLimitsValues {
    var l = SwiftLimitsValues()
    l.maxTextureDimension1D = d.maxTextureDimension1D
    l.maxTextureDimension2D = d.maxTextureDimension2D
    l.maxTextureDimension3D = d.maxTextureDimension3D
    l.maxTextureArrayLayers = d.maxTextureArrayLayers
    l.maxBindGroups = d.maxBindGroups
    l.maxBindGroupsPlusVertexBuffers = d.maxBindGroupsPlusVertexBuffers
    l.maxBindingsPerBindGroup = d.maxBindingsPerBindGroup
    l.maxDynamicUniformBuffersPerPipelineLayout = d.maxDynamicUniformBuffersPerPipelineLayout
    l.maxDynamicStorageBuffersPerPipelineLayout = d.maxDynamicStorageBuffersPerPipelineLayout
    l.maxSampledTexturesPerShaderStage = d.maxSampledTexturesPerShaderStage
    l.maxSamplersPerShaderStage = d.maxSamplersPerShaderStage
    l.maxStorageBuffersPerShaderStage = d.maxStorageBuffersPerShaderStage
    l.maxStorageTexturesPerShaderStage = d.maxStorageTexturesPerShaderStage
    l.maxUniformBuffersPerShaderStage = d.maxUniformBuffersPerShaderStage
    l.maxUniformBufferBindingSize = d.maxUniformBufferBindingSize
    l.maxStorageBufferBindingSize = d.maxStorageBufferBindingSize
    l.minUniformBufferOffsetAlignment = d.minUniformBufferOffsetAlignment
    l.minStorageBufferOffsetAlignment = d.minStorageBufferOffsetAlignment
    l.maxVertexBuffers = d.maxVertexBuffers
    l.maxBufferSize = d.maxBufferSize
    l.maxVertexAttributes = d.maxVertexAttributes
    l.maxVertexBufferArrayStride = d.maxVertexBufferArrayStride
    l.maxInterStageShaderVariables = d.maxInterStageShaderVariables
    l.maxColorAttachments = d.maxColorAttachments
    l.maxColorAttachmentBytesPerSample = d.maxColorAttachmentBytesPerSample
    l.maxComputeWorkgroupStorageSize = d.maxComputeWorkgroupStorageSize
    l.maxComputeInvocationsPerWorkgroup = d.maxComputeInvocationsPerWorkgroup
    l.maxComputeWorkgroupSizeX = d.maxComputeWorkgroupSizeX
    l.maxComputeWorkgroupSizeY = d.maxComputeWorkgroupSizeY
    l.maxComputeWorkgroupSizeZ = d.maxComputeWorkgroupSizeZ
    l.maxComputeWorkgroupsPerDimension = d.maxComputeWorkgroupsPerDimension
    l.maxStorageBuffersInFragmentStage = d.maxStorageBuffersInFragmentStage
    l.maxStorageTexturesInFragmentStage = d.maxStorageTexturesInFragmentStage
    l.maxStorageBuffersInVertexStage = d.maxStorageBuffersInVertexStage
    l.maxStorageTexturesInVertexStage = d.maxStorageTexturesInVertexStage
    l.maxImmediateSize = d.maxImmediateSize
    return l
}

private func toSwiftConstants(_ vec: WebKit.SwiftWebGPUConstantEntryVector) -> [SwiftWebGPUConstantEntryDesc] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [SwiftWebGPUConstantEntryDesc] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        let entry = vec[i]
        out.append(SwiftWebGPUConstantEntryDesc(key: toSwiftString(entry.key), value: entry.value))
    }
    return out
}

private func toSwiftVertexBuffers(_ vec: WebKit.SwiftWebGPUVertexBufferLayoutVector) -> [SwiftWebGPUVertexBufferLayoutDesc] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [SwiftWebGPUVertexBufferLayoutDesc] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        let vb = vec[i]
        let attrCount = vb.attributes.size()
        var attrs: [SwiftWebGPUVertexAttributeDesc] = []
        attrs.reserveCapacity(attrCount)
        for j in 0..<attrCount {
            let a = vb.attributes[j]
            attrs.append(SwiftWebGPUVertexAttributeDesc(formatRaw: a.formatRaw, offset: a.offset, shaderLocation: a.shaderLocation))
        }
        out.append(
            SwiftWebGPUVertexBufferLayoutDesc(
                present: vb.present,
                arrayStride: vb.arrayStride,
                stepModeRaw: vb.stepModeRaw,
                attributes: attrs
            )
        )
    }
    return out
}

private func toSwiftColorTargets(_ vec: WebKit.SwiftWebGPUColorTargetVector) -> [SwiftWebGPUColorTargetDesc] {
    let count = vec.size()
    guard count > 0 else { return [] }
    var out: [SwiftWebGPUColorTargetDesc] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        let ct = vec[i]
        out.append(
            SwiftWebGPUColorTargetDesc(
                present: ct.present,
                formatRaw: ct.formatRaw,
                writeMaskRaw: ct.writeMaskRaw,
                hasBlend: ct.hasBlend,
                colorOpRaw: ct.colorOpRaw,
                colorSrcRaw: ct.colorSrcRaw,
                colorDstRaw: ct.colorDstRaw,
                alphaOpRaw: ct.alphaOpRaw,
                alphaSrcRaw: ct.alphaSrcRaw,
                alphaDstRaw: ct.alphaDstRaw
            )
        )
    }
    return out
}

private func toSwiftDepthStencil(_ ds: WebKit.SwiftWebGPUDepthStencilInput) -> SwiftWebGPUDepthStencilDesc? {
    guard ds.present else { return nil }
    return SwiftWebGPUDepthStencilDesc(
        formatRaw: ds.formatRaw,
        hasDepthWriteEnabled: ds.hasDepthWriteEnabled,
        depthWriteEnabled: ds.depthWriteEnabled,
        hasDepthCompare: ds.hasDepthCompare,
        depthCompareRaw: ds.depthCompareRaw,
        stencilFrontCompareRaw: ds.stencilFrontCompareRaw,
        stencilFrontFailOpRaw: ds.stencilFrontFailOpRaw,
        stencilFrontDepthFailOpRaw: ds.stencilFrontDepthFailOpRaw,
        stencilFrontPassOpRaw: ds.stencilFrontPassOpRaw,
        stencilBackCompareRaw: ds.stencilBackCompareRaw,
        stencilBackFailOpRaw: ds.stencilBackFailOpRaw,
        stencilBackDepthFailOpRaw: ds.stencilBackDepthFailOpRaw,
        stencilBackPassOpRaw: ds.stencilBackPassOpRaw,
        stencilReadMask: ds.stencilReadMask,
        stencilWriteMask: ds.stencilWriteMask,
        depthBias: ds.depthBias,
        depthBiasSlopeScale: ds.depthBiasSlopeScale,
        depthBiasClamp: ds.depthBiasClamp
    )
}

@_expose(Cxx)
final class RemoteWebGPUSwiftSession: Sendable {
    private let bridgeBox: CallbackBridgeBox
    private let pendingWork = PendingWorkQueue()
    private let instance: SwiftWebGPUInstance
    private let heap = WorkQueueHeap()

    @used
    init(bridge: WebKit.RemoteWebGPUSwiftCallbackBridge) {
        let box = CallbackBridgeBox(value: bridge)
        self.bridgeBox = box
        let workQueue = self.pendingWork
        self.instance = SwiftWebGPUInstance { workItem in
            let workID = workQueue.enqueue(workItem)
            box.value.scheduleWork(workID)
        }
    }

    @used
    func runWorkItem(_ workItemID: UInt64) {
        pendingWork.take(workItemID)?()
    }

    @used
    func destroyAndClear() {
        heap.destroyDevicesAndClear()
        instance.destroy()
        pendingWork.clear()
    }

    @used
    func objectExistsAndValid(_ identifier: UInt64) -> WebKit.SwiftWebGPUExistsAndValidData {
        var exists = false
        var allValid = true

        func check(_ present: Bool, _ valid: Bool) {
            if present {
                exists = true
                if !valid {
                    allValid = false
                }
            }
        }

        if let o = heap.adapters[identifier] { check(true, o.isValid) }
        if let o = heap.bindGroups[identifier] { check(true, o.isValid) }
        if let o = heap.bindGroupLayouts[identifier] { check(true, o.isValid) }
        if let o = heap.buffers[identifier] { check(true, o.isValid) }
        if let o = heap.commandBuffers[identifier] { check(true, o.isValid) }
        if let o = heap.commandEncoders[identifier] { check(true, o.isValid) }
        if let o = heap.computePassEncoders[identifier] { check(true, o.isValid) }
        if let o = heap.computePipelines[identifier] { check(true, o.isValid) }
        if let o = heap.devices[identifier] { check(true, o.isValid) }
        if let o = heap.externalTextures[identifier] { check(true, o.isValid) }
        if let o = heap.pipelineLayouts[identifier] { check(true, o.isValid) }
        if let o = heap.presentationContexts[identifier] { check(true, o.isValid) }
        if let o = heap.querySets[identifier] { check(true, o.isValid) }
        if let o = heap.queues[identifier] { check(true, o.isValid) }
        if let o = heap.renderBundles[identifier] { check(true, o.isValid) }
        if let o = heap.renderBundleEncoders[identifier] { check(true, o.isValid) }
        if let o = heap.renderPassEncoders[identifier] { check(true, o.isValid) }
        if let o = heap.renderPipelines[identifier] { check(true, o.isValid) }
        if let o = heap.samplers[identifier] { check(true, o.isValid) }
        if let o = heap.shaderModules[identifier] { check(true, o.isValid) }
        if let o = heap.textures[identifier] { check(true, o.isValid) }
        if let o = heap.textureViews[identifier] { check(true, o.isValid) }
        if let o = heap.xrBindings[identifier] { check(true, o.isValid) }
        if let o = heap.xrProjectionLayers[identifier] { check(true, o.isValid) }
        if let o = heap.xrSubImages[identifier] { check(true, o.isValid) }
        if let o = heap.xrViews[identifier] { check(true, o.isValid) }

        return WebKit.SwiftWebGPUExistsAndValidData(exists: exists, valid: exists && allValid)
    }

    // MARK: - RemoteGPU

    @used
    func requestAdapter(
        hasPowerPreference: Bool,
        powerPreferenceRaw: UInt8,
        forceFallbackAdapter: Bool,
        xrCompatible: Bool,
        adapterIdentifier: UInt64,
        callbackID: UInt64
    ) {
        let heapRef = heap
        let bridge = bridgeBox
        instance.requestAdapter(
            hasPowerPreference: hasPowerPreference,
            powerPreferenceRaw: powerPreferenceRaw,
            forceFallbackAdapter: forceFallbackAdapter,
            xrCompatible: xrCompatible
        ) { adapter in
            guard let adapter else {
                bridge.value.completeRequestAdapter(
                    callbackID,
                    false,
                    WTF.String(""),
                    WebKit.SwiftWebGPUByteVector(),
                    WebKit.SwiftWebGPULimitsData(),
                    false,
                    0,
                    0,
                    false
                )
                return
            }
            heapRef.adapters[adapterIdentifier] = adapter
            let info = adapter.info()
            bridge.value.completeRequestAdapter(
                callbackID,
                true,
                WTF.String(info.name),
                toCxxByteVector(adapter.featureRawValues()),
                toCxxLimits(adapter.limits()),
                info.isFallbackAdapter,
                info.subgroupMinSize,
                info.subgroupMaxSize,
                info.hasUnifiedMemory
            )
        }
    }

    @used
    func createPresentationContext(_ identifier: UInt64) {
        heap.presentationContexts[identifier] = instance.createPresentationContext()
    }

    // MARK: - RemoteAdapter

    @used
    func adapterRequestDevice(
        adapterIdentifier: UInt64,
        label: WTF.String,
        requiredFeatureRaws: WebKit.SwiftWebGPUByteVector,
        hasRequiredLimits: Bool,
        requiredLimits: WebKit.SwiftWebGPULimitsData,
        deviceIdentifier: UInt64,
        queueIdentifier: UInt64,
        callbackID: UInt64
    ) {
        let bridge = bridgeBox
        guard let adapter = heap.adapters[adapterIdentifier] else {
            bridge.value.completeRequestDevice(
                callbackID,
                false,
                WebKit.SwiftWebGPUByteVector(),
                WebKit.SwiftWebGPULimitsData(),
                WTF.String("Adapter not found")
            )
            return
        }
        let heapRef = heap
        adapter.requestDevice(
            label: toSwiftString(label),
            requiredFeatureRaws: toSwiftByteArray(requiredFeatureRaws),
            requiredLimits: hasRequiredLimits ? toSwiftLimits(requiredLimits) : nil
        ) { device, error in
            guard let device else {
                bridge.value.completeRequestDevice(
                    callbackID,
                    false,
                    WebKit.SwiftWebGPUByteVector(),
                    WebKit.SwiftWebGPULimitsData(),
                    WTF.String(error ?? "Failed to create device")
                )
                return
            }
            heapRef.devices[deviceIdentifier] = device
            heapRef.queues[queueIdentifier] = device.queue()
            bridge.value.completeRequestDevice(
                callbackID,
                true,
                toCxxByteVector(device.featureRawValues()),
                toCxxLimits(device.limits()),
                WTF.String("")
            )
        }
    }

    @used
    func removeAdapter(_ identifier: UInt64) {
        heap.adapters.removeValue(forKey: identifier)
    }

    // MARK: - RemoteDevice

    @used
    func deviceDestroy(_ deviceIdentifier: UInt64) {
        heap.devices[deviceIdentifier]?.destroy()
    }

    @used
    func deviceCleanupBeforeDestruct(_ deviceIdentifier: UInt64) {
        guard let device = heap.devices[deviceIdentifier] else { return }
        device.setUncapturedErrorCallback(nil)
        device.resolveDeviceLostPromise { _, _ in }
    }

    @used
    func removeDevice(_ identifier: UInt64) {
        deviceCleanupBeforeDestruct(identifier)
        heap.devices.removeValue(forKey: identifier)
    }

    @used
    func deviceSetLabel(_ deviceIdentifier: UInt64, label: WTF.String) {
        heap.devices[deviceIdentifier]?.setLabel(toSwiftString(label))
    }

    @used
    func devicePauseAllErrorReporting(_ deviceIdentifier: UInt64, pause: Bool) {
        heap.devices[deviceIdentifier]?.pauseAllErrorReporting(pause)
    }

    @used
    func deviceGenerateValidationError(_ deviceIdentifier: UInt64, message: WTF.String) {
        heap.devices[deviceIdentifier]?.generateValidationError(toSwiftString(message))
    }

    @used
    func devicePushErrorScope(_ deviceIdentifier: UInt64, filterRaw: UInt8) {
        heap.devices[deviceIdentifier]?.pushErrorScope(filterRaw: filterRaw)
    }

    @used
    func devicePopErrorScope(_ deviceIdentifier: UInt64, callbackID: UInt64) {
        let bridge = bridgeBox
        guard let device = heap.devices[deviceIdentifier] else {
            bridge.value.completePopErrorScope(callbackID, false, false, 0, WTF.String(""))
            return
        }
        device.popErrorScope { success, hasError, errorTypeRaw, message in
            bridge.value.completePopErrorScope(callbackID, success, hasError, errorTypeRaw, WTF.String(message))
        }
    }

    @used
    func deviceSetListensForUncapturedErrors(_ deviceIdentifier: UInt64, listens: Bool) {
        guard let device = heap.devices[deviceIdentifier] else { return }
        if !listens {
            device.setUncapturedErrorCallback(nil)
            return
        }
        let bridge = bridgeBox
        device.setUncapturedErrorCallback { errorTypeRaw, message in
            bridge.value.didGenerateUncapturedError(deviceIdentifier, errorTypeRaw, WTF.String(message))
        }
    }

    @used
    func deviceResolveDeviceLostPromise(_ deviceIdentifier: UInt64, callbackID: UInt64) {
        let bridge = bridgeBox
        guard let device = heap.devices[deviceIdentifier] else {
            bridge.value.completeDeviceLost(callbackID, SwiftDeviceLostReason.destroyed.rawValue, true)
            return
        }
        device.resolveDeviceLostPromise { [weak device] reasonRaw, _ in
            let isLost = device?.isLost() ?? true
            bridge.value.completeDeviceLost(callbackID, reasonRaw, isLost)
        }
    }

    @used
    func deviceCreateXRBinding(_ deviceIdentifier: UInt64, xrBindingIdentifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.xrBindings[xrBindingIdentifier] = device.createXRBinding()
        return true
    }

    @used
    func deviceCreateBuffer(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        usageRaw: UInt16,
        size: UInt64,
        mappedAtCreation: Bool,
        bufferIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        let buffer = device.createBuffer(label: toSwiftString(label), usageRaw: usageRaw, size: size, mappedAtCreation: mappedAtCreation)
        heap.buffers[bufferIdentifier] = buffer
        heap.bufferStates[bufferIdentifier] = BufferMapTrackingState(
            isMapped: mappedAtCreation,
            pendingMap: false,
            mapModeRaw: mappedAtCreation ? SwiftMapMode.write.rawValue : 0
        )
        return true
    }

    @used
    func deviceCreateTexture(_ deviceIdentifier: UInt64, input: WebKit.SwiftWebGPUTextureInput, textureIdentifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.textures[textureIdentifier] = device.createTexture(
            label: toSwiftString(input.label),
            usageRaw: input.usageRaw,
            dimensionRaw: input.dimensionRaw,
            width: input.width,
            height: input.height,
            depthOrArrayLayers: input.depthOrArrayLayers,
            formatRaw: input.formatRaw,
            mipLevelCount: input.mipLevelCount,
            sampleCount: input.sampleCount,
            viewFormatRaws: toSwiftByteArray(input.viewFormatRaws)
        )
        return true
    }

    @used
    func deviceCreateSampler(_ deviceIdentifier: UInt64, input: WebKit.SwiftWebGPUSamplerInput, samplerIdentifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.samplers[samplerIdentifier] = device.createSampler(
            label: toSwiftString(input.label),
            addressModeURaw: input.addressModeURaw,
            addressModeVRaw: input.addressModeVRaw,
            addressModeWRaw: input.addressModeWRaw,
            magFilterRaw: input.magFilterRaw,
            minFilterRaw: input.minFilterRaw,
            mipmapFilterRaw: input.mipmapFilterRaw,
            lodMinClamp: input.lodMinClamp,
            lodMaxClamp: input.lodMaxClamp,
            hasCompare: input.hasCompare,
            compareRaw: input.compareRaw,
            maxAnisotropy: input.maxAnisotropy
        )
        return true
    }

    #if HAVE_IOSURFACE
    @used
    func deviceImportExternalTexture(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        ioSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle?,
        colorSpaceRaw: UInt8,
        visibleWidth: UInt32,
        visibleHeight: UInt32,
        linearHDRHeadroom: Float,
        externalTextureIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.externalTextures[externalTextureIdentifier] = device.importExternalTexture(
            label: toSwiftString(label),
            ioSurface: copyIOSurface(ioSurfaceHandle),
            colorSpaceRaw: colorSpaceRaw,
            visibleWidth: visibleWidth,
            visibleHeight: visibleHeight,
            linearHDRHeadroom: linearHDRHeadroom
        )
        return true
    }

    @used
    func deviceUpdateExternalTexture(_ externalTextureIdentifier: UInt64, ioSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle?) {
        heap.externalTextures[externalTextureIdentifier]?.updateExternalTexture(copyIOSurface(ioSurfaceHandle))
    }
    #endif

    @used
    func deviceCreateBindGroupLayout(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        entries: WebKit.SwiftWebGPUBindGroupLayoutEntryVector,
        bindGroupLayoutIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        let count = entries.size()
        var descs: [SwiftWebGPUBindGroupLayoutEntryDesc] = []
        descs.reserveCapacity(count)
        for i in 0..<count {
            let e = entries[i]
            descs.append(
                SwiftWebGPUBindGroupLayoutEntryDesc(
                    binding: e.binding,
                    visibilityRaw: e.visibilityRaw,
                    bindingKind: e.bindingKind,
                    bufferTypeRaw: e.bufferTypeRaw,
                    hasDynamicOffset: e.hasDynamicOffset,
                    minBindingSize: e.minBindingSize,
                    samplerTypeRaw: e.samplerTypeRaw,
                    textureSampleTypeRaw: e.textureSampleTypeRaw,
                    viewDimensionRaw: e.viewDimensionRaw,
                    multisampled: e.multisampled,
                    storageAccessRaw: e.storageAccessRaw,
                    storageFormatRaw: e.storageFormatRaw
                )
            )
        }
        heap.bindGroupLayouts[bindGroupLayoutIdentifier] = device.createBindGroupLayout(label: toSwiftString(label), entries: descs)
        return true
    }

    @used
    func deviceCreatePipelineLayout(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        bindGroupLayoutIdentifiers: WebKit.SwiftWebGPUUInt64Vector,
        isAutogenerated: Bool,
        isAutoImmediateSize: Bool,
        immediateSize: UInt32,
        pipelineLayoutIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        if isAutoImmediateSize && !isAutogenerated { return false }
        let ids = toSwiftUInt64Array(bindGroupLayoutIdentifiers)
        if isAutogenerated && (!ids.isEmpty || immediateSize != 0) { return false }
        var layouts: [SwiftWebGPUBindGroupLayout] = []
        layouts.reserveCapacity(ids.count)
        for id in ids {
            guard let bgl = heap.bindGroupLayouts[id] else { return false }
            layouts.append(bgl)
        }
        heap.pipelineLayouts[pipelineLayoutIdentifier] = device.createPipelineLayout(
            label: toSwiftString(label),
            bindGroupLayouts: layouts,
            isAutogenerated: isAutogenerated,
            isAutoImmediateSize: isAutoImmediateSize,
            immediateSize: immediateSize
        )
        return true
    }

    @used
    func deviceCreateBindGroup(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        layoutIdentifier: UInt64,
        entries: WebKit.SwiftWebGPUBindGroupEntryVector,
        bindGroupIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier], let layout = heap.bindGroupLayouts[layoutIdentifier] else { return false }
        let count = entries.size()
        var descs: [SwiftWebGPUBindGroupEntryDesc] = []
        descs.reserveCapacity(count)
        for i in 0..<count {
            let e = entries[i]
            var buf: SwiftWebGPUBuffer?
            var samp: SwiftWebGPUSampler?
            var tv: SwiftWebGPUTextureView?
            var tex: SwiftWebGPUTexture?
            var ext: SwiftWebGPUExternalTexture?
            switch e.resourceKind {
            case 0:
                guard let b = heap.buffers[e.resourceIdentifier] else { return false }
                buf = b
            case 1:
                guard let s = heap.samplers[e.resourceIdentifier] else { return false }
                samp = s
            case 2:
                guard let v = heap.textureViews[e.resourceIdentifier] else { return false }
                tv = v
            case 3:
                guard let t = heap.textures[e.resourceIdentifier] else { return false }
                tex = t
            case 4:
                guard let x = heap.externalTextures[e.resourceIdentifier] else { return false }
                ext = x
            default:
                return false
            }
            descs.append(
                SwiftWebGPUBindGroupEntryDesc(
                    binding: e.binding,
                    resourceKind: e.resourceKind,
                    buffer: buf,
                    bufferOffset: e.bufferOffset,
                    hasBufferSize: e.hasBufferSize,
                    bufferSize: e.bufferSize,
                    sampler: samp,
                    textureView: tv,
                    texture: tex,
                    externalTexture: ext
                )
            )
        }
        heap.bindGroups[bindGroupIdentifier] = device.createBindGroup(label: toSwiftString(label), layout: layout, entries: descs)
        return true
    }

    @used
    func deviceCreateShaderModule(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        code: WTF.String,
        hints: WebKit.SwiftWebGPUShaderHintVector,
        shaderModuleIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        let count = hints.size()
        var swiftHints: [SwiftWebGPUShaderCompilationHint] = []
        swiftHints.reserveCapacity(count)
        for i in 0..<count {
            let h = hints[i]
            guard let layout = heap.pipelineLayouts[h.pipelineLayoutIdentifier] else { return false }
            swiftHints.append(SwiftWebGPUShaderCompilationHint(entryPoint: toSwiftString(h.entryPoint), layout: layout))
        }
        heap.shaderModules[shaderModuleIdentifier] = device.createShaderModule(
            label: toSwiftString(label),
            code: toSwiftString(code),
            hints: swiftHints
        )
        return true
    }

    private func resolvePipelineLayout(
        hasLayout: Bool,
        layoutIdentifier: UInt64,
        allowMissing: Bool
    ) -> (ok: Bool, layout: SwiftWebGPUPipelineLayout?) {
        if !hasLayout {
            return allowMissing ? (true, nil) : (false, nil)
        }
        guard let layout = heap.pipelineLayouts[layoutIdentifier] else {
            return (false, nil)
        }
        return (true, layout)
    }

    @used
    func deviceCreateComputePipeline(
        _ deviceIdentifier: UInt64,
        input: WebKit.SwiftWebGPUComputePipelineInput,
        computePipelineIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier], let module = heap.shaderModules[input.moduleIdentifier] else { return false }
        let resolvedLayout = resolvePipelineLayout(
            hasLayout: input.hasLayout,
            layoutIdentifier: input.layoutIdentifier,
            allowMissing: false
        )
        guard resolvedLayout.ok else { return false }
        heap.computePipelines[computePipelineIdentifier] = device.createComputePipeline(
            label: toSwiftString(input.label),
            layout: resolvedLayout.layout,
            module: module,
            entryPoint: input.hasEntryPoint ? toSwiftString(input.entryPoint) : nil,
            constants: toSwiftConstants(input.constants)
        )
        return true
    }

    @used
    func deviceCreateComputePipelineAsync(
        _ deviceIdentifier: UInt64,
        input: WebKit.SwiftWebGPUComputePipelineInput,
        allowMissingLayout: Bool,
        hasPipelineToReplace: Bool,
        pipelineToReplaceIdentifier: UInt64,
        computePipelineIdentifier: UInt64,
        callbackID: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier], let module = heap.shaderModules[input.moduleIdentifier] else { return false }
        let resolvedLayout = resolvePipelineLayout(
            hasLayout: input.hasLayout,
            layoutIdentifier: input.layoutIdentifier,
            allowMissing: allowMissingLayout
        )
        guard resolvedLayout.ok else { return false }
        if hasPipelineToReplace && heap.computePipelines[pipelineToReplaceIdentifier] == nil {
            return false
        }
        let heapRef = heap
        let bridge = bridgeBox
        device.createComputePipelineAsync(
            label: toSwiftString(input.label),
            layout: resolvedLayout.layout,
            module: module,
            entryPoint: input.hasEntryPoint ? toSwiftString(input.entryPoint) : nil,
            constants: toSwiftConstants(input.constants)
        ) { pipeline, _, error in
            guard let pipeline else {
                bridge.value.completeCreatePipelineAsync(callbackID, false, WTF.String(error ?? ""))
                return
            }
            heapRef.computePipelines[computePipelineIdentifier] = pipeline
            bridge.value.completeCreatePipelineAsync(callbackID, true, WTF.String(""))
        }
        return true
    }

    @used
    func deviceCreateRenderPipeline(
        _ deviceIdentifier: UInt64,
        input: WebKit.SwiftWebGPURenderPipelineInput,
        renderPipelineIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier], let vModule = heap.shaderModules[input.vertexModuleIdentifier] else {
            return false
        }
        let resolvedLayout = resolvePipelineLayout(
            hasLayout: input.hasLayout,
            layoutIdentifier: input.layoutIdentifier,
            allowMissing: false
        )
        guard resolvedLayout.ok else { return false }
        var fModule: SwiftWebGPUShaderModule?
        if input.hasFragment {
            guard let m = heap.shaderModules[input.fragmentModuleIdentifier] else { return false }
            fModule = m
        }
        heap.renderPipelines[renderPipelineIdentifier] = device.createRenderPipeline(
            label: toSwiftString(input.label),
            layout: resolvedLayout.layout,
            vertexModule: vModule,
            vertexEntryPoint: input.hasVertexEntryPoint ? toSwiftString(input.vertexEntryPoint) : nil,
            vertexConstants: toSwiftConstants(input.vertexConstants),
            vertexBuffers: toSwiftVertexBuffers(input.vertexBuffers),
            topologyRaw: input.topologyRaw,
            hasStripIndexFormat: input.hasStripIndexFormat,
            stripIndexFormatRaw: input.stripIndexFormatRaw,
            frontFaceRaw: input.frontFaceRaw,
            cullModeRaw: input.cullModeRaw,
            unclippedDepth: input.unclippedDepth,
            depthStencil: toSwiftDepthStencil(input.depthStencil),
            sampleCount: input.sampleCount,
            sampleMask: input.sampleMask,
            alphaToCoverageEnabled: input.alphaToCoverageEnabled,
            fragmentModule: fModule,
            fragmentEntryPoint: (input.hasFragment && input.hasFragmentEntryPoint) ? toSwiftString(input.fragmentEntryPoint) : nil,
            fragmentConstants: input.hasFragment ? toSwiftConstants(input.fragmentConstants) : [],
            colorTargets: input.hasFragment ? toSwiftColorTargets(input.colorTargets) : []
        )
        return true
    }

    @used
    func deviceCreateRenderPipelineAsync(
        _ deviceIdentifier: UInt64,
        input: WebKit.SwiftWebGPURenderPipelineInput,
        allowMissingLayout: Bool,
        hasPipelineToReplace: Bool,
        pipelineToReplaceIdentifier: UInt64,
        renderPipelineIdentifier: UInt64,
        callbackID: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier], let vModule = heap.shaderModules[input.vertexModuleIdentifier] else {
            return false
        }
        let resolvedLayout = resolvePipelineLayout(
            hasLayout: input.hasLayout,
            layoutIdentifier: input.layoutIdentifier,
            allowMissing: allowMissingLayout
        )
        guard resolvedLayout.ok else { return false }
        if hasPipelineToReplace && heap.renderPipelines[pipelineToReplaceIdentifier] == nil {
            return false
        }
        var fModule: SwiftWebGPUShaderModule?
        if input.hasFragment {
            guard let m = heap.shaderModules[input.fragmentModuleIdentifier] else { return false }
            fModule = m
        }
        let heapRef = heap
        let bridge = bridgeBox
        device.createRenderPipelineAsync(
            label: toSwiftString(input.label),
            layout: resolvedLayout.layout,
            vertexModule: vModule,
            vertexEntryPoint: input.hasVertexEntryPoint ? toSwiftString(input.vertexEntryPoint) : nil,
            vertexConstants: toSwiftConstants(input.vertexConstants),
            vertexBuffers: toSwiftVertexBuffers(input.vertexBuffers),
            topologyRaw: input.topologyRaw,
            hasStripIndexFormat: input.hasStripIndexFormat,
            stripIndexFormatRaw: input.stripIndexFormatRaw,
            frontFaceRaw: input.frontFaceRaw,
            cullModeRaw: input.cullModeRaw,
            unclippedDepth: input.unclippedDepth,
            depthStencil: toSwiftDepthStencil(input.depthStencil),
            sampleCount: input.sampleCount,
            sampleMask: input.sampleMask,
            alphaToCoverageEnabled: input.alphaToCoverageEnabled,
            fragmentModule: fModule,
            fragmentEntryPoint: (input.hasFragment && input.hasFragmentEntryPoint) ? toSwiftString(input.fragmentEntryPoint) : nil,
            fragmentConstants: input.hasFragment ? toSwiftConstants(input.fragmentConstants) : [],
            colorTargets: input.hasFragment ? toSwiftColorTargets(input.colorTargets) : []
        ) { pipeline, _, error in
            guard let pipeline else {
                bridge.value.completeCreatePipelineAsync(callbackID, false, WTF.String(error ?? ""))
                return
            }
            heapRef.renderPipelines[renderPipelineIdentifier] = pipeline
            bridge.value.completeCreatePipelineAsync(callbackID, true, WTF.String(""))
        }
        return true
    }

    @used
    func deviceCreateCommandEncoder(_ deviceIdentifier: UInt64, label: WTF.String, commandEncoderIdentifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.commandEncoders[commandEncoderIdentifier] = device.createCommandEncoder(label: toSwiftString(label))
        return true
    }

    @used
    func deviceCreateRenderBundleEncoder(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        colorFormatRaws: WebKit.SwiftWebGPUInt32Vector,
        hasDepthStencilFormat: Bool,
        depthStencilFormatRaw: UInt8,
        sampleCount: UInt32,
        depthReadOnly: Bool,
        stencilReadOnly: Bool,
        renderBundleEncoderIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.renderBundleEncoders[renderBundleEncoderIdentifier] = device.createRenderBundleEncoder(
            label: toSwiftString(label),
            colorFormatRaws: toSwiftInt32Array(colorFormatRaws),
            hasDepthStencilFormat: hasDepthStencilFormat,
            depthStencilFormatRaw: depthStencilFormatRaw,
            sampleCount: sampleCount,
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly
        )
        return true
    }

    @used
    func deviceCreateQuerySet(
        _ deviceIdentifier: UInt64,
        label: WTF.String,
        typeRaw: UInt8,
        count: UInt32,
        querySetIdentifier: UInt64
    ) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.querySets[querySetIdentifier] = device.createQuerySet(label: toSwiftString(label), typeRaw: typeRaw, count: count)
        return true
    }

    @used
    func deviceCreateInvalidBindGroup(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.bindGroups[identifier] = device.createInvalidBindGroup()
        return true
    }

    @used
    func deviceCreateInvalidBindGroupLayout(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.bindGroupLayouts[identifier] = device.createInvalidBindGroupLayout()
        return true
    }

    @used
    func deviceCreateInvalidBuffer(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.buffers[identifier] = device.createInvalidBuffer()
        heap.bufferStates[identifier] = BufferMapTrackingState(isMapped: false, pendingMap: false, mapModeRaw: 0)
        return true
    }

    @used
    func deviceCreateInvalidCommandBuffer(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.commandBuffers[identifier] = device.createInvalidCommandBuffer()
        return true
    }

    @used
    func deviceCreateInvalidCommandEncoder(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.commandEncoders[identifier] = device.createInvalidCommandEncoder()
        return true
    }

    @used
    func deviceCreateInvalidComputePipeline(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.computePipelines[identifier] = device.createInvalidComputePipeline()
        return true
    }

    @used
    func deviceCreateInvalidPipelineLayout(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.pipelineLayouts[identifier] = device.createInvalidPipelineLayout()
        return true
    }

    @used
    func deviceCreateInvalidQuerySet(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.querySets[identifier] = device.createInvalidQuerySet()
        return true
    }

    @used
    func deviceCreateInvalidRenderBundleEncoder(_ deviceIdentifier: UInt64, error: WTF.String, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.renderBundleEncoders[identifier] = device.createInvalidRenderBundleEncoder(toSwiftString(error))
        return true
    }

    @used
    func deviceCreateInvalidRenderPipeline(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.renderPipelines[identifier] = device.createInvalidRenderPipeline()
        return true
    }

    @used
    func deviceCreateInvalidSampler(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.samplers[identifier] = device.createInvalidSampler()
        return true
    }

    @used
    func deviceCreateInvalidShaderModule(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.shaderModules[identifier] = device.createInvalidShaderModule()
        return true
    }

    @used
    func deviceCreateInvalidTexture(_ deviceIdentifier: UInt64, identifier: UInt64) -> Bool {
        guard let device = heap.devices[deviceIdentifier] else { return false }
        heap.textures[identifier] = device.createInvalidTexture()
        return true
    }

    // MARK: - RemoteQueue

    @used
    func queueSubmit(_ queueIdentifier: UInt64, commandBufferIdentifiers: WebKit.SwiftWebGPUUInt64Vector) {
        guard let queue = heap.queues[queueIdentifier] else { return }
        let ids = toSwiftUInt64Array(commandBufferIdentifiers)
        var cbs: [SwiftWebGPUCommandBuffer] = []
        cbs.reserveCapacity(ids.count)
        for id in ids {
            guard let cb = heap.commandBuffers[id] else { return }
            cbs.append(cb)
        }
        queue.submit(commandBuffers: cbs)
    }

    @used
    func queueOnSubmittedWorkDone(_ queueIdentifier: UInt64, callbackID: UInt64) {
        let bridge = bridgeBox
        guard let queue = heap.queues[queueIdentifier] else {
            bridge.value.completeSubmittedWorkDone(callbackID, false)
            return
        }
        queue.onSubmittedWorkDone { success in
            bridge.value.completeSubmittedWorkDone(callbackID, success)
        }
    }

    @used
    func queueWriteBuffer(
        _ queueIdentifier: UInt64,
        bufferIdentifier: UInt64,
        bufferOffset: UInt64,
        bytes: WebKit.SwiftWebGPUByteVector
    ) -> Bool {
        guard let queue = heap.queues[queueIdentifier], let buffer = heap.buffers[bufferIdentifier] else { return false }
        #if compiler(>=6.4) && (HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA)
        queue.writeBuffer(buffer, bufferOffset: bufferOffset, data: bytes.span())
        #else
        queue.writeBuffer(buffer, bufferOffset: bufferOffset, data: toSwiftByteArray(bytes))
        #endif
        return true
    }

    @used
    func queueWriteTexture(
        _ queueIdentifier: UInt64,
        destination: WebKit.SwiftWebGPUImageCopyTextureInput,
        bytes: WebKit.SwiftWebGPUByteVector,
        dataOffset: UInt64,
        hasBytesPerRow: Bool,
        bytesPerRow: UInt32,
        hasRowsPerImage: Bool,
        rowsPerImage: UInt32,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) -> Bool {
        guard let queue = heap.queues[queueIdentifier], let texture = heap.textures[destination.textureIdentifier] else { return false }
        #if compiler(>=6.4) && (HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA)
        queue.writeTexture(
            texture: texture,
            mipLevel: destination.mipLevel,
            originX: destination.originX,
            originY: destination.originY,
            originZ: destination.originZ,
            aspectRaw: destination.aspectRaw,
            data: bytes.span(),
            dataOffset: dataOffset,
            hasBytesPerRow: hasBytesPerRow,
            bytesPerRow: bytesPerRow,
            hasRowsPerImage: hasRowsPerImage,
            rowsPerImage: rowsPerImage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
        #else
        queue.writeTexture(
            texture: texture,
            mipLevel: destination.mipLevel,
            originX: destination.originX,
            originY: destination.originY,
            originZ: destination.originZ,
            aspectRaw: destination.aspectRaw,
            data: toSwiftByteArray(bytes),
            dataOffset: dataOffset,
            hasBytesPerRow: hasBytesPerRow,
            bytesPerRow: bytesPerRow,
            hasRowsPerImage: hasRowsPerImage,
            rowsPerImage: rowsPerImage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
        #endif
        return true
    }

    #if HAVE_IOSURFACE
    @used
    func queueCopyExternalImageToTexture(
        _ queueIdentifier: UInt64,
        ioSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle?,
        hasPixelData: Bool,
        pixelData: WebKit.SwiftWebGPUByteVector,
        pixelDataBytesPerRow: UInt32,
        sourceOriginX: UInt32,
        sourceOriginY: UInt32,
        flipY: Bool,
        destination: WebKit.SwiftWebGPUImageCopyTextureInput,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let queue = heap.queues[queueIdentifier], let texture = heap.textures[destination.textureIdentifier] else { return }
        queue.copyExternalImageToTexture(
            ioSurface: copyIOSurface(ioSurfaceHandle),
            pixelData: hasPixelData ? toSwiftByteArray(pixelData) : nil,
            pixelDataBytesPerRow: pixelDataBytesPerRow,
            sourceOriginX: sourceOriginX,
            sourceOriginY: sourceOriginY,
            flipY: flipY,
            destinationTexture: texture,
            destinationMipLevel: destination.mipLevel,
            destinationOriginX: destination.originX,
            destinationOriginY: destination.originY,
            destinationOriginZ: destination.originZ,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
    }
    #endif

    @used
    func queueSetLabel(_ queueIdentifier: UInt64, label: WTF.String) {
        heap.queues[queueIdentifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeQueue(_ identifier: UInt64) {
        heap.queues.removeValue(forKey: identifier)
    }

    // MARK: - RemoteBuffer

    @used
    func bufferMapAsync(
        _ bufferIdentifier: UInt64,
        modeRaw: UInt8,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64,
        maxInlineCopySize: UInt64,
        callbackID: UInt64
    ) {
        let bridge = bridgeBox
        guard let buffer = heap.buffers[bufferIdentifier] else {
            bridge.value.completeMapAsync(callbackID, false, false, WebKit.SwiftWebGPUByteVector())
            return
        }
        var tracking = heap.bufferStates[bufferIdentifier] ?? BufferMapTrackingState(isMapped: false, pendingMap: false, mapModeRaw: 0)
        if tracking.pendingMap {
            bridge.value.completeMapAsync(callbackID, false, false, WebKit.SwiftWebGPUByteVector())
            return
        }
        tracking.pendingMap = true
        heap.bufferStates[bufferIdentifier] = tracking

        let heapRef = heap
        buffer.mapAsync(modeRaw: modeRaw, offset: offset, hasSize: hasSize, size: size) { success in
            var st = heapRef.bufferStates[bufferIdentifier] ?? BufferMapTrackingState(isMapped: false, pendingMap: false, mapModeRaw: 0)
            let mapWasPending = st.pendingMap
            st.pendingMap = false
            if !success {
                heapRef.bufferStates[bufferIdentifier] = st
                bridge.value.completeMapAsync(callbackID, false, false, WebKit.SwiftWebGPUByteVector())
                return
            }
            var hasInline = false
            var inlineBytes = WebKit.SwiftWebGPUByteVector()
            if mapWasPending {
                st.isMapped = true
                st.mapModeRaw = modeRaw
                if hasSize {
                    if size == 0 {
                        hasInline = true
                    } else if size <= maxInlineCopySize, let readBytes = buffer.readMappedBytes(offset: offset, length: size) {
                        hasInline = true
                        inlineBytes = toCxxByteVector(readBytes)
                    }
                }
            }
            heapRef.bufferStates[bufferIdentifier] = st
            bridge.value.completeMapAsync(callbackID, true, hasInline, inlineBytes)
        }
    }

    @used
    func bufferGetMappedRange(
        _ bufferIdentifier: UInt64,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64
    ) -> WebKit.SwiftWebGPUMappedRangeResultData {
        guard let buffer = heap.buffers[bufferIdentifier], let st = heap.bufferStates[bufferIdentifier], st.isMapped else {
            return WebKit.SwiftWebGPUMappedRangeResultData(ok: false, bytes: WebKit.SwiftWebGPUByteVector())
        }
        guard let range = buffer.validateAndRegisterMappedRange(offset: offset, hasSize: hasSize, size: size) else {
            return WebKit.SwiftWebGPUMappedRangeResultData(ok: true, bytes: WebKit.SwiftWebGPUByteVector())
        }
        if range.length == 0 {
            return WebKit.SwiftWebGPUMappedRangeResultData(ok: true, bytes: WebKit.SwiftWebGPUByteVector())
        }
        guard let bytes = buffer.readMappedBytes(offset: range.offset, length: range.length) else {
            return WebKit.SwiftWebGPUMappedRangeResultData(ok: true, bytes: WebKit.SwiftWebGPUByteVector())
        }
        return WebKit.SwiftWebGPUMappedRangeResultData(ok: true, bytes: toCxxByteVector(bytes))
    }

    @used
    func bufferUnmap(_ bufferIdentifier: UInt64) {
        if let st = heap.bufferStates[bufferIdentifier], st.isMapped || st.pendingMap {
            heap.buffers[bufferIdentifier]?.unmap()
        }
        heap.bufferStates[bufferIdentifier] = BufferMapTrackingState(isMapped: false, pendingMap: false, mapModeRaw: 0)
    }

    @used
    func bufferCopyBytes(_ bufferIdentifier: UInt64, bytes: WebKit.SwiftWebGPUByteVector, offset: UInt64) -> Bool {
        guard let buffer = heap.buffers[bufferIdentifier], let st = heap.bufferStates[bufferIdentifier] else { return false }
        let writeFlag = SwiftMapMode.write.rawValue
        if st.pendingMap || !st.isMapped || (st.mapModeRaw & writeFlag) == 0 {
            return false
        }
        #if compiler(>=6.4) && (HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA)
        return buffer.writeMappedBytes(bytes.span(), offset: offset)
        #else
        return buffer.writeMappedBytes(toSwiftByteArray(bytes), offset: offset)
        #endif
    }

    @used
    func bufferDestroy(_ bufferIdentifier: UInt64) {
        bufferUnmap(bufferIdentifier)
        heap.buffers[bufferIdentifier]?.destroy()
    }

    @used
    func bufferSetLabel(_ bufferIdentifier: UInt64, label: WTF.String) {
        heap.buffers[bufferIdentifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeBuffer(_ identifier: UInt64) {
        heap.buffers.removeValue(forKey: identifier)
        heap.bufferStates.removeValue(forKey: identifier)
    }

    // MARK: - RemoteTexture / TextureView / ExternalTexture

    @used
    func textureCreateView(_ textureIdentifier: UInt64, input: WebKit.SwiftWebGPUTextureViewInput, textureViewIdentifier: UInt64) -> Bool {
        guard let texture = heap.textures[textureIdentifier] else { return false }
        heap.textureViews[textureViewIdentifier] = texture.createView(
            hasDescriptor: input.hasDescriptor,
            label: toSwiftString(input.label),
            hasFormat: input.hasFormat,
            formatRaw: input.formatRaw,
            hasDimension: input.hasDimension,
            dimensionRaw: input.dimensionRaw,
            baseMipLevel: input.baseMipLevel,
            hasMipLevelCount: input.hasMipLevelCount,
            mipLevelCount: input.mipLevelCount,
            baseArrayLayer: input.baseArrayLayer,
            hasArrayLayerCount: input.hasArrayLayerCount,
            arrayLayerCount: input.arrayLayerCount,
            aspectRaw: input.aspectRaw,
            usageRaw: input.usageRaw,
            swizzleR: input.swizzleR,
            swizzleG: input.swizzleG,
            swizzleB: input.swizzleB,
            swizzleA: input.swizzleA
        )
        return true
    }

    @used
    func textureCreateInvalidView(_ textureIdentifier: UInt64, textureViewIdentifier: UInt64) -> Bool {
        guard let texture = heap.textures[textureIdentifier] else { return false }
        heap.textureViews[textureViewIdentifier] = texture.createInvalidView()
        return true
    }

    @used
    func textureDestroy(_ identifier: UInt64) { heap.textures[identifier]?.destroy() }

    @used
    func textureUndestroy(_ identifier: UInt64) { heap.textures[identifier]?.undestroy() }

    @used
    func textureSetLabel(_ identifier: UInt64, label: WTF.String) { heap.textures[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeTexture(_ identifier: UInt64) { heap.textures.removeValue(forKey: identifier) }

    @used
    func textureViewSetLabel(_ identifier: UInt64, label: WTF.String) { heap.textureViews[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeTextureView(_ identifier: UInt64) { heap.textureViews.removeValue(forKey: identifier) }

    @used
    func externalTextureDestroy(_ identifier: UInt64) { heap.externalTextures[identifier]?.destroy() }

    @used
    func externalTextureUndestroy(_ identifier: UInt64) { heap.externalTextures[identifier]?.undestroy() }

    @used
    func externalTextureSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.externalTextures[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeExternalTexture(_ identifier: UInt64) { heap.externalTextures.removeValue(forKey: identifier) }

    // MARK: - Sampler / QuerySet / BindGroupLayout / PipelineLayout / BindGroup

    @used
    func samplerSetLabel(_ identifier: UInt64, label: WTF.String) { heap.samplers[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeSampler(_ identifier: UInt64) { heap.samplers.removeValue(forKey: identifier) }

    @used
    func querySetDestroy(_ identifier: UInt64) { heap.querySets[identifier]?.destroy() }

    @used
    func querySetSetLabel(_ identifier: UInt64, label: WTF.String) { heap.querySets[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeQuerySet(_ identifier: UInt64) { heap.querySets.removeValue(forKey: identifier) }

    @used
    func bindGroupLayoutSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.bindGroupLayouts[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeBindGroupLayout(_ identifier: UInt64) { heap.bindGroupLayouts.removeValue(forKey: identifier) }

    @used
    func pipelineLayoutSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.pipelineLayouts[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removePipelineLayout(_ identifier: UInt64) { heap.pipelineLayouts.removeValue(forKey: identifier) }

    @used
    func bindGroupUpdateExternalTextures(_ bindGroupIdentifier: UInt64, externalTextureIdentifier: UInt64) -> Bool {
        guard let bg = heap.bindGroups[bindGroupIdentifier], let ext = heap.externalTextures[externalTextureIdentifier] else {
            return false
        }
        return bg.updateExternalTextures(ext)
    }

    @used
    func bindGroupSetLabel(_ identifier: UInt64, label: WTF.String) { heap.bindGroups[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeBindGroup(_ identifier: UInt64) { heap.bindGroups.removeValue(forKey: identifier) }

    // MARK: - ShaderModule / Pipelines

    @used
    func shaderModuleCompilationInfo(_ identifier: UInt64, callbackID: UInt64) {
        let bridge = bridgeBox
        guard let module = heap.shaderModules[identifier] else {
            bridge.value.completeCompilationInfo(callbackID, WebKit.SwiftWebGPUCompilationMessageVector())
            return
        }
        module.compilationInfo { messages in
            var out = WebKit.SwiftWebGPUCompilationMessageVector()
            for msg in messages {
                out.append(
                    consuming: WebKit.SwiftWebGPUCompilationMessageData(
                        message: WTF.String(msg.message),
                        typeRaw: msg.typeRaw,
                        lineNum: msg.lineNum,
                        linePos: msg.linePos,
                        offset: msg.offset,
                        length: msg.length
                    )
                )
            }
            bridge.value.completeCompilationInfo(callbackID, out)
        }
    }

    @used
    func shaderModuleSetLabel(_ identifier: UInt64, label: WTF.String) { heap.shaderModules[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeShaderModule(_ identifier: UInt64) { heap.shaderModules.removeValue(forKey: identifier) }

    @used
    func computePipelineGetBindGroupLayout(_ pipelineIdentifier: UInt64, index: UInt32, bindGroupLayoutIdentifier: UInt64) -> Bool {
        guard let pipeline = heap.computePipelines[pipelineIdentifier] else { return false }
        heap.bindGroupLayouts[bindGroupLayoutIdentifier] = pipeline.getBindGroupLayout(index: index)
        return true
    }

    @used
    func computePipelineSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.computePipelines[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeComputePipeline(_ identifier: UInt64) { heap.computePipelines.removeValue(forKey: identifier) }

    @used
    func renderPipelineGetBindGroupLayout(_ pipelineIdentifier: UInt64, index: UInt32, bindGroupLayoutIdentifier: UInt64) -> Bool {
        guard let pipeline = heap.renderPipelines[pipelineIdentifier] else { return false }
        heap.bindGroupLayouts[bindGroupLayoutIdentifier] = pipeline.getBindGroupLayout(index: index)
        return true
    }

    @used
    func renderPipelineSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.renderPipelines[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeRenderPipeline(_ identifier: UInt64) { heap.renderPipelines.removeValue(forKey: identifier) }

    // MARK: - CommandEncoder / CommandBuffer

    @used
    func commandEncoderBeginRenderPass(
        _ encoderIdentifier: UInt64,
        input: WebKit.SwiftWebGPURenderPassInput,
        renderPassIdentifier: UInt64
    ) -> Bool {
        guard let encoder = heap.commandEncoders[encoderIdentifier] else { return false }
        let colorCount = input.colorAttachments.size()
        var colorDescs: [SwiftWebGPURenderPassColorAttachmentDesc] = []
        colorDescs.reserveCapacity(colorCount)
        for i in 0..<colorCount {
            let ca = input.colorAttachments[i]
            if !ca.present {
                colorDescs.append(
                    SwiftWebGPURenderPassColorAttachmentDesc(
                        present: false,
                        view: nil,
                        texture: nil,
                        hasDepthSlice: false,
                        depthSlice: 0,
                        resolveView: nil,
                        resolveTexture: nil,
                        clearR: 0,
                        clearG: 0,
                        clearB: 0,
                        clearA: 0,
                        loadOpRaw: 0,
                        storeOpRaw: 0
                    )
                )
                continue
            }
            var view: SwiftWebGPUTextureView?
            var tex: SwiftWebGPUTexture?
            if ca.viewIsTexture {
                guard let t = heap.textures[ca.viewIdentifier] else { return false }
                tex = t
            } else {
                guard let v = heap.textureViews[ca.viewIdentifier] else { return false }
                view = v
            }
            var resView: SwiftWebGPUTextureView?
            var resTex: SwiftWebGPUTexture?
            if ca.hasResolveTarget {
                if ca.resolveIsTexture {
                    guard let rt = heap.textures[ca.resolveIdentifier] else { return false }
                    resTex = rt
                } else {
                    guard let rv = heap.textureViews[ca.resolveIdentifier] else { return false }
                    resView = rv
                }
            }
            colorDescs.append(
                SwiftWebGPURenderPassColorAttachmentDesc(
                    present: true,
                    view: view,
                    texture: tex,
                    hasDepthSlice: ca.hasDepthSlice,
                    depthSlice: ca.depthSlice,
                    resolveView: resView,
                    resolveTexture: resTex,
                    clearR: ca.clearR,
                    clearG: ca.clearG,
                    clearB: ca.clearB,
                    clearA: ca.clearA,
                    loadOpRaw: ca.loadOpRaw,
                    storeOpRaw: ca.storeOpRaw
                )
            )
        }

        var dsDesc: SwiftWebGPURenderPassDepthStencilAttachmentDesc?
        if input.depthStencilAttachment.present {
            let ds = input.depthStencilAttachment
            var dsView: SwiftWebGPUTextureView?
            var dsTex: SwiftWebGPUTexture?
            if ds.viewIsTexture {
                guard let t = heap.textures[ds.viewIdentifier] else { return false }
                dsTex = t
            } else {
                guard let v = heap.textureViews[ds.viewIdentifier] else { return false }
                dsView = v
            }
            dsDesc = SwiftWebGPURenderPassDepthStencilAttachmentDesc(
                view: dsView,
                texture: dsTex,
                depthClearValue: ds.depthClearValue,
                hasDepthLoadOp: ds.hasDepthLoadOp,
                depthLoadOpRaw: ds.depthLoadOpRaw,
                hasDepthStoreOp: ds.hasDepthStoreOp,
                depthStoreOpRaw: ds.depthStoreOpRaw,
                depthReadOnly: ds.depthReadOnly,
                stencilClearValue: ds.stencilClearValue,
                hasStencilLoadOp: ds.hasStencilLoadOp,
                stencilLoadOpRaw: ds.stencilLoadOpRaw,
                hasStencilStoreOp: ds.hasStencilStoreOp,
                stencilStoreOpRaw: ds.stencilStoreOpRaw,
                stencilReadOnly: ds.stencilReadOnly
            )
        }

        var occlusionQS: SwiftWebGPUQuerySet?
        if input.hasOcclusionQuerySet {
            guard let qs = heap.querySets[input.occlusionQuerySetIdentifier] else { return false }
            occlusionQS = qs
        }
        var tsQS: SwiftWebGPUQuerySet?
        if input.hasTimestampWrites {
            guard let qs = heap.querySets[input.timestampQuerySetIdentifier] else { return false }
            tsQS = qs
        }

        heap.renderPassEncoders[renderPassIdentifier] = encoder.beginRenderPass(
            label: toSwiftString(input.label),
            colorAttachments: colorDescs,
            depthStencilAttachment: dsDesc,
            occlusionQuerySet: occlusionQS,
            timestampQuerySet: tsQS,
            hasBeginningIndex: input.hasBeginningTimestampIndex,
            beginningIndex: input.beginningTimestampIndex,
            hasEndIndex: input.hasEndTimestampIndex,
            endIndex: input.endTimestampIndex,
            maxDrawCount: input.maxDrawCount
        )
        return true
    }

    @used
    func commandEncoderBeginComputePass(
        _ encoderIdentifier: UInt64,
        label: WTF.String,
        hasTimestampWrites: Bool,
        timestampQuerySetIdentifier: UInt64,
        hasBeginIndex: Bool,
        beginIndex: UInt32,
        hasEndIndex: Bool,
        endIndex: UInt32,
        computePassIdentifier: UInt64
    ) -> Bool {
        guard let encoder = heap.commandEncoders[encoderIdentifier] else { return false }
        var tsQS: SwiftWebGPUQuerySet?
        if hasTimestampWrites {
            guard let qs = heap.querySets[timestampQuerySetIdentifier] else { return false }
            tsQS = qs
        }
        heap.computePassEncoders[computePassIdentifier] = encoder.beginComputePass(
            label: toSwiftString(label),
            timestampQuerySet: tsQS,
            hasBeginningIndex: hasBeginIndex,
            beginningIndex: beginIndex,
            hasEndIndex: hasEndIndex,
            endIndex: endIndex
        )
        return true
    }

    @used
    func commandEncoderBeginInvalidRenderPass(_ encoderIdentifier: UInt64, error: WTF.String, renderPassIdentifier: UInt64) -> Bool {
        guard let encoder = heap.commandEncoders[encoderIdentifier] else { return false }
        heap.renderPassEncoders[renderPassIdentifier] = encoder.beginInvalidRenderPass(toSwiftString(error))
        return true
    }

    @used
    func commandEncoderBeginInvalidComputePass(_ encoderIdentifier: UInt64, error: WTF.String, computePassIdentifier: UInt64) -> Bool {
        guard let encoder = heap.commandEncoders[encoderIdentifier] else { return false }
        heap.computePassEncoders[computePassIdentifier] = encoder.beginInvalidComputePass(toSwiftString(error))
        return true
    }

    @used
    func commandEncoderCopyBufferToBuffer(
        _ encoderIdentifier: UInt64,
        sourceIdentifier: UInt64,
        sourceOffset: UInt64,
        destinationIdentifier: UInt64,
        destinationOffset: UInt64,
        size: UInt64
    ) {
        guard let encoder = heap.commandEncoders[encoderIdentifier],
            let source = heap.buffers[sourceIdentifier],
            let destination = heap.buffers[destinationIdentifier]
        else { return }
        encoder.copyBufferToBuffer(
            source: source,
            sourceOffset: sourceOffset,
            destination: destination,
            destinationOffset: destinationOffset,
            size: size
        )
    }

    @used
    func commandEncoderCopyBufferToTexture(
        _ encoderIdentifier: UInt64,
        source: WebKit.SwiftWebGPUImageCopyBufferInput,
        destination: WebKit.SwiftWebGPUImageCopyTextureInput,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let encoder = heap.commandEncoders[encoderIdentifier],
            let srcBuffer = heap.buffers[source.bufferIdentifier],
            let dstTexture = heap.textures[destination.textureIdentifier]
        else { return }
        encoder.copyBufferToTexture(
            sourceBuffer: srcBuffer,
            sourceOffset: source.offset,
            hasBytesPerRow: source.hasBytesPerRow,
            bytesPerRow: source.bytesPerRow,
            hasRowsPerImage: source.hasRowsPerImage,
            rowsPerImage: source.rowsPerImage,
            destinationTexture: dstTexture,
            mipLevel: destination.mipLevel,
            originX: destination.originX,
            originY: destination.originY,
            originZ: destination.originZ,
            aspectRaw: destination.aspectRaw,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
    }

    @used
    func commandEncoderCopyTextureToBuffer(
        _ encoderIdentifier: UInt64,
        source: WebKit.SwiftWebGPUImageCopyTextureInput,
        destination: WebKit.SwiftWebGPUImageCopyBufferInput,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let encoder = heap.commandEncoders[encoderIdentifier],
            let srcTexture = heap.textures[source.textureIdentifier],
            let dstBuffer = heap.buffers[destination.bufferIdentifier]
        else { return }
        encoder.copyTextureToBuffer(
            sourceTexture: srcTexture,
            mipLevel: source.mipLevel,
            originX: source.originX,
            originY: source.originY,
            originZ: source.originZ,
            aspectRaw: source.aspectRaw,
            destinationBuffer: dstBuffer,
            destinationOffset: destination.offset,
            hasBytesPerRow: destination.hasBytesPerRow,
            bytesPerRow: destination.bytesPerRow,
            hasRowsPerImage: destination.hasRowsPerImage,
            rowsPerImage: destination.rowsPerImage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
    }

    @used
    func commandEncoderCopyTextureToTexture(
        _ encoderIdentifier: UInt64,
        source: WebKit.SwiftWebGPUImageCopyTextureInput,
        destination: WebKit.SwiftWebGPUImageCopyTextureInput,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32
    ) {
        guard let encoder = heap.commandEncoders[encoderIdentifier],
            let srcTexture = heap.textures[source.textureIdentifier],
            let dstTexture = heap.textures[destination.textureIdentifier]
        else { return }
        encoder.copyTextureToTexture(
            sourceTexture: srcTexture,
            sourceMipLevel: source.mipLevel,
            sourceOriginX: source.originX,
            sourceOriginY: source.originY,
            sourceOriginZ: source.originZ,
            destinationTexture: dstTexture,
            destinationMipLevel: destination.mipLevel,
            destinationOriginX: destination.originX,
            destinationOriginY: destination.originY,
            destinationOriginZ: destination.originZ,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers
        )
    }

    @used
    func commandEncoderClearBuffer(_ encoderIdentifier: UInt64, bufferIdentifier: UInt64, offset: UInt64, hasSize: Bool, size: UInt64) {
        guard let encoder = heap.commandEncoders[encoderIdentifier], let buffer = heap.buffers[bufferIdentifier] else { return }
        encoder.clearBuffer(buffer, offset: offset, hasSize: hasSize, size: size)
    }

    @used
    func commandEncoderPushDebugGroup(_ identifier: UInt64, label: WTF.String) {
        heap.commandEncoders[identifier]?.pushDebugGroup(toSwiftString(label))
    }

    @used
    func commandEncoderPopDebugGroup(_ identifier: UInt64) { heap.commandEncoders[identifier]?.popDebugGroup() }

    @used
    func commandEncoderInsertDebugMarker(_ identifier: UInt64, label: WTF.String) {
        heap.commandEncoders[identifier]?.insertDebugMarker(toSwiftString(label))
    }

    @used
    func commandEncoderWriteTimestamp(_ encoderIdentifier: UInt64, querySetIdentifier: UInt64, queryIndex: UInt32) {
        guard let encoder = heap.commandEncoders[encoderIdentifier], let qs = heap.querySets[querySetIdentifier] else { return }
        encoder.writeTimestamp(querySet: qs, queryIndex: queryIndex)
    }

    @used
    func commandEncoderResolveQuerySet(
        _ encoderIdentifier: UInt64,
        querySetIdentifier: UInt64,
        firstQuery: UInt32,
        queryCount: UInt32,
        destinationIdentifier: UInt64,
        destinationOffset: UInt64
    ) {
        guard let encoder = heap.commandEncoders[encoderIdentifier],
            let qs = heap.querySets[querySetIdentifier],
            let dst = heap.buffers[destinationIdentifier]
        else { return }
        encoder.resolveQuerySet(
            querySet: qs,
            firstQuery: firstQuery,
            queryCount: queryCount,
            destination: dst,
            destinationOffset: destinationOffset
        )
    }

    @used
    func commandEncoderFinish(_ encoderIdentifier: UInt64, label: WTF.String, commandBufferIdentifier: UInt64) -> Bool {
        guard let encoder = heap.commandEncoders[encoderIdentifier] else { return false }
        heap.commandBuffers[commandBufferIdentifier] = encoder.finish(label: toSwiftString(label))
        return true
    }

    @used
    func commandEncoderMakeInvalid(_ identifier: UInt64, error: WTF.String) {
        heap.commandEncoders[identifier]?.makeInvalid(toSwiftString(error))
    }

    @used
    func commandEncoderSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.commandEncoders[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeCommandEncoder(_ identifier: UInt64) { heap.commandEncoders.removeValue(forKey: identifier) }

    @used
    func commandBufferSetLabel(_ identifier: UInt64, label: WTF.String) { heap.commandBuffers[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeCommandBuffer(_ identifier: UInt64) { heap.commandBuffers.removeValue(forKey: identifier) }

    // MARK: - ComputePassEncoder

    @used
    func computePassSetPipeline(_ encoderIdentifier: UInt64, pipelineIdentifier: UInt64) {
        guard let encoder = heap.computePassEncoders[encoderIdentifier], let pipeline = heap.computePipelines[pipelineIdentifier] else {
            return
        }
        encoder.setPipeline(pipeline)
    }

    @used
    func computePassDispatch(_ identifier: UInt64, x: UInt32, y: UInt32, z: UInt32) {
        heap.computePassEncoders[identifier]?.dispatch(x: x, y: y, z: z)
    }

    @used
    func computePassDispatchIndirect(_ encoderIdentifier: UInt64, indirectBufferIdentifier: UInt64, indirectOffset: UInt64) {
        guard let encoder = heap.computePassEncoders[encoderIdentifier], let buf = heap.buffers[indirectBufferIdentifier] else { return }
        encoder.dispatchIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
    }

    @used
    func computePassEnd(_ identifier: UInt64) { heap.computePassEncoders[identifier]?.end() }

    @used
    func computePassSetBindGroup(
        _ encoderIdentifier: UInt64,
        index: UInt32,
        hasBindGroup: Bool,
        bindGroupIdentifier: UInt64,
        dynamicOffsets: WebKit.SwiftWebGPUUInt32Vector
    ) {
        guard let encoder = heap.computePassEncoders[encoderIdentifier] else { return }
        let bg: SwiftWebGPUBindGroup?
        if hasBindGroup {
            guard let found = heap.bindGroups[bindGroupIdentifier] else { return }
            bg = found
        } else {
            bg = nil
        }
        encoder.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: toSwiftUInt32Array(dynamicOffsets))
    }

    @used
    func computePassSetImmediates(_ identifier: UInt64, rangeOffset: UInt32, bytes: WebKit.SwiftWebGPUByteVector) {
        heap.computePassEncoders[identifier]?.setImmediates(rangeOffset: rangeOffset, bytes: toSwiftByteArray(bytes))
    }

    @used
    func computePassPushDebugGroup(_ identifier: UInt64, label: WTF.String) {
        heap.computePassEncoders[identifier]?.pushDebugGroup(toSwiftString(label))
    }

    @used
    func computePassPopDebugGroup(_ identifier: UInt64) { heap.computePassEncoders[identifier]?.popDebugGroup() }

    @used
    func computePassInsertDebugMarker(_ identifier: UInt64, label: WTF.String) {
        heap.computePassEncoders[identifier]?.insertDebugMarker(toSwiftString(label))
    }

    @used
    func computePassSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.computePassEncoders[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeComputePassEncoder(_ identifier: UInt64) { heap.computePassEncoders.removeValue(forKey: identifier) }

    // MARK: - RenderPassEncoder

    @used
    func renderPassSetPipeline(_ encoderIdentifier: UInt64, pipelineIdentifier: UInt64) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier], let pipeline = heap.renderPipelines[pipelineIdentifier] else {
            return
        }
        encoder.setPipeline(pipeline)
    }

    @used
    func renderPassSetIndexBuffer(
        _ encoderIdentifier: UInt64,
        bufferIdentifier: UInt64,
        formatRaw: UInt8,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64
    ) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier], let buf = heap.buffers[bufferIdentifier] else { return }
        encoder.setIndexBuffer(buf, formatRaw: formatRaw, offset: offset, hasSize: hasSize, size: size)
    }

    @used
    func renderPassSetVertexBuffer(
        _ encoderIdentifier: UInt64,
        slot: UInt32,
        hasBuffer: Bool,
        bufferIdentifier: UInt64,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64
    ) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier] else { return }
        let buf: SwiftWebGPUBuffer?
        if hasBuffer {
            guard let found = heap.buffers[bufferIdentifier] else { return }
            buf = found
        } else {
            buf = nil
        }
        encoder.setVertexBuffer(slot: slot, buffer: buf, offset: offset, hasSize: hasSize, size: size)
    }

    @used
    func renderPassDraw(_ identifier: UInt64, vertexCount: UInt32, instanceCount: UInt32, firstVertex: UInt32, firstInstance: UInt32) {
        heap.renderPassEncoders[identifier]?
            .draw(
                vertexCount: vertexCount,
                instanceCount: instanceCount,
                firstVertex: firstVertex,
                firstInstance: firstInstance
            )
    }

    @used
    func renderPassDrawIndexed(
        _ identifier: UInt64,
        indexCount: UInt32,
        instanceCount: UInt32,
        firstIndex: UInt32,
        baseVertex: Int32,
        firstInstance: UInt32
    ) {
        heap.renderPassEncoders[identifier]?
            .drawIndexed(
                indexCount: indexCount,
                instanceCount: instanceCount,
                firstIndex: firstIndex,
                baseVertex: baseVertex,
                firstInstance: firstInstance
            )
    }

    @used
    func renderPassDrawIndirect(_ encoderIdentifier: UInt64, indirectBufferIdentifier: UInt64, indirectOffset: UInt64) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier], let buf = heap.buffers[indirectBufferIdentifier] else { return }
        encoder.drawIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
    }

    @used
    func renderPassDrawIndexedIndirect(_ encoderIdentifier: UInt64, indirectBufferIdentifier: UInt64, indirectOffset: UInt64) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier], let buf = heap.buffers[indirectBufferIdentifier] else { return }
        encoder.drawIndexedIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
    }

    @used
    func renderPassSetBindGroup(
        _ encoderIdentifier: UInt64,
        index: UInt32,
        hasBindGroup: Bool,
        bindGroupIdentifier: UInt64,
        dynamicOffsets: WebKit.SwiftWebGPUUInt32Vector
    ) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier] else { return }
        let bg: SwiftWebGPUBindGroup?
        if hasBindGroup {
            guard let found = heap.bindGroups[bindGroupIdentifier] else { return }
            bg = found
        } else {
            bg = nil
        }
        encoder.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: toSwiftUInt32Array(dynamicOffsets))
    }

    @used
    func renderPassSetImmediates(_ identifier: UInt64, rangeOffset: UInt32, bytes: WebKit.SwiftWebGPUByteVector) {
        heap.renderPassEncoders[identifier]?.setImmediatesBytes(rangeOffset: rangeOffset, bytes: toSwiftByteArray(bytes))
    }

    @used
    func renderPassPushDebugGroup(_ identifier: UInt64, label: WTF.String) {
        heap.renderPassEncoders[identifier]?.pushDebugGroup(toSwiftString(label))
    }

    @used
    func renderPassPopDebugGroup(_ identifier: UInt64) { heap.renderPassEncoders[identifier]?.popDebugGroup() }

    @used
    func renderPassInsertDebugMarker(_ identifier: UInt64, label: WTF.String) {
        heap.renderPassEncoders[identifier]?.insertDebugMarker(toSwiftString(label))
    }

    @used
    func renderPassSetViewport(_ identifier: UInt64, x: Float, y: Float, width: Float, height: Float, minDepth: Float, maxDepth: Float) {
        heap.renderPassEncoders[identifier]?.setViewport(x: x, y: y, width: width, height: height, minDepth: minDepth, maxDepth: maxDepth)
    }

    @used
    func renderPassSetScissorRect(_ identifier: UInt64, x: UInt32, y: UInt32, width: UInt32, height: UInt32) {
        heap.renderPassEncoders[identifier]?.setScissorRect(x: x, y: y, width: width, height: height)
    }

    @used
    func renderPassSetBlendConstant(_ identifier: UInt64, r: Double, g: Double, b: Double, a: Double) {
        heap.renderPassEncoders[identifier]?.setBlendConstant(r: r, g: g, b: b, a: a)
    }

    @used
    func renderPassSetStencilReference(_ identifier: UInt64, reference: UInt32) {
        heap.renderPassEncoders[identifier]?.setStencilReference(reference)
    }

    @used
    func renderPassBeginOcclusionQuery(_ identifier: UInt64, queryIndex: UInt32) {
        heap.renderPassEncoders[identifier]?.beginOcclusionQuery(queryIndex)
    }

    @used
    func renderPassEndOcclusionQuery(_ identifier: UInt64) {
        heap.renderPassEncoders[identifier]?.endOcclusionQuery()
    }

    @used
    func renderPassExecuteBundles(_ encoderIdentifier: UInt64, bundleIdentifiers: WebKit.SwiftWebGPUUInt64Vector) {
        guard let encoder = heap.renderPassEncoders[encoderIdentifier] else { return }
        let ids = toSwiftUInt64Array(bundleIdentifiers)
        var bundles: [SwiftWebGPURenderBundle] = []
        bundles.reserveCapacity(ids.count)
        for id in ids {
            guard let b = heap.renderBundles[id] else { return }
            bundles.append(b)
        }
        encoder.executeBundles(bundles)
    }

    @used
    func renderPassEnd(_ identifier: UInt64) { heap.renderPassEncoders[identifier]?.end() }

    @used
    func renderPassMakeInvalid(_ identifier: UInt64, error: WTF.String) {
        heap.renderPassEncoders[identifier]?.makeInvalid(toSwiftString(error))
    }

    @used
    func renderPassSetLabel(_ identifier: UInt64, label: WTF.String) { heap.renderPassEncoders[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeRenderPassEncoder(_ identifier: UInt64) { heap.renderPassEncoders.removeValue(forKey: identifier) }

    // MARK: - RenderBundleEncoder / RenderBundle

    @used
    func renderBundleEncoderSetPipeline(_ encoderIdentifier: UInt64, pipelineIdentifier: UInt64) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier], let pipeline = heap.renderPipelines[pipelineIdentifier] else {
            return
        }
        encoder.setPipeline(pipeline)
    }

    @used
    func renderBundleEncoderSetIndexBuffer(
        _ encoderIdentifier: UInt64,
        bufferIdentifier: UInt64,
        formatRaw: UInt8,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64
    ) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier], let buf = heap.buffers[bufferIdentifier] else { return }
        encoder.setIndexBuffer(buf, formatRaw: formatRaw, offset: offset, hasSize: hasSize, size: size)
    }

    @used
    func renderBundleEncoderSetVertexBuffer(
        _ encoderIdentifier: UInt64,
        slot: UInt32,
        hasBuffer: Bool,
        bufferIdentifier: UInt64,
        offset: UInt64,
        hasSize: Bool,
        size: UInt64
    ) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier] else { return }
        let buf: SwiftWebGPUBuffer?
        if hasBuffer {
            guard let found = heap.buffers[bufferIdentifier] else { return }
            buf = found
        } else {
            buf = nil
        }
        encoder.setVertexBuffer(slot: slot, buffer: buf, offset: offset, hasSize: hasSize, size: size)
    }

    @used
    func renderBundleEncoderDraw(
        _ identifier: UInt64,
        vertexCount: UInt32,
        instanceCount: UInt32,
        firstVertex: UInt32,
        firstInstance: UInt32
    ) {
        heap.renderBundleEncoders[identifier]?
            .draw(
                vertexCount: vertexCount,
                instanceCount: instanceCount,
                firstVertex: firstVertex,
                firstInstance: firstInstance
            )
    }

    @used
    func renderBundleEncoderDrawIndexed(
        _ identifier: UInt64,
        indexCount: UInt32,
        instanceCount: UInt32,
        firstIndex: UInt32,
        baseVertex: Int32,
        firstInstance: UInt32
    ) {
        heap.renderBundleEncoders[identifier]?
            .drawIndexed(
                indexCount: indexCount,
                instanceCount: instanceCount,
                firstIndex: firstIndex,
                baseVertex: baseVertex,
                firstInstance: firstInstance
            )
    }

    @used
    func renderBundleEncoderDrawIndirect(_ encoderIdentifier: UInt64, indirectBufferIdentifier: UInt64, indirectOffset: UInt64) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier], let buf = heap.buffers[indirectBufferIdentifier] else { return }
        encoder.drawIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
    }

    @used
    func renderBundleEncoderDrawIndexedIndirect(_ encoderIdentifier: UInt64, indirectBufferIdentifier: UInt64, indirectOffset: UInt64) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier], let buf = heap.buffers[indirectBufferIdentifier] else { return }
        encoder.drawIndexedIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
    }

    @used
    func renderBundleEncoderSetBindGroup(
        _ encoderIdentifier: UInt64,
        index: UInt32,
        hasBindGroup: Bool,
        bindGroupIdentifier: UInt64,
        dynamicOffsets: WebKit.SwiftWebGPUUInt32Vector
    ) {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier] else { return }
        let bg: SwiftWebGPUBindGroup?
        if hasBindGroup {
            guard let found = heap.bindGroups[bindGroupIdentifier] else { return }
            bg = found
        } else {
            bg = nil
        }
        encoder.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: toSwiftUInt32Array(dynamicOffsets))
    }

    @used
    func renderBundleEncoderSetImmediates(_ identifier: UInt64, rangeOffset: UInt32, bytes: WebKit.SwiftWebGPUByteVector) {
        heap.renderBundleEncoders[identifier]?.setImmediates(rangeOffset: rangeOffset, bytes: toSwiftByteArray(bytes))
    }

    @used
    func renderBundleEncoderPushDebugGroup(_ identifier: UInt64, label: WTF.String) {
        heap.renderBundleEncoders[identifier]?.pushDebugGroup(toSwiftString(label))
    }

    @used
    func renderBundleEncoderPopDebugGroup(_ identifier: UInt64) { heap.renderBundleEncoders[identifier]?.popDebugGroup() }

    @used
    func renderBundleEncoderInsertDebugMarker(_ identifier: UInt64, label: WTF.String) {
        heap.renderBundleEncoders[identifier]?.insertDebugMarker(toSwiftString(label))
    }

    @used
    func renderBundleEncoderFinish(_ encoderIdentifier: UInt64, label: WTF.String, renderBundleIdentifier: UInt64) -> Bool {
        guard let encoder = heap.renderBundleEncoders[encoderIdentifier] else { return false }
        heap.renderBundles[renderBundleIdentifier] = encoder.finish(label: toSwiftString(label))
        return true
    }

    @used
    func renderBundleEncoderMakeInvalid(_ identifier: UInt64, error: WTF.String) {
        heap.renderBundleEncoders[identifier]?.makeInvalid(toSwiftString(error))
    }

    @used
    func renderBundleEncoderSetLabel(_ identifier: UInt64, label: WTF.String) {
        heap.renderBundleEncoders[identifier]?.setLabel(toSwiftString(label))
    }

    @used
    func removeRenderBundleEncoder(_ identifier: UInt64) { heap.renderBundleEncoders.removeValue(forKey: identifier) }

    @used
    func renderBundleSetLabel(_ identifier: UInt64, label: WTF.String) { heap.renderBundles[identifier]?.setLabel(toSwiftString(label)) }

    @used
    func removeRenderBundle(_ identifier: UInt64) { heap.renderBundles.removeValue(forKey: identifier) }

    // MARK: - PresentationContext

    @used
    func presentationContextConfigure(
        _ identifier: UInt64,
        deviceIdentifier: UInt64,
        formatRaw: UInt8,
        usageRaw: UInt8,
        width: UInt32,
        height: UInt32,
        reportValidationErrors: Bool
    ) -> Bool {
        guard let ctx = heap.presentationContexts[identifier], let device = heap.devices[deviceIdentifier] else { return false }
        ctx.configure(
            device: device,
            formatRaw: formatRaw,
            usageRaw: usageRaw,
            width: width,
            height: height,
            reportValidationErrors: reportValidationErrors
        )
        return true
    }

    @used
    func presentationContextUnconfigure(_ identifier: UInt64) {
        heap.presentationContexts[identifier]?.unconfigure()
    }

    @used
    func presentationContextGetCurrentTexture(_ identifier: UInt64, textureIdentifier: UInt64, frameIndex: UInt32) -> Bool {
        guard let ctx = heap.presentationContexts[identifier], let tex = ctx.getCurrentTexture(frameIndex: frameIndex) else { return false }
        heap.textures[textureIdentifier] = tex
        return true
    }

    @used
    func presentationContextPresent(_ identifier: UInt64, frameIndex: UInt32) {
        heap.presentationContexts[identifier]?.present(frameIndex: frameIndex)
    }

    @used
    func presentationContextWaitForSubmittedWork(_ identifier: UInt64, callbackID: UInt64) {
        let bridge = bridgeBox
        guard let ctx = heap.presentationContexts[identifier] else {
            bridge.value.completeWaitForSubmittedWork(callbackID)
            return
        }
        ctx.waitForSubmittedWork {
            bridge.value.completeWaitForSubmittedWork(callbackID)
        }
    }

    @used
    func presentationContextLastFrameGPUCostSeconds(_ identifier: UInt64) -> Double {
        heap.presentationContexts[identifier]?.lastFrameGPUCostSeconds() ?? 0
    }

    @used
    func presentationContextLastFramePresentStallSeconds(_ identifier: UInt64) -> Double {
        heap.presentationContexts[identifier]?.lastFramePresentStallSeconds() ?? 0
    }

    #if HAVE_IOSURFACE
    @used
    func presentationContextBeginUpdatingIOSurfaces(_ identifier: UInt64, capacity: UInt32) {
        heap.presentationContexts[identifier]?.beginUpdatingIOSurfaces(capacity: Int(capacity))
    }

    @used
    func presentationContextAppendIOSurface(_ identifier: UInt64, ioSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle) {
        guard let surface = copyIOSurface(ioSurfaceHandle) else { return }
        heap.presentationContexts[identifier]?.appendIOSurface(surface)
    }

    @used
    func presentationContextFinishUpdatingIOSurfaces(_ identifier: UInt64) {
        heap.presentationContexts[identifier]?.finishUpdatingIOSurfaces()
    }

    @used
    func presentationContextReplaceIOSurface(_ identifier: UInt64, index: UInt32, ioSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle) {
        guard let surface = copyIOSurface(ioSurfaceHandle) else { return }
        heap.presentationContexts[identifier]?.replaceIOSurface(at: index, surface: surface)
    }

    @used
    func presentationContextCopyRenderBuffer(
        _ identifier: UInt64,
        bufferIndex: UInt32,
        destinationHandle: WebKit.SwiftWebGPUIOSurfaceHandle
    ) -> Bool {
        guard let surface = copyIOSurface(destinationHandle) else { return false }
        return heap.presentationContexts[identifier]?.copyRenderBuffer(bufferIndex: bufferIndex, destination: surface) ?? false
    }
    #endif

    @used
    func hasDevice(_ identifier: UInt64) -> Bool {
        heap.devices[identifier] != nil
    }

    @used
    func removePresentationContext(_ identifier: UInt64) {
        heap.presentationContexts[identifier]?.unconfigure()
        heap.presentationContexts.removeValue(forKey: identifier)
    }

    // MARK: - XR

    @used
    func xrBindingCreateProjectionLayer(
        _ bindingIdentifier: UInt64,
        colorFormatRaw: UInt8,
        hasDepthStencilFormat: Bool,
        depthStencilFormatRaw: UInt8,
        usageRaw: UInt8,
        projectionLayerIdentifier: UInt64
    ) -> Bool {
        guard let binding = heap.xrBindings[bindingIdentifier],
            let layer = binding.createProjectionLayer(
                colorFormatRaw: colorFormatRaw,
                hasDepthStencilFormat: hasDepthStencilFormat,
                depthStencilFormatRaw: depthStencilFormatRaw,
                usageRaw: usageRaw
            )
        else { return false }
        heap.xrProjectionLayers[projectionLayerIdentifier] = layer
        return true
    }

    @used
    func xrBindingGetViewSubImage(_ bindingIdentifier: UInt64, projectionLayerIdentifier: UInt64, subImageIdentifier: UInt64) -> Bool {
        guard let binding = heap.xrBindings[bindingIdentifier], let layer = heap.xrProjectionLayers[projectionLayerIdentifier] else {
            return false
        }
        heap.xrSubImages[subImageIdentifier] = binding.getViewSubImage(layer)
        return true
    }

    @used
    func removeXRBinding(_ identifier: UInt64) { heap.xrBindings.removeValue(forKey: identifier) }

    #if HAVE_IOSURFACE
    @used
    func xrProjectionLayerStartFrame(
        _ layerIdentifier: UInt64,
        colorSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle?,
        depthSurfaceHandle: WebKit.SwiftWebGPUIOSurfaceHandle?
    ) {
        heap.xrProjectionLayers[layerIdentifier]?
            .startFrame(
                colorSurface: copyIOSurface(colorSurfaceHandle),
                depthSurface: copyIOSurface(depthSurfaceHandle)
            )
    }
    #endif

    @used
    func xrProjectionLayerEndFrame(_ identifier: UInt64) { heap.xrProjectionLayers[identifier]?.endFrame() }

    @used
    func xrProjectionLayerDestroy(_ identifier: UInt64) { heap.xrProjectionLayers[identifier]?.destroy() }

    @used
    func removeXRProjectionLayer(_ identifier: UInt64) { heap.xrProjectionLayers.removeValue(forKey: identifier) }

    @used
    func xrSubImageGetColorTexture(_ subImageIdentifier: UInt64, textureIdentifier: UInt64) -> Bool {
        guard let subImage = heap.xrSubImages[subImageIdentifier], let tex = subImage.colorTexture() else { return false }
        heap.textures[textureIdentifier] = tex
        return true
    }

    @used
    func xrSubImageGetDepthTexture(_ subImageIdentifier: UInt64, textureIdentifier: UInt64) -> Bool {
        guard let subImage = heap.xrSubImages[subImageIdentifier], let tex = subImage.depthStencilTexture() else { return false }
        heap.textures[textureIdentifier] = tex
        return true
    }

    @used
    func removeXRSubImage(_ identifier: UInt64) { heap.xrSubImages.removeValue(forKey: identifier) }

    @used
    func removeXRView(_ identifier: UInt64) { heap.xrViews.removeValue(forKey: identifier) }
}

#endif // ENABLE_GPU_PROCESS && ENABLE_WEBGPU && ENABLE_WEBGPU_SWIFT
