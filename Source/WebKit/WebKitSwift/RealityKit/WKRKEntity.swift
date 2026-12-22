// Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if ENABLE_MODEL_PROCESS

import Combine
import CoreGraphics
import Foundation
import os
import simd
#if canImport(CoreRE)
@_spi(Private) @_spi(RealityKit) @_spi(RealityKit_Webkit) import RealityKit
#else
import RealityKit
#endif

extension Logger {
    fileprivate static let realityKitEntity = Logger(subsystem: "com.apple.WebKit", category: "RealityKitEntity")
}

@MainActor
final class EnvironmentMapTransition {
    private static let duration: TimeInterval = 0.35

    private let from: EnvironmentResource
    private let to: EnvironmentResource
    private weak var entity: WKRKEntity?
    private var elapsed: TimeInterval = 0
    private var didFinish = false

    init(from: EnvironmentResource, to: EnvironmentResource, entity: WKRKEntity) {
        self.from = from
        self.to = to
        self.entity = entity
    }

    var nearestEndpoint: EnvironmentResource {
        fraction < 0.5 ? from : to
    }

    func begin() {
        entity?.setImageBasedLightSource(.blend(from, to, 0))
    }

    func tick(deltaTime: TimeInterval) {
        guard !didFinish else { return }

        elapsed += deltaTime

        guard let entity else { return }

        guard fraction < 1 else {
            didFinish = true
            entity.environmentMapTransitionDidFinish(to: to)
            return
        }

        entity.setImageBasedLightSource(.blend(from, to, fraction))
    }

    private var fraction: Float {
        Float(min(max(elapsed / Self.duration, 0), 1))
    }
}

@objc
@implementation
extension WKRKEntity {
    @nonobjc
    private var entity = Entity()

    @nonobjc
    private var upAxisCorrection = matrix_identity_float4x4

    weak var delegate: (any WKRKEntityDelegate)?

    @nonobjc
    private var animationPlaybackController: AnimationPlaybackController? = nil
    @nonobjc
    private var animationFinishedSubscription: (any Cancellable)?
    @nonobjc
    private var backingDuration: TimeInterval? = nil
    @nonobjc
    private var backingPlaybackRate: Float = 1.0
    @nonobjc
    private var backingAnimation: AnimationResource? = nil
    @nonobjc
    private var backingCurrentTime: TimeInterval = 0

    private static var defaultEnvironmentResource: EnvironmentResource?

    @nonobjc
    private lazy var imageBasedLight: Entity = {
        let created = Entity()
        created.name = "WebKit:ImageBasedLight"
        entity.addChild(created)
        return created
    }()

    @nonobjc
    private var displayedEnvironment: EnvironmentResource?
    @nonobjc
    private var receivesImageBasedLight = true
    @nonobjc
    private var providesEnvironmentLighting = false
    @nonobjc
    private var environmentMapTransition: EnvironmentMapTransition?
    @nonobjc
    private var environmentMapTransitionSubscription: (any Cancellable)?

    #if !canImport(CoreRE)
    @nonobjc
    private static var headlessRenderer: RealityRenderer?

    @nonobjc
    private static var rendererUpdateTimer: Timer?

    @nonobjc
    private final func ensureInScene() {
        guard entity.scene == nil else { return }

        if Self.headlessRenderer == nil {
            Self.headlessRenderer = try? RealityRenderer()
            let timer = Timer(timeInterval: 1.0 / 60.0, repeats: true) { _ in
                try? Self.headlessRenderer?.update(1.0 / 60.0)
            }
            RunLoop.main.add(timer, forMode: .common)
            Self.rendererUpdateTimer = timer
        }
        Self.headlessRenderer?.entities.append(entity)
    }
    #endif

    class func isLoadFromDataAvailable() -> Bool {
        #if canImport(RealityKit, _version: 377)
        true
        #else
        false
        #endif
    }

    @objc(loadFromData:withAttributionTaskID:entityMemoryLimit:completionHandler:)
    class func load(from data: Data, withAttributionTaskID attributionTaskId: String?, entityMemoryLimit: Int) async -> WKRKEntity? {
        #if canImport(RealityKit, _version: "403.0.3")
        do {
            #if canImport(CoreRE)
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
            var loadOptions = unsafe Entity.__LoadOptions()
            if let attributionTaskId {
                loadOptions.memoryAttributionID = attributionTaskId
            }
            if entityMemoryLimit > 0 {
                loadOptions.enforceMemoryConstraints = true
                loadOptions.memoryLimit = entityMemoryLimit * 1024 * 1024
            }
            #if canImport(RealityKit, _version: "403.0.9")
            loadOptions.featuresToSkip = [.audio]
            #endif
            let loadedEntity = try await Entity(from: data, options: loadOptions)
            #else
            let loadedEntity = try await Entity(from: data)
            #endif
            return WKRKEntity(loadedEntity)
        } catch {
            Logger.realityKitEntity.error("Failed to load entity from data: \(error)")
            return nil
        }
        #else
        return nil
        #endif // canImport(RealityKit, _version: "403.0.3")
    }

    @nonobjc
    convenience init(_ rkEntity: Entity) {
        #if canImport(CoreRE)
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
        unsafe self.init(coreEntity: rkEntity.coreEntity)
        #else
        self.init()
        entity = rkEntity
        #endif
        // RealityKit rotates the root entity of a Z-up asset to make it Y-up.
        upAxisCorrection = Transform(rotation: rkEntity.transform.rotation).matrix
    }

    #if canImport(CoreRE)
    init(coreEntity: REEntityRef) {
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
        entity = unsafe Entity.fromCore(coreEntity)
    }
    #endif

    var name: String {
        get { entity.name }
        set { entity.name = newValue }
    }

    var interactionPivotPoint: simd_float3 {
        entity.visualBounds(relativeTo: nil).center
    }

    var upAxisCorrectionRotation: simd_quatf {
        simd_quatf(upAxisCorrection)
    }

    var boundingBoxExtents: simd_float3 {
        boundingBox?.extents ?? SIMD3<Float>(0, 0, 0)
    }

    var boundingBoxCenter: simd_float3 {
        boundingBox?.center ?? SIMD3<Float>(0, 0, 0)
    }

    var boundingRadius: Float {
        boundingBox?.boundingRadius ?? 0
    }

    @nonobjc
    private final var boundingBox: BoundingBox? {
        entity.visualBounds(relativeTo: entity).transformed(by: upAxisCorrection)
    }

    @objc(referenceEntity)
    weak var reference: WKRKEntity?

    @nonobjc
    private final var referenceUpAxisCorrection: simd_float4x4 {
        reference?.upAxisCorrection ?? matrix_identity_float4x4
    }

    // WebKit works in upright, Y-up space: the transform leaves out this entity's up axis correction,
    // and is relative to the reference's upright space rather than to its Z-up asset space.
    var transform: WKEntityTransform {
        get {
            let entityMatrix = entity.transformMatrix(relativeTo: reference?.entity)
            let transform = Transform(matrix: referenceUpAxisCorrection * entityMatrix * upAxisCorrection.inverse)
            return WKEntityTransform(scale: transform.scale, rotation: transform.rotation, translation: transform.translation)
        }
        set {
            let newTransform = Transform(scale: newValue.scale, rotation: newValue.rotation, translation: newValue.translation)
            let entityMatrix = referenceUpAxisCorrection.inverse * newTransform.matrix * upAxisCorrection
            entity.setTransformMatrix(entityMatrix, relativeTo: reference?.entity)
        }
    }

    @nonobjc
    final func transformMatrix(relativeTo referenceEntity: Entity?) -> simd_float4x4 {
        entity.transformMatrix(relativeTo: referenceEntity)
    }

    @nonobjc
    final func setTransformMatrix(_ transform: simd_float4x4, relativeTo referenceEntity: Entity?) {
        entity.setTransformMatrix(transform, relativeTo: referenceEntity)
    }

    var opacity: Float {
        get {
            guard let opacityComponent = entity.components[OpacityComponent.self] else {
                return 1.0
            }

            return opacityComponent.opacity
        }
        set {
            let clampedValue = max(0, newValue)
            if clampedValue >= 1.0 {
                entity.components[OpacityComponent.self] = nil
                return
            }

            entity.components[OpacityComponent.self] = OpacityComponent(opacity: clampedValue)
        }
    }

    var duration: TimeInterval {
        backingDuration ?? 0
    }

    var loop: Bool = false

    var playbackRate: Float {
        get {
            animationPlaybackController?.speed ?? backingPlaybackRate
        }
        set {
            backingPlaybackRate = newValue
            guard let animationPlaybackController else {
                return
            }
            animationPlaybackController.speed = backingPlaybackRate
            animationPlaybackStateDidUpdate()
        }
    }

    var paused: Bool {
        get {
            animationPlaybackController?.isPaused ?? true
        }
        set {
            if animationPlaybackController == nil {
                guard !newValue, let animation = backingAnimation else {
                    return
                }
                let controller = entity.playAnimation(animation, startsPaused: false)
                controller.speed = backingPlaybackRate
                animationPlaybackController = controller
                animationPlaybackStateDidUpdate()
                return
            }

            guard let animationPlaybackController, animationPlaybackController.isPaused != newValue else {
                return
            }

            if newValue {
                animationPlaybackController.pause()
            } else {
                animationPlaybackController.resume()
            }
            animationPlaybackStateDidUpdate()
        }
    }

    var currentTime: TimeInterval {
        get {
            animationPlaybackController?.time ?? backingCurrentTime
        }

        set {
            guard let duration = backingDuration else {
                return
            }

            if animationPlaybackController == nil, let animation = backingAnimation {
                let controller = entity.playAnimation(animation, startsPaused: true)
                controller.speed = backingPlaybackRate
                animationPlaybackController = controller
            }

            guard let animationPlaybackController else {
                return
            }

            let clampedTime = min(max(newValue, 0), duration)
            animationPlaybackController.time = clampedTime
            animationPlaybackStateDidUpdate()
        }
    }

    func setUpAnimationWithAutoPlay(_ autoplay: Bool) {
        assert(animationPlaybackController == nil)

        guard let animation = entity.availableAnimations.first else {
            Logger.realityKitEntity.info("No animation found in entity to play")
            return
        }

        #if !canImport(CoreRE)
        ensureInScene()
        #endif

        backingAnimation = animation
        animationPlaybackController = entity.playAnimation(animation, startsPaused: !autoplay)
        guard let animationPlaybackController else {
            Logger.realityKitEntity.error("Cannot play entity animation")
            return
        }

        backingDuration = animationPlaybackController.duration
        animationPlaybackController.speed = backingPlaybackRate
        animationPlaybackStateDidUpdate()

        guard let scene = entity.scene else {
            Logger.realityKitEntity.error("No scene to subscribe for animation events")
            return
        }

        animationFinishedSubscription = scene.subscribe(to: AnimationEvents.PlaybackCompleted.self, on: entity) { [weak self] event in
            guard let self,
                let playbackController = self.animationPlaybackController,
                event.playbackController == playbackController
            else {
                Logger.realityKitEntity.error("Cannot schedule the next animation")
                return
            }

            guard self.loop else {
                self.backingCurrentTime = self.backingDuration ?? 0
                self.animationPlaybackController = nil
                self.animationPlaybackStateDidUpdate()
                return
            }

            let animationController = self.entity.playAnimation(animation, startsPaused: false)
            animationController.speed = self.backingPlaybackRate
            self.animationPlaybackController = animationController
            self.animationPlaybackStateDidUpdate()
        }
    }

    @concurrent
    private static func resizedImage(from data: Data) async -> CGImage? {
        guard let imageSource = CGImageSourceCreateWithData(data as CFData, nil) else {
            Logger.realityKitEntity.error("Cannot get CGImageSource from IBL image data.")
            return nil
        }

        guard let properties = CGImageSourceCopyPropertiesAtIndex(imageSource, 0, nil) as? [CFString: Any] else {
            Logger.realityKitEntity.error("Resizing IBL image: image source properties are not valid")
            return nil
        }

        guard let imageWidth = properties[kCGImagePropertyPixelWidth] as? CGFloat,
            let imageHeight = properties[kCGImagePropertyPixelHeight] as? CGFloat
        else {
            Logger.realityKitEntity.error("Resizing IBL image: width and height properties are not valid")
            return nil
        }

        // Use a max of 2k resolution for images to create IBL with.
        let maxSize: CGFloat = 2048
        var scaleFactor: CGFloat = max(imageWidth / maxSize, imageHeight / maxSize)
        var subsampleFactor: CGFloat = 8.0
        switch scaleFactor {
        case ...1:
            return CGImageSourceCreateImageAtIndex(imageSource, 0, nil)
        case ...2:
            subsampleFactor = 2.0
        case ...4:
            subsampleFactor = 4.0
        case ...8:
            subsampleFactor = 8.0
        default:
            Logger.realityKitEntity.error("Resizing IBL image: IBL source image is too large")
            return nil
        }

        let options: [CFString: Any] = [
            kCGImageSourceSubsampleFactor: subsampleFactor
        ]

        guard let image = CGImageSourceCreateImageAtIndex(imageSource, 0, options as CFDictionary) else {
            Logger.realityKitEntity.error("Resizing IBL image: cannot create CGImage")
            return nil
        }

        // Not all image formats support kCGImageSourceSubsampleFactor. If that doesn't work, do an actual resize.
        scaleFactor = max(CGFloat(image.width) / maxSize, CGFloat(image.height) / maxSize)
        if scaleFactor <= 1 {
            return image
        }

        let targetWidth = Int(CGFloat(image.width) / scaleFactor)
        let targetHeight = Int(CGFloat(image.height) / scaleFactor)
        Logger.realityKitEntity.info(
            "Resizing IBL image: doing an actual resize for image with size: (\(image.width), \(image.height)) to target size: (\(targetWidth), \(targetHeight)), bitsPerComponent: \(image.bitsPerComponent), colorSpace: \(String(describing: image.colorSpace)), bitmapInfo: \(String(describing: image.bitmapInfo))"
        )

        var imageBitmapInfoRawValue = image.bitmapInfo.rawValue
        // CGBitmapContext will not render to any non-premultiplied alpha format.
        switch image.bitmapInfo.intersection(.alphaInfoMask).rawValue {
        case CGImageAlphaInfo.first.rawValue:
            imageBitmapInfoRawValue =
                (imageBitmapInfoRawValue & ~CGBitmapInfo.alphaInfoMask.rawValue) | CGImageAlphaInfo.noneSkipFirst.rawValue
        case CGImageAlphaInfo.last.rawValue:
            imageBitmapInfoRawValue =
                (imageBitmapInfoRawValue & ~CGBitmapInfo.alphaInfoMask.rawValue) | CGImageAlphaInfo.noneSkipLast.rawValue
        default:
            break
        }

        guard let colorSpace = image.colorSpace ?? CGColorSpace(name: CGColorSpace.sRGB) else {
            Logger.realityKitEntity.error("Resizing IBL image: Unable to create CGContext for image resizing")
            return nil
        }

        guard
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
            let context = unsafe CGContext(
                data: nil,
                width: targetWidth,
                height: targetHeight,
                bitsPerComponent: image.bitsPerComponent,
                bytesPerRow: 0,
                space: colorSpace,
                bitmapInfo: imageBitmapInfoRawValue
            )
        else {
            Logger.realityKitEntity.error("Resizing IBL image: Unable to create CGContext for image resizing")
            return nil
        }
        context.draw(image, in: CGRect(origin: .zero, size: .init(width: targetWidth, height: targetHeight)))
        return context.makeImage()
    }

    @nonobjc
    final func setImageBasedLightSource(_ source: ImageBasedLightComponent.Source) {
        imageBasedLight.components.set(ImageBasedLightComponent(source: source))
        entity.components.set(ImageBasedLightReceiverComponent(imageBasedLight: imageBasedLight))
    }

    @nonobjc
    private final func applyIBL(_ environment: EnvironmentResource) {
        let previous = environmentMapTransition?.nearestEndpoint ?? displayedEnvironment

        displayedEnvironment = environment
        updateEnvironmentProbe()

        guard receivesImageBasedLight else { return }

        guard let previous, previous !== environment else {
            endEnvironmentMapTransition()
            setImageBasedLightSource(.single(environment))
            return
        }

        startEnvironmentMapTransition(from: previous, to: environment)
    }

    @nonobjc
    private final func endEnvironmentMapTransition() {
        environmentMapTransitionSubscription = nil
        environmentMapTransition = nil
    }

    @nonobjc
    private final func startEnvironmentMapTransition(from: EnvironmentResource, to: EnvironmentResource) {
        endEnvironmentMapTransition()

        guard let scene = entity.scene else {
            setImageBasedLightSource(.single(to))
            return
        }

        let transition = EnvironmentMapTransition(from: from, to: to, entity: self)
        transition.begin()

        environmentMapTransition = transition
        environmentMapTransitionSubscription = scene.subscribe(to: SceneEvents.Update.self) { [weak self] event in
            guard let transition = self?.environmentMapTransition else { return }
            transition.tick(deltaTime: event.deltaTime)
        }
    }

    @nonobjc
    final func environmentMapTransitionDidFinish(to environment: EnvironmentResource) {
        endEnvironmentMapTransition()
        setImageBasedLightSource(.single(environment))
    }

    @objc(applyIBLData:attributionHandler:withCompletion:)
    func applyIBLData(_ data: Data, attributionHandler: @MainActor @Sendable @escaping (REAssetRef) -> Void) async -> Bool {
        guard let cgImage = await Self.resizedImage(from: data) else {
            Logger.realityKitEntity.error("Cannot get CGImage from IBL image data.")
            return false
        }

        do {
            let textureResource = try await TextureResource(
                cubeFromEquirectangular: cgImage,
                options: TextureResource.CreateOptions(semantic: .hdrColor)
            )
            let environment = try await EnvironmentResource(cube: textureResource, options: .init())

            #if canImport(CoreRE)
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
            if let coreEnvironmentResourceAsset = unsafe Self.coreIBLAsset(of: environment) {
                // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
                unsafe attributionHandler(coreEnvironmentResourceAsset)
            }
            #endif

            applyIBL(environment)
            Logger.realityKitEntity.info("Successfully applied IBL to entity")
            return true
        } catch {
            Logger.realityKitEntity.error("Cannot load environment resource from CGImage.")
            return false
        }
    }

    #if canImport(CoreRE)
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Uses coreIBLAsset until migrating to coreIBLAssetRef")
    #endif
    private static func coreIBLAsset(of environment: EnvironmentResource) -> REAssetRef? {
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
        unsafe environment.coreIBLAsset?.__as(REAssetRef.self)
    }
    #endif

    func applyDefaultIBL() {
        #if canImport(RealityFoundation, _version: 380)
        if let environment = WKRKEntity.defaultEnvironmentResource {
            applyIBL(environment)
            return
        }

        guard
            let defaultEnvironmentResource = try? EnvironmentResource.load(
                named: "studio_lighting_objectmode_v3",
                in: Bundle(identifier: "com.apple.WebKit")
            )
        else {
            fatalError("Could not open studio_lighting_objectmode_v3")
        }
        WKRKEntity.defaultEnvironmentResource = defaultEnvironmentResource
        applyIBL(defaultEnvironmentResource)
        #else
        entity.components[ImageBasedLightComponent.self] = .init(source: .none)
        entity.components[ImageBasedLightReceiverComponent.self] = nil
        #endif
    }

    func removeIBL() {
        displayedEnvironment = nil
        updateEnvironmentProbe()
        detachImageBasedLight()
    }

    @nonobjc
    private final func detachImageBasedLight() {
        endEnvironmentMapTransition()

        guard entity.components.has(ImageBasedLightReceiverComponent.self) else { return }

        imageBasedLight.components.remove(ImageBasedLightComponent.self)
        entity.components.remove(ImageBasedLightReceiverComponent.self)
    }

    // While disabled the entity is lit by the scene's environment. applyIBL() only records what to show once enabled.
    @objc(setIBLReceiverEnabled:)
    func setIBLReceiverEnabled(_ enabled: Bool) {
        guard enabled != receivesImageBasedLight else { return }

        receivesImageBasedLight = enabled

        guard enabled else {
            detachImageBasedLight()
            return
        }

        if let displayedEnvironment {
            setImageBasedLightSource(.single(displayedEnvironment))
        }
    }

    @objc(setProvidesEnvironmentLighting:)
    func setProvidesEnvironmentLighting(_ provides: Bool) {
        guard provides != providesEnvironmentLighting else { return }

        providesEnvironmentLighting = provides
        updateEnvironmentProbe()
    }

    @nonobjc
    private final func updateEnvironmentProbe() {
        guard providesEnvironmentLighting, let displayedEnvironment else {
            entity.components.remove(VirtualEnvironmentProbeComponent.self)
            return
        }

        entity.components.set(VirtualEnvironmentProbeComponent(source: .single(.init(environment: displayedEnvironment))))
    }

    @objc(setGroundingShadowsEnabled:)
    func setGroundingShadowsEnabled(_ enabled: Bool) {
        applyGroundingShadows(to: entity, castsShadow: enabled)
    }

    // Applied to the whole subtree: the shadow is cast by the descendant meshes, not by the root.
    @nonobjc
    private final func applyGroundingShadows(to entity: Entity, castsShadow: Bool) {
        if castsShadow {
            entity.components.set(GroundingShadowComponent(castsShadow: true))
        } else {
            entity.components.remove(GroundingShadowComponent.self)
        }

        for child in entity.children {
            applyGroundingShadows(to: child, castsShadow: castsShadow)
        }
    }

    private func animationPlaybackStateDidUpdate() {
        delegate?.entityAnimationPlaybackStateDidUpdate?(self)
    }

    #if canImport(CoreRE)
    var coreEntity: REEntityRef {
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
        unsafe entity.coreEntity
    }

    @objc(setParentCoreEntity:preservingWorldTransform:)
    func setParentCore(_ coreEntity: REEntityRef, preservingWorldTransform: Bool) {
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=313180
        let parentEntity = unsafe Entity.fromCore(coreEntity)
        entity.setParent(parentEntity, preservingWorldTransform: preservingWorldTransform)
    }
    #endif

    func removeFromParentEntity() {
        entity.removeFromParent()
    }
}

#endif // ENABLE_MODEL_PROCESS
