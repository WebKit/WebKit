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
internal import QuartzCore
internal import Synchronization

// MARK: - SwiftBufferMemoryTracker

internal final class SwiftBufferMemoryTracker: Sendable {
    private let allocatedLock = Mutex<UInt64>(0)

    func tryAllocate(_ size: UInt64, limit: UInt64) -> Bool {
        allocatedLock.withLock { current in
            let (next, overflow) = current.addingReportingOverflow(size)
            if overflow || next > limit {
                return false
            }
            current = next
            return true
        }
    }

    func didAllocate(_ size: UInt64) {
        guard size > 0 else { return }
        allocatedLock.withLock { current in
            let (next, overflow) = current.addingReportingOverflow(size)
            current = overflow ? UInt64.max : next
        }
    }

    func didFree(_ size: UInt64) {
        guard size > 0 else { return }
        allocatedLock.withLock { current in
            current = current >= size ? (current - size) : 0
        }
    }
}

// MARK: - SwiftWebGPUInstance

public final class SwiftWebGPUInstance: Sendable {
    public typealias WorkItem = @Sendable () -> Void
    public typealias ScheduleWorkBlock = @Sendable (@escaping WorkItem) -> Void

    private let scheduleWorkBlock: ScheduleWorkBlock?
    private let pendingGroup = DispatchGroup()
    private let inFlightLock = Mutex<[SendableMetalRef<any MTLCommandBuffer>]>([])
    let bufferMemoryTracker = SwiftBufferMemoryTracker()
    private let labelLock = Mutex<String>("")
    public let isValid: Bool

    public init(scheduleWork: (@Sendable (@escaping WorkItem) -> Void)?) {
        self.scheduleWorkBlock = scheduleWork
        self.isValid = true
    }

    public static func createInvalid() -> SwiftWebGPUInstance {
        SwiftWebGPUInstance(invalid: true)
    }

    private init(invalid: Bool) {
        self.scheduleWorkBlock = nil
        self.isValid = !invalid
    }

    public func setLabel(_ label: String) {
        labelLock.withLock { $0 = label }
    }

    public func scheduleWork(_ item: @escaping WorkItem) {
        if let scheduleWorkBlock {
            scheduleWorkBlock {
                item()
            }
            return
        }
        item()
    }

    func enterPendingAsyncWork() {
        pendingGroup.enter()
    }

    func leavePendingAsyncWork() {
        pendingGroup.leave()
    }

    func retainInFlightCommandBuffer(_ cb: any MTLCommandBuffer) {
        let ref = SendableMetalRef(value: cb)
        inFlightLock.withLock { list in
            list.append(ref)
        }
    }

    func releaseInFlightCommandBuffer(_ cb: any MTLCommandBuffer) {
        let targetID = ObjectIdentifier(cb as AnyObject)
        inFlightLock.withLock { list in
            list.removeAll { ObjectIdentifier($0.value as AnyObject) == targetID }
        }
    }

    public func dispatchEvents(timeoutSeconds: Double) -> UInt8 {
        SwiftDispatchEventsResult.notNeeded.rawValue
    }

    public func destroy() {
        // Wait for all pending async compiles and in-flight GPU command buffers to finish scheduling their work.
        pendingGroup.wait()
        let buffers = inFlightLock.withLock { list -> [SendableMetalRef<any MTLCommandBuffer>] in
            let copy = list
            list.removeAll()
            return copy
        }
        for ref in buffers
        where ref.value.status.rawValue >= MTLCommandBufferStatus.committed.rawValue
            && ref.value.status.rawValue < MTLCommandBufferStatus.completed.rawValue
        {
            ref.value.waitUntilCompleted()
        }
        pendingGroup.wait()
    }

    private static func discoverDevices() -> [any MTLDevice] {
        #if WTF_PLATFORM_MAC
        let devices = MTLCopyAllDevices()
        if !devices.isEmpty {
            return devices
        }
        #endif
        if let defaultDevice = MTLCreateSystemDefaultDevice() {
            return [defaultDevice]
        }
        return []
    }

    #if WTF_PLATFORM_MAC
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally checks MTLDevice.isLowPower for macOS power preference")
    private static func selectPreferredDevice(
        from devices: [any MTLDevice],
        hasPowerPreference: Bool,
        powerPreference: SwiftPowerPreference
    ) -> (any MTLDevice)? {
        guard !devices.isEmpty else { return nil }
        if hasPowerPreference {
            switch powerPreference {
            case .lowPower:
                if let lowPower = devices.first(where: { $0.isLowPower }) {
                    return lowPower
                }
            case .highPerformance:
                if let highPerf = devices.first(where: { !$0.isLowPower }) {
                    return highPerf
                }
            }
        }
        return devices.first
    }
    #else
    private static func selectPreferredDevice(
        from devices: [any MTLDevice],
        hasPowerPreference: Bool,
        powerPreference: SwiftPowerPreference
    ) -> (any MTLDevice)? {
        _ = (hasPowerPreference, powerPreference)
        return devices.first
    }
    #endif

    public func requestAdapter(
        hasPowerPreference: Bool,
        powerPreferenceRaw: UInt8,
        forceFallbackAdapter: Bool,
        xrCompatible: Bool,
        completion: @escaping @Sendable (SwiftWebGPUAdapter?) -> Void
    ) {
        guard isValid else {
            scheduleWork { completion(nil) }
            return
        }
        let devices = Self.discoverDevices()
        let pref = SwiftPowerPreference(rawValue: powerPreferenceRaw) ?? .lowPower
        let selected = Self.selectPreferredDevice(from: devices, hasPowerPreference: hasPowerPreference, powerPreference: pref)
        let adapter: SwiftWebGPUAdapter?
        if let mtlDevice = selected, !forceFallbackAdapter {
            let caps = SwiftHardwareCapabilities.query(for: mtlDevice)
            adapter = SwiftWebGPUAdapter(device: mtlDevice, instance: self, capabilities: caps, xrCompatible: xrCompatible)
        } else {
            adapter = nil
        }
        scheduleWork {
            completion(adapter)
        }
    }

    public func createPresentationContext() -> SwiftWebGPUPresentationContext {
        SwiftWebGPUPresentationContext(instance: self)
    }

    func createCoreAnimationPresentationContext(layer: CAMetalLayer?) -> SwiftWebGPUPresentationContext {
        SwiftWebGPUPresentationContext(instance: self, layer: layer)
    }
}

// MARK: - SwiftWebGPUAdapter

public final class SwiftWebGPUAdapter: Sendable {
    let mtlDevice: any MTLDevice
    private let instanceBox: Mutex<SwiftWeakBox<SwiftWebGPUInstance>>
    let capabilities: SwiftHardwareCapabilities
    public let isXRCompatible: Bool
    public let isValid: Bool
    private let labelLock = Mutex<String>("")

    var instanceRef: SwiftWebGPUInstance? { instanceBox.withLock { $0.value } }

    init(device: any MTLDevice, instance: SwiftWebGPUInstance, capabilities: SwiftHardwareCapabilities, xrCompatible: Bool) {
        self.mtlDevice = device
        self.instanceBox = Mutex(SwiftWeakBox(value: instance))
        self.capabilities = capabilities
        self.isXRCompatible = xrCompatible
        self.isValid = true
    }

    public func instance() -> SwiftWebGPUInstance? {
        instanceRef
    }

    public func featureRawValues() -> [UInt8] {
        capabilities.features.map(\.rawValue)
    }

    public func limits() -> SwiftLimitsValues {
        capabilities.limits
    }

    public func info() -> SwiftWebGPUAdapterInfo {
        let minSG: UInt32
        let maxSG: UInt32
        if capabilities.appleGPUFamily >= 7 {
            minSG = 4
            maxSG = 32
        } else {
            minSG = 4
            maxSG = 32
        }
        return SwiftWebGPUAdapterInfo(
            name: mtlDevice.name,
            isFallbackAdapter: false,
            subgroupMinSize: minSG,
            subgroupMaxSize: maxSG,
            hasUnifiedMemory: mtlDevice.hasUnifiedMemory
        )
    }

    public func setLabel(_ label: String) {
        labelLock.withLock { $0 = label }
    }

    public func requestDevice(
        label: String,
        requiredFeatureRaws: [UInt8],
        requiredLimits: SwiftLimitsValues?,
        completion: @escaping @Sendable (SwiftWebGPUDevice?, String?) -> Void
    ) {
        guard let instance = instanceRef, isValid else {
            completion(nil, "Adapter is invalid")
            return
        }

        var enabledFeatures: [SwiftFeatureName] = []
        enabledFeatures.reserveCapacity(requiredFeatureRaws.count)
        for raw in requiredFeatureRaws {
            guard let feature = SwiftFeatureName(rawValue: raw), capabilities.featureSet.contains(feature) else {
                instance.scheduleWork {
                    completion(nil, "Requested feature is not supported by adapter")
                }
                return
            }
            enabledFeatures.append(feature)
        }

        let effectiveLimits: SwiftLimitsValues
        if let requiredLimits {
            let (merged, err) = SwiftHardwareCapabilities.validateAndMergeLimits(
                requested: requiredLimits,
                supported: capabilities.limits
            )
            guard let merged else {
                let errMsg = err ?? "Requested limits exceed adapter capabilities"
                instance.scheduleWork {
                    completion(nil, errMsg)
                }
                return
            }
            effectiveLimits = merged
        } else {
            effectiveLimits = SwiftLimitsValues()
        }

        guard let commandQueue = mtlDevice.makeCommandQueue() else {
            instance.scheduleWork {
                completion(nil, "Failed to create Metal command queue")
            }
            return
        }

        let device = SwiftWebGPUDevice(
            mtlDevice: mtlDevice,
            commandQueue: commandQueue,
            adapter: self,
            instance: instance,
            capabilities: capabilities,
            enabledFeatures: enabledFeatures,
            limits: effectiveLimits,
            label: label
        )
        instance.scheduleWork {
            completion(device, nil)
        }
    }
}
