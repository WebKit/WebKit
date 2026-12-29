/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(MODEL_PROCESS)

#include "Connection.h"
#include "CoreRESPI.h"
#include "LayerHostingContext.h"
#include "MessageReceiver.h"
#include "SharedPreferencesForWebProcess.h"
#if HAVE(CORE_RE)
#include <WebKitAdditions/REModelLoaderClient.h>
#include <WebKitAdditions/REPtr.h>
#else
#include <wtf/RefCounted.h>
#include <wtf/RetainPtr.h>
#include <wtf/WeakPtr.h>

OBJC_CLASS WKRKEntity;

namespace WebCore {

class ResourceError;

class REModelLoader : public RefCounted<REModelLoader> {
public:
    virtual ~REModelLoader() = default;
    virtual void cancel() = 0;
};

class REModel : public RefCounted<REModel> {
public:
    virtual ~REModel() = default;
    virtual RetainPtr<WKRKEntity> rootRKEntity() const { return nil; }
};

class REModelLoaderClient : public CanMakeWeakPtr<REModelLoaderClient> {
public:
    virtual ~REModelLoaderClient() = default;
    virtual void didFinishLoading(REModelLoader&, Ref<REModel>) = 0;
    virtual void didFailLoading(REModelLoader&, const ResourceError&) = 0;
};

}
#endif
#include <WebCore/Color.h>
#include <WebCore/FloatPoint3D.h>
#include <WebCore/FloatSize.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/LayoutSize.h>
#include <WebCore/ModelPlayer.h>
#include <WebCore/ModelPlayerAnimationState.h>
#include <WebCore/ModelPlayerIdentifier.h>
#include <WebCore/ModelPresentationMode.h>
#include <WebCore/NodeIdentifier.h>
#include <WebCore/StageModeOperations.h>
#include <WebCore/TransformationMatrix.h>
#if ENABLE(SPATIAL_PORTAL)
#include "ImageBufferSetIdentifier.h"
#include "RemoteRenderingBackendIdentifier.h"
#include <wtf/UUID.h>
#endif
#include <simd/simd.h>
#include <wtf/HashMap.h>
#include <wtf/Markable.h>
#include <wtf/RefPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueRef.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

OBJC_CLASS CALayer;
OBJC_CLASS CALayerHost;
OBJC_CLASS WKModelProcessModelLayer;
OBJC_CLASS WKModelProcessModelPlayerProxyObjCAdapter;
OBJC_CLASS WKRKEntity;
OBJC_CLASS WKStageModeInteractionDriver;

namespace WebCore {
class IOSurface;
class Model;
class REModel;
class REModelLoader;
}

namespace WebKit {

class ModelProcessModelPlayerManagerProxy;

class ModelProcessModelPlayerProxy final
    : public WebCore::ModelPlayer
    , public WebCore::REModelLoaderClient
    , private IPC::MessageReceiver {
    WTF_MAKE_TZONE_ALLOCATED(ModelProcessModelPlayerProxy);
public:
    static Ref<ModelProcessModelPlayerProxy> create(ModelProcessModelPlayerManagerProxy&, WebCore::ModelPlayerIdentifier, Ref<IPC::Connection>&&, const std::optional<String>&, std::optional<int>, std::optional<int>);
    ~ModelProcessModelPlayerProxy();

    void ref() const final { WebCore::ModelPlayer::ref(); }
    void deref() const final { WebCore::ModelPlayer::deref(); }

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const;

    void invalidate();
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;
    template<typename T> void send(T&& message);

    void unloadModelTimerFired();
    void updateTransformAfterLayout();
    void updateOpacity();
    void animationPlaybackStateDidUpdate(WKRKEntity *);

    // Messages
    void createLayer();
    void loadModel(WebCore::NodeIdentifier, Ref<WebCore::Model>&&, WebCore::LayoutSize, bool);
    void unloadModel(WebCore::NodeIdentifier);
    void reloadModel(WebCore::NodeIdentifier, Ref<WebCore::Model>&&, WebCore::LayoutSize, std::optional<WebCore::TransformationMatrix> transformToRestore, std::optional<WebCore::ModelPlayerAnimationState> animationStateToRestore);
    void modelVisibilityDidChange(bool isVisible);

    // WebCore::REModelLoaderClient overrides.
    void didFinishLoading(WebCore::REModelLoader&, Ref<WebCore::REModel>) final;
    void didFailLoading(WebCore::REModelLoader&, const WebCore::ResourceError&) final;

    // WebCore::ModelPlayer overrides.
    WebCore::ModelPlayerIdentifier identifier() const final { return m_id; }
    void load(WebCore::NodeIdentifier, WebCore::Model&, WebCore::LayoutSize, bool) final;
    void sizeDidChange(WebCore::LayoutSize) final;
    void configureGraphicsLayer(WebCore::GraphicsLayer&, WebCore::ModelPlayerGraphicsLayerConfiguration&&) final;
    void setEntityTransform(WebCore::NodeIdentifier, WebCore::TransformationMatrix) final;
#if ENABLE(SPATIAL_PORTAL)
    void setModelHidden(WebCore::NodeIdentifier, bool hidden);
#endif
    void enterFullscreen() final;
    bool supportsMouseInteraction() final;
    bool supportsDragging() final;
    void setInteractionEnabled(bool) final;
    void handleMouseDown(const WebCore::LayoutPoint&, MonotonicTime) final;
    void handleMouseMove(const WebCore::LayoutPoint&, MonotonicTime) final;
    void handleMouseUp(const WebCore::LayoutPoint&, MonotonicTime) final;
    void getCamera(CompletionHandler<void(std::optional<WebCore::HTMLModelElementCamera>&&)>&&) final;
    void setCamera(WebCore::HTMLModelElementCamera, CompletionHandler<void(bool success)>&&) final;
    void isPlayingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&&) final;
    void setAnimationIsPlaying(WebCore::NodeIdentifier, bool, CompletionHandler<void(bool success)>&&) final;
    void isLoopingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&&) final;
    void setIsLoopingAnimation(WebCore::NodeIdentifier, bool, CompletionHandler<void(bool success)>&&) final;
    void animationDuration(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&&) final;
    void animationCurrentTime(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&&) final;
    void setAnimationCurrentTime(WebCore::NodeIdentifier, Seconds, CompletionHandler<void(bool success)>&&) final;
    WebCore::ModelPlayerAccessibilityChildren accessibilityChildren() final;
    void setAutoplay(WebCore::NodeIdentifier, bool) final;
    void setLoop(WebCore::NodeIdentifier, bool) final;
    void setPlaybackRate(WebCore::NodeIdentifier, double, CompletionHandler<void(double effectivePlaybackRate)>&&) final;
    double duration(WebCore::NodeIdentifier) const final;
    bool paused(WebCore::NodeIdentifier) const final;
    void setPaused(WebCore::NodeIdentifier, bool, CompletionHandler<void(bool succeeded)>&&) final;
    Seconds currentTime(WebCore::NodeIdentifier) const final;
    void setCurrentTime(WebCore::NodeIdentifier, Seconds, CompletionHandler<void()>&&) final;
    void setEnvironmentMapData(Ref<WebCore::SharedBuffer>&&);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP) && ENABLE(SPATIAL_PORTAL)
    void disableEnvironmentMap() final;
    void enableSystemEnvironmentMap() final;
#endif
    void setHasPortal(bool) final;
#if ENABLE(SPATIAL_PORTAL)
    void setPortalTransform(const WebCore::UsedPortalTransform&) final;
    void setPortalAction(WebCore::PortalActionKind) final;
    void setAnchor(WebCore::NodeIdentifier, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement) final;
    void setPortalHostedLayers(Vector<WebCore::PortalHostedLayer>&&);
    void updatePortalHostedLayerContents(WebCore::NodeIdentifier, WebCore::PortalHostedLayerKind, RemoteRenderingBackendIdentifier, ImageBufferSetIdentifier, WTF::UUID externalReadToken, CompletionHandler<void(bool)>&&);
    void setPortalHostedLayerSelections(Vector<WebCore::PortalHostedLayerSelection>&&);
    void setPortalInteractionRegionContexts(Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&&);
    void setPromotedChildAnchor(WebCore::NodeIdentifier rootNodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement);
#endif
    void setStageMode(WebCore::StageModeOperation) final;
    void beginStageModeTransform(const WebCore::TransformationMatrix&) final;
    void updateStageModeTransform(const WebCore::TransformationMatrix&) final;
    void endStageModeInteraction() final;
    void resetModelTransformAfterDrag() final;
    void stageModeInteractionDidUpdateModel();
    void animateModelToFitPortal(CompletionHandler<void(bool)>&&) final;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void ensureImmersivePresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&&) final;
    void exitImmersivePresentation(CompletionHandler<void()>&&) final;
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void enterVolumetricPresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&&) final;
    void exitVolumetricPresentation() final;
    void updateVolumetricPresentationSize(const WebCore::FloatSize&) final;
#endif

    USING_CAN_MAKE_WEAKPTR(WebCore::REModelLoaderClient);

    void disableUnloadDelayForTesting() { m_unloadDelayDisabledForTesting = true; }
    void sceneGraphAsTextForTesting(std::optional<WebCore::NodeIdentifier> rootNode, Vector<std::pair<WebCore::NodeIdentifier, String>>&& modelLabels, const WebCore::ModelSceneGraphAsTextOptions&, CompletionHandler<void(String&&)>&&) final;
    void layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&&) final;
    static uint64_t objectCountForTesting() { return gObjectCountForTesting; }

#if ENABLE(SPATIAL_PORTAL)
    static constexpr size_t maximumSelectionHighlightRects = 4096;
#endif

private:
    ModelProcessModelPlayerProxy(ModelProcessModelPlayerManagerProxy&, WebCore::ModelPlayerIdentifier, Ref<IPC::Connection>&&, const std::optional<String>&, std::optional<int>, std::optional<int>);

    struct TrackedModel {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(TrackedModel);

        RefPtr<WebCore::REModelLoader> loader;
        RetainPtr<WKRKEntity> entity;
        simd_float3 originalEntityScale { simd_make_float3(1, 1, 1) };
        simd_float3 originalBoundingBoxCenter { simd_make_float3(0, 0, 0) };
        simd_float3 originalBoundingBoxExtents { simd_make_float3(0, 0, 0) };

        bool autoplay { false };
        bool loop { false };
        double playbackRate { 1.0 };
        std::optional<WebCore::ModelPlayerAnimationState> animationStateToRestore;
#if ENABLE(SPATIAL_PORTAL)
        // Set from CSS or the entityTransform attribute. Stored rather than applied directly because it can arrive
        // before the entity exists, and has to be recomposed whenever the container's scale changes.
        simd_float4x4 childTransform { matrix_identity_float4x4 };

        // Kept for the same reason. A hidden model's entity is disabled, so it is not drawn and takes no hit events.
        bool isHidden { false };

        std::optional<WebCore::NodeIdentifier> anchorNode;
        String anchorPlacement;
        RetainPtr<WKRKEntity> anchorPlacementEntity;
        simd_quatf anchorCorrection = simd_quaternion(0.0f, simd_make_float3(1, 0, 0));
#endif
    };
    using TrackedModelMap = HashMap<WebCore::NodeIdentifier, UniqueRef<TrackedModel>>;

    struct MergedBounds {
        simd_float3 extents { simd_make_float3(0, 0, 0) };
        simd_float3 center { simd_make_float3(0, 0, 0) };
        float boundingRadius { 0 };
    };

    RESRT modelStandardizedTransformSRT(RESRT originalSRT) const;
    RESRT modelLocalizedTransformSRT(RESRT originalSRT) const;
    std::optional<MergedBounds> computeMergedBounds() const;
    void computeTransform(bool);
    void applyPresentationTransform();
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    static std::optional<RESRT> computeVolumetricFitSRT(WebCore::FloatSize volumeSizeInMeters, const MergedBounds&, simd_quatf currentModelRotation);
    void applyVolumetricPresentationTransform();
    void updateVolumetricHitSphere();
    bool isPortalPresentedVolumetrically() const;
    bool usesVolumetricFit() const;
    void setGroundingShadowsEnabled(bool);
#endif
#if ENABLE(SPATIAL_PORTAL)
    enum class TranslationUnits : bool { Rendering, Reporting };
    simd_float4x4 contentTransformMatrix(TranslationUnits) const;
#endif
    using EnvironmentMapKind = WebCore::EnvironmentMapKind;

    void updateTransform();
    void applyEnvironmentMapDataAndRelease(CompletionHandler<void()>&&);
    void applyStageModeOperationToDriver();
    bool stageModeInteractionInProgress() const;
    WebCore::StageModeOperation effectiveStageModeOperation() const;
    void updateTransformSRT();
    void notifyModelPlayerOfTransformChange();
#if ENABLE(SPATIAL_PORTAL)
    RESRT childEntityTransformSRT(const TrackedModel&) const;
    float anchorPlacementScale(const TrackedModel&) const;
    void updateAnchorParenting();
    void updatePortalSceneLayerGeometry();
    void updateDisplayedPortalChildren();
    void updatePortalSelectionOverlayLayers();
    void updatePortalChildAnchoring();
    void updatePortalSceneLayerHierarchy();
    void updateAnchoredPortalChildTransforms();
#endif
    void applyDefaultIBL();
    void removeIBL();
    RetainPtr<WKRKEntity> environmentMapTargetEntity() const;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void updateLightingForPresentationMode();
#endif
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void setPresentationMode(WebCore::ModelPresentationMode);
#endif
    bool isPresentedInline() const
    {
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        return m_presentationMode == WebCore::ModelPresentationMode::Inline;
#else
        return true;
#endif
    }
    bool isImmersive() const
    {
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
        return m_presentationMode == WebCore::ModelPresentationMode::Immersive;
#else
        return false;
#endif
    }
    void updateForCurrentStageMode();
    void setUpLoadedEntity(WebCore::NodeIdentifier, WKRKEntity *);
    simd_float3 reportingModelScale() const;
    void clearReportingModelIfNeeded(WebCore::NodeIdentifier);
    TrackedModel& ensureTrackedModel(WebCore::NodeIdentifier) LIFETIME_BOUND;
#if ENABLE(SPATIAL_PORTAL)
    void applyModelHidden(TrackedModel&);
#endif
    TrackedModel* trackedModel(WebCore::NodeIdentifier);
    const TrackedModel* trackedModel(WebCore::NodeIdentifier) const;
    TrackedModelMap::iterator findTrackedModelForLoader(const WebCore::REModelLoader&);
    TrackedModelMap::iterator findTrackedModelForEntity(WKRKEntity *);
    RetainPtr<WKRKEntity> entityForNode(WebCore::NodeIdentifier) const;
    void cancelAllLoaders();
#if HAVE(CORE_RE)
    void ensurePortalEntityHierarchy();
    void parentToContainer(WKRKEntity *);
#endif
    std::optional<WebCore::LayerHostingContextIdentifier> layerHostingContextIdentifier();
    int entityMemoryLimit(bool) const;

    WebCore::ModelPlayerIdentifier m_id;
    Markable<WebCore::NodeIdentifier> m_nodeID;
    bool m_isVisible { true };
    const Ref<IPC::Connection> m_webProcessConnection;
    WeakPtr<ModelProcessModelPlayerManagerProxy> m_manager;

    std::unique_ptr<LayerHostingContext> m_layerHostingContext;
    RetainPtr<WKModelProcessModelLayer> m_layer;

    TrackedModelMap m_trackedModels;

    // FIXME: rdar://182292380 - The first model loaded; it receives the portal's environment map.
    RetainPtr<WKRKEntity> m_modelRKEntity;
#if HAVE(CORE_RE)
    REPtr<RESceneRef> m_scene;
    REPtr<REEntityRef> m_hostingEntity;
    REPtr<REEntityRef> m_containerEntity;
    RetainPtr<WKRKEntity> m_containerEntityWrapper;
#endif
    const RetainPtr<WKModelProcessModelPlayerProxyObjCAdapter> m_objCAdapter;

    float m_pitch { 0 };

    RESRT m_transformSRT { RESRTIdentity() }; // SRT=Scaling/Rotation/Translation. This is stricter than a WebCore::TransformationMatrix.
    bool m_transformNeedsUpdateAfterNextLayout { false };
    bool m_entityTransformSetByScript { false };

    RefPtr<WebCore::SharedBuffer> m_transientEnvironmentMapData;
    EnvironmentMapKind m_environmentMapKind { EnvironmentMapKind::Default };
    bool m_hasPortal { true };
#if ENABLE(SPATIAL_PORTAL)
    WebCore::UsedPortalTransform m_portalTransform;
    WebCore::PortalActionKind m_portalAction { WebCore::PortalActionKind::None };
    bool m_isSpatialPortal { false };

    // Ends the use of a front buffer that a portal scene layer showed.
    struct PortalSceneLayerContentsDeleter {
        void operator()(WebCore::IOSurface*) const;
    };

    // A layer of a promoted child, drawn in the portal scene as a separated layer that shows its front buffer.
    struct PortalSceneLayer {
        WebCore::PortalHostedLayer hostedLayer;
        RetainPtr<CALayer> layer;
        // The front buffer the layer shows, kept in use so that the GPU process paints later frames into another one.
        std::unique_ptr<WebCore::IOSurface, PortalSceneLayerContentsDeleter> contents;
        RetainPtr<CALayer> videoHostLayer;
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
        RetainPtr<CALayerHost> interactionRegionsHost;
#endif
        Markable<IPC::Connection::UniqueID> gpuConnectionID;
        Markable<ImageBufferSetIdentifier> bufferSetID;
        uint64_t bufferIdentifier { 0 };
    };
    PortalSceneLayer* portalSceneLayer(WebCore::NodeIdentifier, WebCore::PortalHostedLayerKind);
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    void updateInteractionRegionsHost(PortalSceneLayer&);
#endif
    Vector<PortalSceneLayer> m_portalSceneLayers;
    RetainPtr<CALayer> m_portalSceneLayerContainer;
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    HashMap<WebCore::NodeIdentifier, LayerHostingContextID> m_portalInteractionRegionContexts;
#endif

    struct AnchoredPortalChild {
        std::optional<WebCore::NodeIdentifier> anchorNode;
        String placement;
        RetainPtr<CALayer> groupLayer;
        RetainPtr<WKRKEntity> groupEntity;
        RetainPtr<WKRKEntity> placementEntity;
        simd_quatf correction { simd_quaternion(0.0f, simd_make_float3(1, 0, 0)) };
        bool isAttached { false };
    };
    HashMap<WebCore::NodeIdentifier, AnchoredPortalChild> m_anchoredPortalChildren;
    HashMap<WebCore::NodeIdentifier, WebCore::PortalHostedLayerSelection> m_portalLayerSelections;
    Vector<std::pair<WebCore::NodeIdentifier, WebCore::TransformationMatrix>> m_lastSentAnchoredPortalChildTransforms;
    Vector<WebCore::NodeIdentifier> m_displayedPortalChildren;
#endif

    // For interactions
    RetainPtr<WKStageModeInteractionDriver> m_stageModeInteractionDriver;
    WebCore::StageModeOperation m_stageModeOperation { WebCore::StageModeOperation::None };

    std::optional<String> m_attributionTaskID;
    std::optional<int> m_debugEntityMemoryLimit;
    std::optional<int> m_debugImmersiveEntityMemoryLimit;
    std::optional<WebCore::TransformationMatrix> m_entityTransformToRestore;
    RunLoop::Timer m_unloadModelTimer;

    // For testing
    bool m_unloadDelayDisabledForTesting { false };
    static uint64_t gObjectCountForTesting;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    WebCore::ModelPresentationMode m_presentationMode { WebCore::ModelPresentationMode::Inline };
#endif

    WebCore::LayoutSize m_layoutSize { };

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    WebCore::FloatSize m_volumeSizeInMeters;
    std::optional<std::pair<WebCore::FloatPoint3D, float>> m_lastSentVolumetricHitSphere;
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    RefPtr<WebCore::Model> m_currentModel;
    RefPtr<WebCore::SharedBuffer> m_persistedEnvironmentMapData;
    std::optional<int> m_loadedEntityMemoryLimit;
    Vector<CompletionHandler<void(bool)>> m_modelLoadedCallbacks;

    void triggerModelLoadedCallbacks(bool);
    void ensureModelLoaded(CompletionHandler<void(bool)>&&);
    void teardownEntity();
    void captureStateForReload();
#endif
};

} // namespace WebKit

#endif // ENABLE(MODEL_PROCESS)
