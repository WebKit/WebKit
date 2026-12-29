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

// MARK: - SwiftWebGPUTexture

public final class SwiftWebGPUTexture {
    struct MutableState: Sendable {
        var mtlTexture: SendableMetalRef<any MTLTexture>?
        var destroyed: Bool = false
        var initializedSlices: Set<UInt64> = []
    }

    weak var deviceRef: SwiftWebGPUDevice?
    public let format: SwiftTextureFormat
    public let dimension: SwiftTextureDimension
    public let usage: SwiftTextureUsage
    let viewFormats: [SwiftTextureFormat]
    public let width: UInt32
    public let height: UInt32
    public let depthOrArrayLayers: UInt32
    public let mipLevelCount: UInt32
    public let sampleCount: UInt32
    public let isValid: Bool
    private let lock: Mutex<MutableState>

    init(
        device: SwiftWebGPUDevice,
        mtlTexture: (any MTLTexture)?,
        format: SwiftTextureFormat,
        dimension: SwiftTextureDimension,
        usage: SwiftTextureUsage,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32,
        mipLevelCount: UInt32,
        sampleCount: UInt32,
        viewFormats: [SwiftTextureFormat],
        isValid: Bool
    ) {
        self.deviceRef = device
        self.format = format
        self.dimension = dimension
        self.usage = usage
        self.viewFormats = viewFormats
        self.width = width
        self.height = height
        self.depthOrArrayLayers = depthOrArrayLayers
        self.mipLevelCount = mipLevelCount
        self.sampleCount = sampleCount
        self.isValid = isValid
        self.lock = Mutex(MutableState(mtlTexture: mtlTexture.map(SendableMetalRef.init)))
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUTexture {
        SwiftWebGPUTexture(
            device: device,
            mtlTexture: nil,
            format: .r8unorm,
            dimension: .d2,
            usage: [],
            width: 0,
            height: 0,
            depthOrArrayLayers: 0,
            mipLevelCount: 0,
            sampleCount: 0,
            viewFormats: [],
            isValid: false
        )
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        usage: SwiftTextureUsage,
        dimension: SwiftTextureDimension,
        width: UInt32,
        height: UInt32,
        depthOrArrayLayers: UInt32,
        format: SwiftTextureFormat,
        mipLevelCount: UInt32,
        sampleCount: UInt32,
        viewFormats: [SwiftTextureFormat]
    ) -> SwiftWebGPUTexture {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if usage.isEmpty || usage.contains(.invalid) {
            device.generateValidationError("GPUTextureDescriptor: invalid texture usage")
            return createInvalid(device: device)
        }
        if width == 0 || height == 0 || depthOrArrayLayers == 0 || mipLevelCount == 0 {
            device.generateValidationError("GPUTextureDescriptor: extent and mipLevelCount must be > 0")
            return createInvalid(device: device)
        }
        if sampleCount != 1 && sampleCount != 4 {
            device.generateValidationError("GPUTextureDescriptor: sampleCount must be 1 or 4")
            return createInvalid(device: device)
        }
        if sampleCount > 1 && (dimension != .d2 || mipLevelCount != 1 || depthOrArrayLayers != 1) {
            device.generateValidationError("GPUTextureDescriptor: multisampled texture must be 2D with 1 mip and 1 layer")
            return createInvalid(device: device)
        }

        let limits = device.limitsValue
        switch dimension {
        case .d1:
            if width > limits.maxTextureDimension1D || height != 1 || depthOrArrayLayers != 1 {
                device.generateValidationError("GPUTextureDescriptor: 1D texture dimensions out of limits")
                return createInvalid(device: device)
            }
        case .d2:
            if width > limits.maxTextureDimension2D || height > limits.maxTextureDimension2D
                || depthOrArrayLayers > limits.maxTextureArrayLayers
            {
                device.generateValidationError("GPUTextureDescriptor: 2D texture dimensions out of limits")
                return createInvalid(device: device)
            }
        case .d3:
            if width > limits.maxTextureDimension3D || height > limits.maxTextureDimension3D
                || depthOrArrayLayers > limits.maxTextureDimension3D
            {
                device.generateValidationError("GPUTextureDescriptor: 3D texture dimensions out of limits")
                return createInvalid(device: device)
            }
        }

        let block = SwiftWebGPUMetal.blockDimensions(format)
        if (width % block.width) != 0 || (height % block.height) != 0 {
            device.generateValidationError("GPUTextureDescriptor: dimensions must be multiples of block size")
            return createInvalid(device: device)
        }
        if usage.contains(.renderAttachment) && !SwiftWebGPUMetal.isRenderable(format, features: device.enabledFeatureSet) {
            device.generateValidationError("GPUTextureDescriptor: format is not renderable")
            return createInvalid(device: device)
        }

        let mtlPixelFormat = SwiftWebGPUMetal.pixelFormat(format)
        let desc = MTLTextureDescriptor()
        desc.textureType = SwiftWebGPUMetal.textureType(dimension, sampleCount: sampleCount, arrayLayers: depthOrArrayLayers)
        desc.pixelFormat = mtlPixelFormat
        desc.width = Int(width)
        desc.height = Int(height)
        desc.depth = dimension == .d3 ? Int(depthOrArrayLayers) : 1
        desc.arrayLength = dimension == .d2 ? Int(depthOrArrayLayers) : 1
        desc.mipmapLevelCount = Int(mipLevelCount)
        desc.sampleCount = Int(sampleCount)
        desc.storageMode = usage.contains(.transient) ? .memoryless : .private
        desc.usage = SwiftWebGPUMetal.textureUsage(usage, isDepthOrStencil: SwiftWebGPUMetal.isDepthOrStencilFormat(format))

        guard let mtlTex = device.mtlDevice.makeTexture(descriptor: desc) else {
            device.generateOutOfMemoryError("GPUTexture: Metal texture allocation failed")
            return createInvalid(device: device)
        }
        if !label.isEmpty {
            mtlTex.label = label
        }
        return SwiftWebGPUTexture(
            device: device,
            mtlTexture: mtlTex,
            format: format,
            dimension: dimension,
            usage: usage,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers,
            mipLevelCount: mipLevelCount,
            sampleCount: sampleCount,
            viewFormats: viewFormats,
            isValid: true
        )
    }

    var mtlTexture: (any MTLTexture)? {
        lock.withLock { $0.destroyed ? nil : $0.mtlTexture }?.value
    }

    var isDestroyed: Bool {
        lock.withLock { $0.destroyed }
    }

    func markInitialized(mipLevel: UInt32, baseSlice: UInt32, sliceCount: UInt32) {
        lock.withLock { state in
            for slice in baseSlice..<(baseSlice &+ sliceCount) {
                state.initializedSlices.insert((UInt64(mipLevel) << 32) | UInt64(slice))
            }
        }
    }

    func isSliceInitialized(mipLevel: UInt32, slice: UInt32) -> Bool {
        lock.withLock { $0.initializedSlices.contains((UInt64(mipLevel) << 32) | UInt64(slice)) }
    }

    public func device() -> SwiftWebGPUDevice? {
        deviceRef
    }

    public func dimensionRaw() -> UInt8 {
        dimension.rawValue
    }

    public func hasFormat() -> Bool {
        isValid
    }

    public func formatRaw() -> UInt8 {
        format.rawValue
    }

    public func usageRaw() -> UInt8 {
        usage.rawValue
    }

    public func setLabel(_ label: String) {
        lock.withLock { $0.mtlTexture?.value.label = label }
    }

    public func destroy() {
        lock.withLock { state in
            state.destroyed = true
            state.mtlTexture = nil
        }
    }

    public func undestroy() {
        lock.withLock { state in
            state.destroyed = false
        }
    }

    public func createInvalidView() -> SwiftWebGPUTextureView {
        SwiftWebGPUTextureView.createInvalid(device: deviceRef, parentTexture: self)
    }

    public func createView(
        hasDescriptor: Bool,
        label: String,
        hasFormat: Bool,
        formatRaw: UInt8,
        hasDimension: Bool,
        dimensionRaw: UInt8,
        baseMipLevel: UInt32,
        hasMipLevelCount: Bool,
        mipLevelCount reqMipCount: UInt32,
        baseArrayLayer: UInt32,
        hasArrayLayerCount: Bool,
        arrayLayerCount reqLayerCount: UInt32,
        aspectRaw: UInt8,
        usageRaw: UInt8,
        swizzleR: UInt8,
        swizzleG: UInt8,
        swizzleB: UInt8,
        swizzleA: UInt8
    ) -> SwiftWebGPUTextureView {
        guard let device = deviceRef, isValid, let mtlTex = mtlTexture else {
            return createInvalidView()
        }

        let resolvedFormat = (hasDescriptor && hasFormat) ? (SwiftTextureFormat(rawValue: formatRaw) ?? format) : format
        let defaultDim: SwiftTextureViewDimension =
            switch dimension {
            case .d1: .d1
            case .d2: depthOrArrayLayers > 1 ? .d2Array : .d2
            case .d3: .d3
            }
        let resolvedDim = (hasDescriptor && hasDimension) ? (SwiftTextureViewDimension(rawValue: dimensionRaw) ?? defaultDim) : defaultDim
        let resolvedBaseMip = hasDescriptor ? baseMipLevel : 0
        let resolvedMipCount =
            (hasDescriptor && hasMipLevelCount) ? reqMipCount : (mipLevelCount > resolvedBaseMip ? mipLevelCount - resolvedBaseMip : 0)
        let resolvedBaseLayer = hasDescriptor ? baseArrayLayer : 0
        let totalLayers: UInt32 = dimension == .d2 ? depthOrArrayLayers : 1
        let defaultLayerCount: UInt32 =
            switch resolvedDim {
            case .d1, .d2, .d3: 1
            case .cube: 6
            case .d2Array, .cubeArray: totalLayers > resolvedBaseLayer ? totalLayers - resolvedBaseLayer : 0
            }
        let resolvedLayerCount = (hasDescriptor && hasArrayLayerCount) ? reqLayerCount : defaultLayerCount

        if resolvedBaseMip >= mipLevelCount || resolvedMipCount == 0 || resolvedBaseMip + resolvedMipCount > mipLevelCount {
            device.generateValidationError("GPUTexture.createView: mip level range out of bounds")
            return createInvalidView()
        }
        if resolvedBaseLayer >= totalLayers || resolvedLayerCount == 0 || resolvedBaseLayer + resolvedLayerCount > totalLayers {
            device.generateValidationError("GPUTexture.createView: array layer range out of bounds")
            return createInvalidView()
        }
        let viewPixelFormat = SwiftWebGPUMetal.pixelFormat(resolvedFormat)
        let viewType = SwiftWebGPUMetal.textureViewType(resolvedDim, sampleCount: sampleCount)
        let swizzleChannels = MTLTextureSwizzleChannels(
            red: SwiftWebGPUMetal.swizzle(SwiftComponentSwizzle(rawValue: swizzleR) ?? .r),
            green: SwiftWebGPUMetal.swizzle(SwiftComponentSwizzle(rawValue: swizzleG) ?? .g),
            blue: SwiftWebGPUMetal.swizzle(SwiftComponentSwizzle(rawValue: swizzleB) ?? .b),
            alpha: SwiftWebGPUMetal.swizzle(SwiftComponentSwizzle(rawValue: swizzleA) ?? .a)
        )
        let levels = Int(resolvedBaseMip)..<Int(resolvedBaseMip + resolvedMipCount)
        let slices = Int(resolvedBaseLayer)..<Int(resolvedBaseLayer + resolvedLayerCount)
        let viewMTL = mtlTex.makeTextureView(
            pixelFormat: viewPixelFormat,
            textureType: viewType,
            levels: levels,
            slices: slices,
            swizzle: swizzleChannels
        )
        guard let viewMTL else {
            device.generateValidationError("GPUTexture.createView: failed to create Metal texture view")
            return createInvalidView()
        }
        if !label.isEmpty {
            viewMTL.label = label
        }
        let resolvedUsage = (hasDescriptor && usageRaw != 0) ? SwiftTextureUsage(rawValue: usageRaw) : usage
        return SwiftWebGPUTextureView(
            device: device,
            parentTexture: self,
            mtlTexture: viewMTL,
            format: resolvedFormat,
            dimension: resolvedDim,
            aspect: SwiftTextureAspect(rawValue: aspectRaw) ?? .all,
            usage: resolvedUsage,
            baseMipLevel: resolvedBaseMip,
            mipLevelCount: resolvedMipCount,
            baseArrayLayer: resolvedBaseLayer,
            arrayLayerCount: resolvedLayerCount,
            isValid: true
        )
    }

    func defaultView() -> SwiftWebGPUTextureView {
        createView(
            hasDescriptor: false,
            label: "",
            hasFormat: false,
            formatRaw: format.rawValue,
            hasDimension: false,
            dimensionRaw: 0,
            baseMipLevel: 0,
            hasMipLevelCount: false,
            mipLevelCount: 0,
            baseArrayLayer: 0,
            hasArrayLayerCount: false,
            arrayLayerCount: 0,
            aspectRaw: SwiftTextureAspect.all.rawValue,
            usageRaw: 0,
            swizzleR: SwiftComponentSwizzle.r.rawValue,
            swizzleG: SwiftComponentSwizzle.g.rawValue,
            swizzleB: SwiftComponentSwizzle.b.rawValue,
            swizzleA: SwiftComponentSwizzle.a.rawValue
        )
    }
}

// MARK: - SwiftWebGPUTextureView

public final class SwiftWebGPUTextureView {
    weak var deviceRef: SwiftWebGPUDevice?
    let parentTexture: SwiftWebGPUTexture
    private let mtlTextureLock: Mutex<SendableMetalRef<any MTLTexture>?>
    let format: SwiftTextureFormat
    let dimension: SwiftTextureViewDimension
    let aspect: SwiftTextureAspect
    let usage: SwiftTextureUsage
    let baseMipLevel: UInt32
    let mipLevelCount: UInt32
    let baseArrayLayer: UInt32
    let arrayLayerCount: UInt32
    public let isValid: Bool

    init(
        device: SwiftWebGPUDevice?,
        parentTexture: SwiftWebGPUTexture,
        mtlTexture: (any MTLTexture)?,
        format: SwiftTextureFormat,
        dimension: SwiftTextureViewDimension,
        aspect: SwiftTextureAspect,
        usage: SwiftTextureUsage,
        baseMipLevel: UInt32,
        mipLevelCount: UInt32,
        baseArrayLayer: UInt32,
        arrayLayerCount: UInt32,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.parentTexture = parentTexture
        self.mtlTextureLock = Mutex(mtlTexture.map(SendableMetalRef.init))
        self.format = format
        self.dimension = dimension
        self.aspect = aspect
        self.usage = usage
        self.baseMipLevel = baseMipLevel
        self.mipLevelCount = mipLevelCount
        self.baseArrayLayer = baseArrayLayer
        self.arrayLayerCount = arrayLayerCount
        self.isValid = isValid
    }

    static func createInvalid(device: SwiftWebGPUDevice?, parentTexture: SwiftWebGPUTexture) -> SwiftWebGPUTextureView {
        SwiftWebGPUTextureView(
            device: device,
            parentTexture: parentTexture,
            mtlTexture: nil,
            format: .r8unorm,
            dimension: .d2,
            aspect: .all,
            usage: [],
            baseMipLevel: 0,
            mipLevelCount: 0,
            baseArrayLayer: 0,
            arrayLayerCount: 0,
            isValid: false
        )
    }

    var mtlTexture: (any MTLTexture)? {
        if parentTexture.isDestroyed { return nil }
        return mtlTextureLock.withLock { $0 }?.value
    }

    var width: UInt32 {
        max(1, parentTexture.width >> baseMipLevel)
    }

    var height: UInt32 {
        max(1, parentTexture.height >> baseMipLevel)
    }

    var sampleCount: UInt32 {
        parentTexture.sampleCount
    }

    public func setLabel(_ label: String) {
        mtlTextureLock.withLock { $0?.value.label = label }
    }
}

// MARK: - SwiftWebGPUExternalTexture

public final class SwiftWebGPUExternalTexture {
    struct MutableState: Sendable {
        var ioSurface: SendableMetalRef<IOSurfaceRef>?
        var texture0: SendableMetalRef<any MTLTexture>?
        var texture1: SendableMetalRef<any MTLTexture>?
        var destroyed: Bool = false
        var label: String = ""
    }

    weak var deviceRef: SwiftWebGPUDevice?
    let colorSpace: SwiftPredefinedColorSpace
    let visibleWidth: UInt32
    let visibleHeight: UInt32
    let linearHDRHeadroom: Float
    public let isValid: Bool
    private let lock: Mutex<MutableState>

    init(
        device: SwiftWebGPUDevice,
        ioSurface: IOSurfaceRef?,
        texture0: (any MTLTexture)?,
        texture1: (any MTLTexture)?,
        colorSpace: SwiftPredefinedColorSpace,
        visibleWidth: UInt32,
        visibleHeight: UInt32,
        linearHDRHeadroom: Float,
        label: String,
        isValid: Bool
    ) {
        self.deviceRef = device
        self.colorSpace = colorSpace
        self.visibleWidth = visibleWidth
        self.visibleHeight = visibleHeight
        self.linearHDRHeadroom = linearHDRHeadroom
        self.isValid = isValid
        self.lock = Mutex(
            MutableState(
                ioSurface: ioSurface.map(SendableMetalRef.init),
                texture0: texture0.map(SendableMetalRef.init),
                texture1: texture1.map(SendableMetalRef.init),
                destroyed: false,
                label: label
            )
        )
    }

    private static func makeMetalTextures(device: any MTLDevice, ioSurface: IOSurfaceRef?) -> ((any MTLTexture)?, (any MTLTexture)?) {
        guard let surface = ioSurface else {
            return (nil, nil)
        }
        let planeCount = IOSurfaceGetPlaneCount(surface)
        if planeCount >= 2 {
            let w0 = IOSurfaceGetWidthOfPlane(surface, 0)
            let h0 = IOSurfaceGetHeightOfPlane(surface, 0)
            let d0 = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: .r8Unorm,
                width: max(w0, 1),
                height: max(h0, 1),
                mipmapped: false
            )
            d0.usage = .shaderRead
            let w1 = IOSurfaceGetWidthOfPlane(surface, 1)
            let h1 = IOSurfaceGetHeightOfPlane(surface, 1)
            let d1 = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: .rg8Unorm,
                width: max(w1, 1),
                height: max(h1, 1),
                mipmapped: false
            )
            d1.usage = .shaderRead
            return (
                device.makeTexture(descriptor: d0, iosurface: surface, plane: 0),
                device.makeTexture(descriptor: d1, iosurface: surface, plane: 1)
            )
        }
        let w = IOSurfaceGetWidth(surface)
        let h = IOSurfaceGetHeight(surface)
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: max(w, 1), height: max(h, 1), mipmapped: false)
        d.usage = .shaderRead
        return (device.makeTexture(descriptor: d, iosurface: surface, plane: 0), nil)
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        ioSurface: IOSurfaceRef?,
        colorSpace: SwiftPredefinedColorSpace,
        visibleWidth: UInt32,
        visibleHeight: UInt32,
        linearHDRHeadroom: Float
    ) -> SwiftWebGPUExternalTexture {
        let (t0, t1) = makeMetalTextures(device: device.mtlDevice, ioSurface: ioSurface)
        return SwiftWebGPUExternalTexture(
            device: device,
            ioSurface: ioSurface,
            texture0: t0,
            texture1: t1,
            colorSpace: colorSpace,
            visibleWidth: visibleWidth,
            visibleHeight: visibleHeight,
            linearHDRHeadroom: linearHDRHeadroom,
            label: label,
            isValid: !device.isLost() && !device.isDestroyed
        )
    }

    var textures: ((any MTLTexture)?, (any MTLTexture)?) {
        let refs: (SendableMetalRef<any MTLTexture>?, SendableMetalRef<any MTLTexture>?) = lock.withLock { state in
            if state.destroyed { return (nil, nil) }
            return (state.texture0, state.texture1)
        }
        return (refs.0?.value, refs.1?.value)
    }

    var isDestroyed: Bool {
        lock.withLock { $0.destroyed }
    }

    public func destroy() {
        lock.withLock { state in
            state.destroyed = true
            state.texture0 = nil
            state.texture1 = nil
        }
    }

    public func undestroy() {
        guard let device = deviceRef else { return }
        lock.withLock { state in
            state.destroyed = false
            if state.texture0 == nil, let surface = state.ioSurface?.value {
                let (t0, t1) = Self.makeMetalTextures(device: device.mtlDevice, ioSurface: surface)
                state.texture0 = t0.map(SendableMetalRef.init)
                state.texture1 = t1.map(SendableMetalRef.init)
            }
        }
    }

    public func updateExternalTexture(_ ioSurface: IOSurfaceRef?) {
        guard let device = deviceRef else { return }
        let (t0, t1) = Self.makeMetalTextures(device: device.mtlDevice, ioSurface: ioSurface)
        let surfaceRef = ioSurface.map(SendableMetalRef.init)
        let r0 = t0.map(SendableMetalRef.init)
        let r1 = t1.map(SendableMetalRef.init)
        lock.withLock { state in
            state.ioSurface = surfaceRef
            state.texture0 = r0
            state.texture1 = r1
            state.destroyed = false
        }
    }

    public func setLabel(_ label: String) {
        lock.withLock { $0.label = label }
    }
}
