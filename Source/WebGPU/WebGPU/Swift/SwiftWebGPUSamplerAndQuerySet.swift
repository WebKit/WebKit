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

// MARK: - SwiftWebGPUSampler

private struct SamplerCacheKey: Hashable, Sendable {
    let deviceID: ObjectIdentifier
    let addressModeU: UInt8
    let addressModeV: UInt8
    let addressModeW: UInt8
    let magFilter: UInt8
    let minFilter: UInt8
    let mipmapFilter: UInt8
    let lodMinClampBits: UInt32
    let lodMaxClampBits: UInt32
    let compareRaw: UInt8 // 255 = nil
    let maxAnisotropy: UInt16
}

private final class SamplerCachePool: Sendable {
    struct Entry: Sendable {
        let sampler: any MTLSamplerState
        var refCount: Int
    }
    let lock = Mutex<[SamplerCacheKey: Entry]>([:])
}

private let swiftSamplerPool = SamplerCachePool()

public final class SwiftWebGPUSampler {
    weak var deviceRef: SwiftWebGPUDevice?
    let mtlSamplerState: (any MTLSamplerState)?
    let isComparison: Bool
    let isFiltering: Bool
    private let cacheKey: SamplerCacheKey?
    public let isValid: Bool
    private var labelStorage: String = ""

    private init(
        device: SwiftWebGPUDevice,
        mtlSamplerState: (any MTLSamplerState)?,
        isComparison: Bool,
        isFiltering: Bool,
        cacheKey: SamplerCacheKey?,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.mtlSamplerState = mtlSamplerState
        self.isComparison = isComparison
        self.isFiltering = isFiltering
        self.cacheKey = cacheKey
        self.isValid = isValid
    }

    deinit {
        if let key = cacheKey {
            swiftSamplerPool.lock.withLock { pool in
                if var entry = pool[key] {
                    entry.refCount -= 1
                    if entry.refCount <= 0 {
                        pool.removeValue(forKey: key)
                    } else {
                        pool[key] = entry
                    }
                }
            }
        }
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUSampler {
        SwiftWebGPUSampler(device: device, mtlSamplerState: nil, isComparison: false, isFiltering: false, cacheKey: nil, isValid: false)
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        addressModeU: SwiftAddressMode,
        addressModeV: SwiftAddressMode,
        addressModeW: SwiftAddressMode,
        magFilter: SwiftFilterMode,
        minFilter: SwiftFilterMode,
        mipmapFilter: SwiftMipmapFilterMode,
        lodMinClamp: Float,
        lodMaxClamp: Float,
        compare: SwiftCompareFunction?,
        maxAnisotropy: UInt16
    ) -> SwiftWebGPUSampler {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if lodMinClamp.isNaN || lodMaxClamp.isNaN || lodMinClamp < 0 || lodMaxClamp < lodMinClamp {
            device.generateValidationError("GPUSamplerDescriptor: invalid LOD clamp range")
            return createInvalid(device: device)
        }
        if maxAnisotropy < 1 {
            device.generateValidationError("GPUSamplerDescriptor: maxAnisotropy must be >= 1")
            return createInvalid(device: device)
        }
        if maxAnisotropy > 1 && (magFilter != .linear || minFilter != .linear || mipmapFilter != .linear) {
            device.generateValidationError("GPUSamplerDescriptor: maxAnisotropy > 1 requires linear filtering")
            return createInvalid(device: device)
        }

        let clampedAnisotropy = min(maxAnisotropy, 16)
        let key = SamplerCacheKey(
            deviceID: ObjectIdentifier(device.mtlDevice as AnyObject),
            addressModeU: addressModeU.rawValue,
            addressModeV: addressModeV.rawValue,
            addressModeW: addressModeW.rawValue,
            magFilter: magFilter.rawValue,
            minFilter: minFilter.rawValue,
            mipmapFilter: mipmapFilter.rawValue,
            lodMinClampBits: lodMinClamp.bitPattern,
            lodMaxClampBits: lodMaxClamp.bitPattern,
            compareRaw: compare?.rawValue ?? 255,
            maxAnisotropy: clampedAnisotropy
        )

        let cached: (any MTLSamplerState)? = swiftSamplerPool.lock.withLock { pool in
            if var entry = pool[key] {
                entry.refCount += 1
                pool[key] = entry
                return entry.sampler
            }
            return nil
        }

        let samplerState: (any MTLSamplerState)
        if let cached {
            samplerState = cached
        } else {
            let desc = MTLSamplerDescriptor()
            desc.sAddressMode = SwiftWebGPUMetal.addressMode(addressModeU)
            desc.tAddressMode = SwiftWebGPUMetal.addressMode(addressModeV)
            desc.rAddressMode = SwiftWebGPUMetal.addressMode(addressModeW)
            desc.magFilter = SwiftWebGPUMetal.filterMode(magFilter)
            desc.minFilter = SwiftWebGPUMetal.filterMode(minFilter)
            desc.mipFilter = SwiftWebGPUMetal.mipFilterMode(mipmapFilter)
            desc.lodMinClamp = lodMinClamp
            desc.lodMaxClamp = lodMaxClamp
            desc.maxAnisotropy = Int(clampedAnisotropy)
            desc.supportArgumentBuffers = true
            if let compare {
                desc.compareFunction = SwiftWebGPUMetal.compareFunction(compare)
            }
            if !label.isEmpty {
                desc.label = label
            }
            guard let created = device.mtlDevice.makeSamplerState(descriptor: desc) else {
                device.generateOutOfMemoryError("GPUSampler: failed to create Metal sampler state")
                return createInvalid(device: device)
            }
            samplerState = created
            swiftSamplerPool.lock.withLock { pool in
                if var existing = pool[key] {
                    existing.refCount += 1
                    pool[key] = existing
                } else {
                    pool[key] = SamplerCachePool.Entry(sampler: created, refCount: 1)
                }
            }
        }

        let isFiltering = (magFilter == .linear || minFilter == .linear || mipmapFilter == .linear)
        return SwiftWebGPUSampler(
            device: device,
            mtlSamplerState: samplerState,
            isComparison: compare != nil,
            isFiltering: isFiltering,
            cacheKey: key,
            isValid: true
        )
    }

    public func setLabel(_ label: String) {
        labelStorage = label
    }
}

// MARK: - SwiftWebGPUQuerySet

public final class SwiftWebGPUQuerySet {
    struct MutableState: Sendable {
        var destroyed: Bool = false
        var visibilityBuffer: SendableMetalRef<any MTLBuffer>?
        var counterSampleBuffer: SendableMetalRef<any MTLCounterSampleBuffer>?
        var writtenSlots: [Bool]
        var label: String = ""
    }

    weak var deviceRef: SwiftWebGPUDevice?
    let queryType: SwiftQueryType?
    public let count: UInt32
    public let isValid: Bool
    private let lock: Mutex<MutableState>

    private init(
        device: SwiftWebGPUDevice,
        queryType: SwiftQueryType?,
        count: UInt32,
        visibilityBuffer: (any MTLBuffer)?,
        counterSampleBuffer: (any MTLCounterSampleBuffer)?,
        label: String,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.queryType = queryType
        self.count = count
        self.isValid = isValid
        self.lock = Mutex(
            MutableState(
                destroyed: false,
                visibilityBuffer: visibilityBuffer.map(SendableMetalRef.init),
                counterSampleBuffer: counterSampleBuffer.map(SendableMetalRef.init),
                writtenSlots: [Bool](repeating: false, count: Int(count)),
                label: label
            )
        )
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUQuerySet {
        SwiftWebGPUQuerySet(
            device: device,
            queryType: nil,
            count: 0,
            visibilityBuffer: nil,
            counterSampleBuffer: nil,
            label: "",
            isValid: false
        )
    }

    static func create(device: SwiftWebGPUDevice, label: String, type: SwiftQueryType, count: UInt32) -> SwiftWebGPUQuerySet {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if count > 4096 {
            device.generateValidationError("GPUQuerySetDescriptor: count exceeds maximum (4096)")
            return createInvalid(device: device)
        }
        switch type {
        case .occlusion:
            let byteLen = max(Int(count) * MemoryLayout<UInt64>.stride, 8)
            guard let buf = device.makeBufferSafe(length: byteLen, options: .storageModePrivate) else {
                device.generateOutOfMemoryError("GPUQuerySet: failed to allocate visibility buffer")
                return createInvalid(device: device)
            }
            if !label.isEmpty { buf.label = label }
            return SwiftWebGPUQuerySet(
                device: device,
                queryType: .occlusion,
                count: count,
                visibilityBuffer: buf,
                counterSampleBuffer: nil,
                label: label,
                isValid: true
            )
        case .timestamp:
            guard device.hasFeature(.timestampQuery), let counterSet = device.capabilities.timestampCounterSet else {
                device.generateValidationError("GPUQuerySetDescriptor: timestamp-query feature not enabled")
                return createInvalid(device: device)
            }
            if count == 0 {
                return SwiftWebGPUQuerySet(
                    device: device,
                    queryType: .timestamp,
                    count: 0,
                    visibilityBuffer: nil,
                    counterSampleBuffer: nil,
                    label: label,
                    isValid: true
                )
            }
            let desc = MTLCounterSampleBufferDescriptor()
            desc.counterSet = counterSet
            desc.sampleCount = Int(count)
            desc.storageMode = .shared
            if !label.isEmpty { desc.label = label }
            guard let sampleBuf = try? device.mtlDevice.makeCounterSampleBuffer(descriptor: desc) else {
                device.generateOutOfMemoryError("GPUQuerySet: failed to allocate counter sample buffer")
                return createInvalid(device: device)
            }
            return SwiftWebGPUQuerySet(
                device: device,
                queryType: .timestamp,
                count: count,
                visibilityBuffer: nil,
                counterSampleBuffer: sampleBuf,
                label: label,
                isValid: true
            )
        }
    }

    var visibilityBuffer: (any MTLBuffer)? {
        lock.withLock { $0.destroyed ? nil : $0.visibilityBuffer }?.value
    }

    var counterSampleBuffer: (any MTLCounterSampleBuffer)? {
        lock.withLock { $0.destroyed ? nil : $0.counterSampleBuffer }?.value
    }

    var isDestroyed: Bool {
        lock.withLock { $0.destroyed }
    }

    func markSlotWritten(_ index: UInt32) {
        lock.withLock { state in
            if Int(index) < state.writtenSlots.count {
                state.writtenSlots[Int(index)] = true
            }
        }
    }

    public func hasType() -> Bool {
        queryType != nil
    }

    public func typeRaw() -> UInt8 {
        queryType?.rawValue ?? 0
    }

    public func setLabel(_ label: String) {
        lock.withLock { state in
            state.label = label
            state.visibilityBuffer?.value.label = label
        }
    }

    public func destroy() {
        lock.withLock { state in
            state.destroyed = true
            state.visibilityBuffer = nil
            state.counterSampleBuffer = nil
        }
    }
}
