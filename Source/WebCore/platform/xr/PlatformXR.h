/*
 * Copyright (C) 2020 Igalia, S.L.
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * aint with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */
#pragma once

#include <WebCore/ColorSpace.h>
#include <WebCore/FloatPoint3D.h>
#include <WebCore/GraphicsTypesGL.h>
#include <WebCore/IntRect.h>
#include <WebCore/IntSize.h>
#include <WebCore/TransformationMatrix.h>
#include <memory>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashMap.h>
#include <wtf/Platform.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/UniqueRef.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#if USE(UNIX_DOMAIN_SOCKETS)
#include <wtf/unix/UnixFileDescriptor.h>
#endif

#if OS(ANDROID)
#include <wtf/android/RefPtrAndroid.h>
#endif

#if PLATFORM(COCOA)
#include <WebCore/IOSurface.h>
#include <WebCore/XRGPUProjectionLayerInit.h>
#include <wtf/MachSendRight.h>
#endif

#if ENABLE(WEBXR_ANCHORS)
#include "XRAnchorIdentifier.h"
#endif
#if ENABLE(WEBXR_HIT_TEST)
#include "XRHitTestSourceIdentifier.h"
#include <WebCore/ExceptionOr.h>
#endif

#if ENABLE(WEBXR_LAYERS)
#include <WebCore/FloatSize.h>
#endif

namespace WebCore {
enum class XRHitTestTrackableType : uint8_t;
class SecurityOriginData;

struct XRCanvasConfiguration;
}

namespace PlatformXR {

enum class Layout : uint8_t {
    Shared,
    Layered,
};

enum class SessionMode : uint8_t {
    Inline,
    ImmersiveVr,
    ImmersiveAr,
};

inline bool isImmersive(SessionMode mode)
{
    using enum PlatformXR::SessionMode;
    return mode == ImmersiveAr || mode == ImmersiveVr;
}

enum class ReferenceSpaceType : uint8_t {
    Viewer,
    Local,
    LocalFloor,
    BoundedFloor,
    Unbounded,
};

enum class Eye : uint8_t {
    None,
    Left,
    Right,
};

enum class VisibilityState : uint8_t {
    Visible,
    VisibleBlurred,
    Hidden
};

using LayerHandle = int;

#if ENABLE(WEBXR)
#if ENABLE(WEBXR_ANCHORS)
using AnchorIdentifier = WebCore::XRAnchorIdentifier;

enum class AnchorTrackingState : uint8_t {
    Stopped,
    Paused,
    Tracking,
};
#endif
#if ENABLE(WEBXR_HIT_TEST)
using HitTestSource = WebCore::XRHitTestSourceIdentifier;
using TransientInputHitTestSource = WebCore::XRHitTestSourceIdentifier;
#endif
using InputSourceHandle = int;

// https://immersive-web.github.io/webxr/#enumdef-xrhandedness
enum class XRHandedness : uint8_t {
    None,
    Left,
    Right,
};

// https://immersive-web.github.io/webxr/#enumdef-xrtargetraymode
enum class XRTargetRayMode : uint8_t {
    Gaze,
    TrackedPointer,
    Screen,
    TransientPointer,
};

enum class XREnvironmentBlendMode : uint8_t {
    Opaque,
    AlphaBlend,
    Additive
};

// https://immersive-web.github.io/webxr/#feature-descriptor
enum class SessionFeature : uint8_t {
    ReferenceSpaceTypeViewer,
    ReferenceSpaceTypeLocal,
    ReferenceSpaceTypeLocalFloor,
    ReferenceSpaceTypeBoundedFloor,
    ReferenceSpaceTypeUnbounded,
#if ENABLE(WEBXR_ANCHORS)
    Anchors,
#endif
#if ENABLE(WEBXR_HANDS)
    HandTracking,
#endif
#if ENABLE(WEBXR_HIT_TEST)
    HitTest,
#endif
#if ENABLE(WEBXR_PLANE_DETECTION)
    PlaneDetection,
#endif
    WebGPU,
#if ENABLE(WEBXR_LAYERS)
    Layers,
#endif
};

inline SessionFeature sessionFeatureFromReferenceSpaceType(ReferenceSpaceType referenceSpaceType)
{
    switch (referenceSpaceType) {
    case ReferenceSpaceType::Viewer:
        return SessionFeature::ReferenceSpaceTypeViewer;
    case ReferenceSpaceType::Local:
        return SessionFeature::ReferenceSpaceTypeLocal;
    case ReferenceSpaceType::LocalFloor:
        return SessionFeature::ReferenceSpaceTypeLocalFloor;
    case ReferenceSpaceType::BoundedFloor:
        return SessionFeature::ReferenceSpaceTypeBoundedFloor;
    case ReferenceSpaceType::Unbounded:
        return SessionFeature::ReferenceSpaceTypeUnbounded;
    }

    ASSERT_NOT_REACHED();
    return SessionFeature::ReferenceSpaceTypeViewer;
}

inline std::optional<SessionFeature> parseSessionFeatureDescriptor(StringView string)
{
    auto feature = string.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);

    if (equalLettersIgnoringASCIICase(feature, "viewer"_s))
        return SessionFeature::ReferenceSpaceTypeViewer;
    if (equalLettersIgnoringASCIICase(feature, "local"_s))
        return SessionFeature::ReferenceSpaceTypeLocal;
    if (equalLettersIgnoringASCIICase(feature, "local-floor"_s))
        return SessionFeature::ReferenceSpaceTypeLocalFloor;
    if (equalLettersIgnoringASCIICase(feature, "bounded-floor"_s))
        return SessionFeature::ReferenceSpaceTypeBoundedFloor;
    if (equalLettersIgnoringASCIICase(feature, "unbounded"_s))
        return SessionFeature::ReferenceSpaceTypeUnbounded;
#if ENABLE(WEBXR_ANCHORS)
    if (equalLettersIgnoringASCIICase(feature, "anchors"_s))
        return SessionFeature::Anchors;
#endif
#if ENABLE(WEBXR_HANDS)
    if (equalLettersIgnoringASCIICase(feature, "hand-tracking"_s))
        return SessionFeature::HandTracking;
#endif
#if ENABLE(WEBXR_HIT_TEST)
    if (equalLettersIgnoringASCIICase(feature, "hit-test"_s))
        return SessionFeature::HitTest;
#endif
#if ENABLE(WEBXR_PLANE_DETECTION)
    if (equalLettersIgnoringASCIICase(feature, "plane-detection"_s))
        return SessionFeature::PlaneDetection;
#endif
    if (equalLettersIgnoringASCIICase(feature, "webgpu"_s))
        return SessionFeature::WebGPU;
#if ENABLE(WEBXR_LAYERS)
    if (equalLettersIgnoringASCIICase(feature, "layers"_s))
        return SessionFeature::Layers;
#endif
    return std::nullopt;
}

inline String sessionFeatureDescriptor(SessionFeature sessionFeature)
{
    switch (sessionFeature) {
    case SessionFeature::ReferenceSpaceTypeViewer:
        return "viewer"_s;
    case SessionFeature::ReferenceSpaceTypeLocal:
        return "local"_s;
    case SessionFeature::ReferenceSpaceTypeLocalFloor:
        return "local-floor"_s;
    case SessionFeature::ReferenceSpaceTypeBoundedFloor:
        return "bounded-floor"_s;
    case SessionFeature::ReferenceSpaceTypeUnbounded:
        return "unbounded"_s;
#if ENABLE(WEBXR_ANCHORS)
    case SessionFeature::Anchors:
        return "anchors"_s;
#endif
#if ENABLE(WEBXR_HANDS)
    case SessionFeature::HandTracking:
        return "hand-tracking"_s;
#endif
#if ENABLE(WEBXR_HIT_TEST)
    case SessionFeature::HitTest:
        return "hit-test"_s;
#endif
#if ENABLE(WEBXR_PLANE_DETECTION)
    case SessionFeature::PlaneDetection:
        return "plane-detection"_s;
#endif
    case SessionFeature::WebGPU:
        return "webgpu"_s;
#if ENABLE(WEBXR_LAYERS)
    case SessionFeature::Layers:
        return "layers"_s;
#endif
    default:
        ASSERT_NOT_REACHED();
        return ""_s;
    }
}

#if ENABLE(WEBXR_HANDS)

enum class HandJoint : unsigned {
    Wrist = 0,
    ThumbMetacarpal,
    ThumbPhalanxProximal,
    ThumbPhalanxDistal,
    ThumbTip,
    IndexFingerMetacarpal,
    IndexFingerPhalanxProximal,
    IndexFingerPhalanxIntermediate,
    IndexFingerPhalanxDistal,
    IndexFingerTip,
    MiddleFingerMetacarpal,
    MiddleFingerPhalanxProximal,
    MiddleFingerPhalanxIntermediate,
    MiddleFingerPhalanxDistal,
    MiddleFingerTip,
    RingFingerMetacarpal,
    RingFingerPhalanxProximal,
    RingFingerPhalanxIntermediate,
    RingFingerPhalanxDistal,
    RingFingerTip,
    PinkyFingerMetacarpal,
    PinkyFingerPhalanxProximal,
    PinkyFingerPhalanxIntermediate,
    PinkyFingerPhalanxDistal,
    PinkyFingerTip,
    Count
};

#endif

class TrackingAndRenderingClient;

struct DepthRange {
    float near { 0.1f };
    float far { 1000.0f };
};

struct RequestData {
    bool isPassthroughFullyObscured;
    DepthRange depthRange;
    Vector<LayerHandle> activeLayerHandles;
};

struct RateMapDescription {
    WebCore::IntSize screenSize = { 0, 0 };
    Vector<float> horizontalSamplesLeft;
    Vector<float> horizontalSamplesRight;
    // Vertical samples is shared by both horizontalSamples
    Vector<float> verticalSamples;
};

struct LayerInfo {
    LayerHandle handle;
    size_t numImages { 1 };
};


#if ENABLE(WEBXR_HIT_TEST)
struct Ray {
    WebCore::FloatPoint3D origin;
    WebCore::FloatPoint3D direction;
};

enum class InputSourceSpaceType : uint8_t {
    TargetRay,
    Grip,
};

struct InputSourceSpaceInfo {
    InputSourceHandle handle;
    InputSourceSpaceType type;
};

using NativeOriginInformation = Variant<ReferenceSpaceType, InputSourceSpaceInfo>;

struct HitTestOptions {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(HitTestOptions);
    NativeOriginInformation nativeOrigin;
    Vector<WebCore::XRHitTestTrackableType> entityTypes;
    Ray offsetRay;
};
struct TransientInputHitTestOptions {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(TransientInputHitTestOptions);
    String profile;
    Vector<WebCore::XRHitTestTrackableType> entityTypes;
    Ray offsetRay;
};
#endif // ENABLE(WEBXR_HIT_TEST)

#if ENABLE(WEBXR_PLANE_DETECTION)
enum class PlaneOrientation : uint8_t {
    Horizontal,
    Vertical,
};

enum class PlaneSemanticLabel : uint8_t {
    Floor,
    Wall,
    Ceiling,
    Table,
};
#endif

struct FloatQuaternion {
    float x { 0.0f };
    float y { 0.0f };
    float z { 0.0f };
    float w { 1.0f };
};

struct Pose {
    WebCore::FloatPoint3D position;
    FloatQuaternion orientation;
};

#if ENABLE(WEBXR_ANCHORS)
struct AnchorState {
    Pose pose;
    AnchorTrackingState trackingState { AnchorTrackingState::Stopped };
};
#endif

struct FrameData {
    struct Fov {
        // In radians
        float up { 0.0f };
        float down { 0.0f };
        float left { 0.0f };
        float right { 0.0f };
    };

    static constexpr size_t projectionMatrixSize = 16;
    typedef std::array<float, projectionMatrixSize> ProjectionMatrix;

    using Projection = Variant<Fov, ProjectionMatrix, std::nullptr_t>;

    struct View {
        Pose offset;
        Projection projection = { nullptr };
    };

    struct StageParameters {
        int id { 0 };
        Vector<WebCore::FloatPoint> bounds;
    };

    static constexpr auto LayerSetupSizeMax = std::numeric_limits<uint16_t>::max();
    struct LayerSetupData {
        std::array<std::array<uint16_t, 2>, 2> physicalSize;
#if PLATFORM(COCOA)
        std::array<std::array<uint16_t, 2>, 2> actualSize;
#endif
        std::array<WebCore::IntRect, 2> viewports;
        RateMapDescription foveationRateMapDesc;
#if PLATFORM(COCOA)
        MachSendRight completionSyncEvent;
#endif

        WebCore::IntSize physicalSizeForEye(size_t eye) const { return { physicalSize[eye][0], physicalSize[eye][1] }; }
    };

#if OS(ANDROID)
    using ExternalTexture = RefPtr<AHardwareBuffer>;
#else
    struct ExternalTexture {
#if PLATFORM(COCOA)
        MachSendRight handle;
        bool isSharedTexture { false };

        explicit operator bool() const { return !!handle; }
#else
        Vector<WTF::UnixFileDescriptor> fds;
        Vector<uint32_t> strides;
        Vector<uint32_t> offsets;
        uint32_t fourcc;
        uint64_t modifier;

        explicit operator bool() const { return !fds.isEmpty(); }
#endif
    };
#endif

    struct ExternalTextureData {
        uint64_t reusableTextureIndex = 0;
        ExternalTexture colorTexture;
        ExternalTexture depthStencilBuffer;
    };

    struct LayerData {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(LayerData);
        std::optional<LayerSetupData> layerSetup = { std::nullopt };
        uint64_t renderingFrameIndex { 0 };
        std::optional<ExternalTextureData> textureData;
        // FIXME: <rdar://182368025> Is this still necessary?
        bool requestDepth { false };
        bool isForTesting { false };
    };

    struct InputSourceButton {
        bool touched { false };
        bool pressed { false };
        float pressedValue { 0 };
    };

    struct InputSourcePose {
        Pose pose;
        bool isPositionEmulated { false };
    };

#if ENABLE(WEBXR_HANDS)
    struct InputSourceHandJoint {
        InputSourcePose pose;
        float radius { 0 };
    };

    using HandJointsVector = Vector<std::optional<InputSourceHandJoint>>;
#endif

    struct InputSource {
        InputSourceHandle handle { 0 };
        XRHandedness handedness { XRHandedness::None };
        XRTargetRayMode targetRayMode { XRTargetRayMode::Gaze };
        Vector<String> profiles;
        InputSourcePose pointerOrigin;
        std::optional<InputSourcePose> gripOrigin;
        Vector<InputSourceButton> buttons;
        Vector<float> axes;
#if ENABLE(WEBXR_HANDS)
        std::optional<HandJointsVector> handJoints;
#endif
    };

#if ENABLE(WEBXR_HIT_TEST)
    struct HitTestResult {
        Pose pose;
    };
    struct TransientInputHitTestResult {
        InputSourceHandle inputSource;
        Vector<HitTestResult> results;
    };
#endif

#if ENABLE(WEBXR_PLANE_DETECTION)
    struct Plane {
        uint64_t id { 0 };
        Pose pose; // In device's tracking space.
        Vector<WebCore::FloatPoint> polygon;
        std::optional<PlaneOrientation> orientation;
        std::optional<PlaneSemanticLabel> semanticLabel;
    };
#endif

    bool isTrackingValid { false };
    bool isPositionValid { false };
    bool isPositionEmulated { false };
    bool shouldRender { false };
    long predictedDisplayTime { 0 };
    Pose origin;
    std::optional<Pose> floorTransform;
    StageParameters stageParameters;
    Vector<View> views;
    HashMap<LayerHandle, UniqueRef<LayerData>> layers;
#if ENABLE(WEBXR_ANCHORS)
    HashMap<AnchorIdentifier, AnchorState> trackedAnchors;
#endif
#if ENABLE(WEBXR_HIT_TEST)
    HashMap<HitTestSource, Vector<HitTestResult>> hitTestResults;
    HashMap<TransientInputHitTestSource, Vector<TransientInputHitTestResult>> transientInputHitTestResults;
#endif
#if ENABLE(WEBXR_PLANE_DETECTION)
    // nullopt means unchanged since the previous frame (or incomplete data), which is distinct from an empty list meaning no planes.
    std::optional<Vector<Plane>> detectedPlanes;
#endif
    Vector<InputSource> inputSources;
    XREnvironmentBlendMode environmentBlendMode { XREnvironmentBlendMode::Opaque };

    FrameData copy() const;
};

enum class LayerUpdateMode : uint8_t {
    Dynamic,
    Static,
};

#if ENABLE(WEBXR_LAYERS)
enum class CompositionLayerType : uint8_t {
    Quad,
    Equirect,
    Cylinder,
    Cube,
};

enum class LayerLayout : uint8_t {
    Mono,
    Stereo,
    StereoLeftRight,
    StereoTopBottom,
};
#endif

struct DeviceLayer {
    struct LayerView {
        Eye eye { Eye::None };
        WebCore::IntRect viewport;
    };
    LayerHandle handle { 0 };
    bool visible { true };
    Vector<LayerView> views;
#if USE(OPENXR)
    WTF::UnixFileDescriptor fenceFD;
#endif
#if ENABLE(WEBXR_LAYERS)
    bool blendTextureSourceAlpha { false };
    bool forceMonoPresentation { false };
    bool contentUpdated { true };
    struct QuadLayerData {
        WebCore::FloatSize worldSize;
        Pose poseInLocalSpace;
    };
    std::optional<QuadLayerData> quadLayerData;
    struct EquirectLayerData {
        float radius;
        float centralHorizontalAngle;
        float upperVerticalAngle;
        float lowerVerticalAngle;
        Pose poseInLocalSpace;
    };
    std::optional<EquirectLayerData> equirectLayerData;
    struct CylinderLayerData {
        float radius;
        float centralAngle;
        float aspectRatio;
        Pose poseInLocalSpace;
    };
    std::optional<CylinderLayerData> cylinderLayerData;
    struct CubeLayerData {
        // Cube layers are mono and positioned solely by their orientation relative to the layer's space.
        FloatQuaternion orientation;
    };
    std::optional<CubeLayerData> cubeLayerData;
#endif
};

class Device : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<Device> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(Device);
    WTF_MAKE_NONCOPYABLE(Device);
public:
    virtual ~Device() = default;

    using FeatureList = Vector<SessionFeature>;
    bool supports(SessionMode mode) const { return m_supportedFeaturesMap.contains(mode); }
    void setSupportedFeatures(SessionMode mode, const FeatureList& features) { m_supportedFeaturesMap.set(mode, features); }
    FeatureList supportedFeatures(SessionMode mode) const { return m_supportedFeaturesMap.get(mode); }
    void setEnabledFeatures(SessionMode mode, const FeatureList& features) { m_enabledFeaturesMap.set(mode, features); }
    FeatureList enabledFeatures(SessionMode mode) const { return m_enabledFeaturesMap.get(mode); }

    virtual WebCore::IntSize recommendedResolution(SessionMode) { return { 1, 1 }; }
    virtual double minimumNearClipPlane() const { return 0.1; }

    bool supportsOrientationTracking() const { return m_supportsOrientationTracking; }
    bool supportsViewportScaling() const { return m_supportsViewportScaling; }

    // Returns the value that the device's recommended resolution must be multiplied by
    // to yield the device's native framebuffer resolution.
    virtual double nativeFramebufferScalingFactor() const { return 1.0; }
    // Returns the value that the device's recommended resolution must be multiplied by
    // to yield the device's max framebuffer resolution. This resolution can be larger than
    // the native resolution if the device supports supersampling.
    virtual double maxFramebufferScalingFactor() const { return nativeFramebufferScalingFactor(); }

    virtual void initializeTrackingAndRendering(const WebCore::SecurityOriginData&, SessionMode, const FeatureList&, std::optional<WebCore::XRCanvasConfiguration>&&) = 0;
    virtual void shutDownTrackingAndRendering() = 0;
    virtual void didCompleteShutdownTriggeredBySystem() { }
    TrackingAndRenderingClient* trackingAndRenderingClient() const { return m_trackingAndRenderingClient.get(); }
    void setTrackingAndRenderingClient(WeakPtr<TrackingAndRenderingClient>&& client) { m_trackingAndRenderingClient = WTF::move(client); }

    // If this method returns true, that means the device will notify TrackingAndRenderingClient
    // when the platform has completed all steps to shut down the XR session.
    virtual bool supportsSessionShutdownNotification() const { return false; }
    // If this method returns true, that means the device will notify TrackingAndRenderingClient
    // via sessionDidInitializeRendering() once the swapchain dimensions are known.
    virtual bool supportsRenderingInitializationNotification() const { return false; }
    virtual void initializeReferenceSpace(ReferenceSpaceType) = 0;
    virtual std::optional<LayerInfo> createLayerProjection(uint32_t width, uint32_t height, bool alpha) = 0;
#if ENABLE(WEBXR_LAYERS)
    virtual std::optional<LayerInfo> createCompositionLayer(CompositionLayerType, WebCore::IntSize, LayerLayout, LayerUpdateMode) = 0;
#endif
    virtual void deleteLayer(LayerHandle) = 0;

#if ENABLE(WEBXR_ANCHORS)
    virtual void createAnchor(const Pose&, CompletionHandler<void(WebCore::ExceptionOr<AnchorIdentifier>)>&&) = 0;
    virtual void deleteAnchor(AnchorIdentifier) = 0;
#endif
#if ENABLE(WEBXR_HIT_TEST)
    virtual void requestHitTestSource(const HitTestOptions&, CompletionHandler<void(WebCore::ExceptionOr<HitTestSource>)>&&) = 0;
    virtual void deleteHitTestSource(HitTestSource) = 0;
    virtual void requestTransientInputHitTestSource(const TransientInputHitTestOptions&, CompletionHandler<void(WebCore::ExceptionOr<TransientInputHitTestSource>)>&&) = 0;
    virtual void deleteTransientInputHitTestSource(TransientInputHitTestSource) = 0;
#endif

    struct ViewData {
        bool active { false };
        Eye eye { Eye::None };
    };

    virtual Vector<ViewData> views(SessionMode) const = 0;

    using RequestFrameCallback = Function<void(FrameData&&)>;
    virtual void requestFrame(std::optional<RequestData>&&, RequestFrameCallback&&) = 0;
    virtual void submitFrame(Vector<DeviceLayer>&&) { };

#if ENABLE(WEBXR_LAYERS)
    unsigned maxRenderLayers() const { return m_maxRenderLayers; }
#endif

protected:
    Device() = default;

    // https://immersive-web.github.io/webxr/#xr-device-concept
    // Each XR device has a list of enabled features for each XRSessionMode in its list of supported modes,
    // which is a list of feature descriptors which MUST be initially an empty list.
    using FeaturesPerModeMap = HashMap<SessionMode, FeatureList, IntHash<SessionMode>>;
    FeaturesPerModeMap m_enabledFeaturesMap;
    FeaturesPerModeMap m_supportedFeaturesMap;

    bool m_supportsOrientationTracking { false };
    bool m_supportsViewportScaling { false };
    WeakPtr<TrackingAndRenderingClient> m_trackingAndRenderingClient;

#if ENABLE(WEBXR_LAYERS)
    unsigned m_maxRenderLayers { 1 };
#endif
};

using DeviceList = Vector<Ref<Device>>;

class TrackingAndRenderingClient : public AbstractRefCountedAndCanMakeWeakPtr<TrackingAndRenderingClient> {
public:
    virtual ~TrackingAndRenderingClient() = default;

    // This event is used to ensure that initial inputsourceschange events occur after the initial session is resolved.
    // WebxR apps can wait for the input source events before calling requestAnimationFrame.
    // Per-frame input source updates are handled via session.requestAnimationFrame which calls Device::requestFrame.
    virtual void sessionDidInitializeInputSources(Vector<FrameData::InputSource>&&) = 0;
    virtual void sessionDidEnd() = 0;
    virtual void updateSessionVisibilityState(VisibilityState) = 0;
    virtual void sessionDidInitializeRendering(uint32_t /* width */, uint32_t /* height */, uint32_t /* arrayLength */) { }
    // FIXME: handle frame update
};

inline FrameData FrameData::copy() const
{
    PlatformXR::FrameData frameData;
    frameData.isTrackingValid = isTrackingValid;
    frameData.isPositionValid = isPositionValid;
    frameData.isPositionEmulated = isPositionEmulated;
    frameData.shouldRender = shouldRender;
    frameData.predictedDisplayTime = predictedDisplayTime;
    frameData.origin = origin;
    frameData.floorTransform = floorTransform;
    frameData.stageParameters = stageParameters;
    frameData.views = views;
    frameData.inputSources = inputSources;
    frameData.environmentBlendMode = environmentBlendMode;
    return frameData;
}

#endif // ENABLE(WEBXR)

} // namespace PlatformXR
