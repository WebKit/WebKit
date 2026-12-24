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

internal import Foundation
internal import Metal
internal import WebGPU_Internal.CxxBridging
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.Sampler
internal import WebGPU_Private.WebGPUCpp
internal import wtf

private struct SamplerIdentifierKey: Hashable, Sendable {
    var w0: UInt32
    var w1: UInt32
    var w2: UInt32
    var w3: UInt32
}

private struct SwiftSamplerCacheEntry {
    var strong: (any MTLSamplerState)?
    weak var weak: (any MTLSamplerState)?
    var useCount: Int = 0
}

private final class SwiftSamplerCacheStorage: @unchecked Sendable {
    let lock = NSLock()
    var entries: [SamplerIdentifierKey: SwiftSamplerCacheEntry] = [:]
}

private let swiftSamplerCache = SwiftSamplerCacheStorage()

private func validateCreateSampler(_ device: WebGPU.Metal.Device, _ descriptor: WebGPU.SamplerDescriptor) -> Bool {
    // https://gpuweb.github.io/gpuweb/#abstract-opdef-validating-gpusamplerdescriptor
    if !device.isValid() {
        return false
    }
    if descriptor.lodMinClamp.isNaN || descriptor.lodMinClamp < 0 {
        return false
    }
    if descriptor.lodMaxClamp.isNaN || descriptor.lodMaxClamp < descriptor.lodMinClamp {
        return false
    }
    if descriptor.maxAnisotropy < 1 {
        return false
    }
    if descriptor.maxAnisotropy > 1 {
        if descriptor.magFilter != .Linear
            || descriptor.minFilter != .Linear
            || descriptor.mipmapFilter != .Linear
        {
            return false
        }
    }
    return true
}

private func metalAddressMode(_ mode: WebGPU.AddressMode) -> MTLSamplerAddressMode {
    switch mode {
    case .Repeat:
        return .repeat
    case .MirrorRepeat:
        return .mirrorRepeat
    case .ClampToEdge:
        return .clampToEdge
    @unknown default:
        preconditionFailure("Unknown WebGPU.AddressMode")
    }
}

private func metalMinMagFilter(_ mode: WebGPU.FilterMode) -> MTLSamplerMinMagFilter {
    switch mode {
    case .Nearest:
        return .nearest
    case .Linear:
        return .linear
    @unknown default:
        preconditionFailure("Unknown WebGPU.FilterMode")
    }
}

private func metalMipFilter(_ mode: WebGPU.MipmapFilterMode) -> MTLSamplerMipFilter {
    switch mode {
    case .Nearest:
        return .nearest
    case .Linear:
        return .linear
    @unknown default:
        preconditionFailure("Unknown WebGPU.MipmapFilterMode")
    }
}

private func metalCompareFunction(_ compare: WebGPU.CompareFunction?) -> MTLCompareFunction {
    guard let compare else {
        return .always
    }
    switch compare {
    case .Never:
        return .never
    case .Less:
        return .less
    case .LessEqual:
        return .lessEqual
    case .Greater:
        return .greater
    case .GreaterEqual:
        return .greaterEqual
    case .Equal:
        return .equal
    case .NotEqual:
        return .notEqual
    case .Always:
        return .always
    @unknown default:
        preconditionFailure("Unknown WebGPU.CompareFunction")
    }
}

private func createMetalSamplerDescriptor(_ descriptor: WebGPU.SamplerDescriptor) -> MTLSamplerDescriptor {
    let mtlDesc = MTLSamplerDescriptor()
    mtlDesc.sAddressMode = metalAddressMode(descriptor.addressModeU)
    mtlDesc.tAddressMode = metalAddressMode(descriptor.addressModeV)
    mtlDesc.rAddressMode = metalAddressMode(descriptor.addressModeW)
    mtlDesc.magFilter = metalMinMagFilter(descriptor.magFilter)
    mtlDesc.minFilter = metalMinMagFilter(descriptor.minFilter)
    mtlDesc.mipFilter = metalMipFilter(descriptor.mipmapFilter)
    mtlDesc.lodMinClamp = descriptor.lodMinClamp
    mtlDesc.lodMaxClamp = descriptor.lodMaxClamp
    mtlDesc.compareFunction = metalCompareFunction(descriptor.compare.value)
    mtlDesc.supportArgumentBuffers = true
    // https://developer.apple.com/documentation/metal/mtlsamplerdescriptor/1516164-maxanisotropy?language=objc
    // "Values must be between 1 and 16, inclusive."
    mtlDesc.maxAnisotropy = Int(min(descriptor.maxAnisotropy, 16))
    if let label = CxxBridging.convertWTFStringToNSString(descriptor.label) {
        mtlDesc.label = label as Swift.String
    }
    return mtlDesc
}

private func computeSamplerDescriptorHash(_ descriptor: MTLSamplerDescriptor) -> SamplerIdentifierKey {
    var miscHash: UInt32 = 0
    miscHash |= UInt32(descriptor.minFilter.rawValue & 0x3)
    miscHash |= UInt32(descriptor.magFilter.rawValue & 0x3) << 2
    miscHash |= UInt32(descriptor.mipFilter.rawValue & 0x3) << 4
    miscHash |= UInt32(descriptor.sAddressMode.rawValue & 0x7) << 6
    miscHash |= UInt32(descriptor.tAddressMode.rawValue & 0x7) << 9
    miscHash |= UInt32(descriptor.rAddressMode.rawValue & 0x7) << 12
    miscHash |= (descriptor.normalizedCoordinates ? 1 : 0) << 15
    miscHash |= UInt32(descriptor.borderColor.rawValue & 0x3) << 16
    miscHash |= (descriptor.lodAverage ? 1 : 0) << 18
    miscHash |= UInt32(descriptor.compareFunction.rawValue & 0x7) << 19
    miscHash |= (descriptor.supportArgumentBuffers ? 1 : 0) << 22

    return SamplerIdentifierKey(
        w0: miscHash,
        w1: descriptor.lodMinClamp.bitPattern,
        w2: descriptor.lodMaxClamp.bitPattern,
        w3: Float(descriptor.maxAnisotropy).bitPattern
    )
}

private func samplerStateHardLimit(_ device: any MTLDevice) -> Int {
    let hardLimit = 2048
    return min(hardLimit, device.maxArgumentBufferSamplerCount) / 2
}

private func tryCacheSwiftSamplerState(
    key: SamplerIdentifierKey,
    device: any MTLDevice,
    descriptor: WebGPU.SamplerDescriptor
) -> (any MTLSamplerState)? {
    swiftSamplerCache.lock.lock()
    defer { swiftSamplerCache.lock.unlock() }

    if var existing = swiftSamplerCache.entries[key], let mtlSamplerState = existing.weak {
        existing.useCount += 1
        swiftSamplerCache.entries[key] = existing
        return mtlSamplerState
    }

    let hardLimit = samplerStateHardLimit(device)
    if swiftSamplerCache.entries.count > hardLimit {
        var keysToRemove: [SamplerIdentifierKey] = []
        for k in Array(swiftSamplerCache.entries.keys) {
            swiftSamplerCache.entries[k]?.strong = nil
            if swiftSamplerCache.entries[k]?.weak == nil {
                keysToRemove.append(k)
            }
        }
        for k in keysToRemove {
            swiftSamplerCache.entries.removeValue(forKey: k)
        }
    }

    if swiftSamplerCache.entries.count > hardLimit {
        return nil
    }

    guard let samplerState = device.makeSamplerState(descriptor: createMetalSamplerDescriptor(descriptor)) else {
        return nil
    }

    swiftSamplerCache.entries[key] = SwiftSamplerCacheEntry(strong: samplerState, weak: samplerState, useCount: 1)
    return samplerState
}

private func uncacheSwiftSamplerState(key: SamplerIdentifierKey, samplerState: any MTLSamplerState) {
    swiftSamplerCache.lock.lock()
    defer { swiftSamplerCache.lock.unlock() }

    guard var entry = swiftSamplerCache.entries[key] else {
        preconditionFailure("SamplerIdentifierKey missing from sampler state cache")
    }
    precondition(entry.weak === samplerState)
    entry.useCount -= 1
    if entry.useCount == 0 {
        swiftSamplerCache.entries.removeValue(forKey: key)
    } else {
        swiftSamplerCache.entries[key] = entry
    }
}

@_expose(Cxx)
func deviceCreateSampler(
    _ device: WebGPU.Metal.Device,
    descriptor: WebGPU.SamplerDescriptor
) -> CxxBridging.RefSampler {
    if !device.isValid() {
        return WebGPU.Metal.Sampler.createInvalid(device)
    }

    if !validateCreateSampler(device, descriptor) {
        device.generateAValidationError(Swift.String("Validation failure."))
        return WebGPU.Metal.Sampler.createInvalid(device)
    }

    let mtlDescriptor = createMetalSamplerDescriptor(descriptor)
    let hash = computeSamplerDescriptorHash(mtlDescriptor)
    return WebGPU.Metal.Sampler.createWithHash(hash.w0, hash.w1, hash.w2, hash.w3, descriptor, device)
}

@_expose(Cxx)
func samplerTryCacheSamplerState(
    w0: UInt32,
    w1: UInt32,
    w2: UInt32,
    w3: UInt32,
    device: (any MTLDevice)?,
    descriptor: WebGPU.SamplerDescriptor
) -> (any MTLSamplerState)? {
    guard let device else {
        return nil
    }
    let key = SamplerIdentifierKey(w0: w0, w1: w1, w2: w2, w3: w3)
    return tryCacheSwiftSamplerState(key: key, device: device, descriptor: descriptor)
}

@_expose(Cxx)
func samplerUncacheSamplerState(
    w0: UInt32,
    w1: UInt32,
    w2: UInt32,
    w3: UInt32,
    samplerState: (any MTLSamplerState)?
) {
    guard let samplerState else {
        return
    }
    let key = SamplerIdentifierKey(w0: w0, w1: w1, w2: w2, w3: w3)
    uncacheSwiftSamplerState(key: key, samplerState: samplerState)
}
