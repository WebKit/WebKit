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

#import "WebPage.h"
#import "WebPageProxyMessages.h"
#import "WebProcess.h"
#import <WebCore/ModelPlayer.h>
#import <WebCore/ModelPlayerAnimationState.h>
#import <WebCore/ModelPlayerClient.h>
#import <WebCore/ModelPlayerIdentifier.h>
#import <WebCore/NodeIdentifier.h>
#import <WebCore/StageModeOperations.h>
#import <wtf/Compiler.h>
#import <wtf/HashMap.h>

#if ENABLE(SPATIAL_PORTAL)
#import <WebCore/PlatformLayerIdentifier.h>
#import <WebCore/PortalTransform.h>
#import <wtf/RunLoop.h>
#endif

namespace WebKit {

#if ENABLE(GPU_PROCESS) && ENABLE(SPATIAL_PORTAL)
class RemoteImageBufferSetProxy;
#endif

class ModelProcessModelPlayer
    : public WebCore::ModelPlayer
    , public IPC::MessageReceiver {
public:
    static Ref<ModelProcessModelPlayer> create(WebCore::ModelPlayerIdentifier, WebPage&, WebCore::ModelPlayerClient&);
    virtual ~ModelProcessModelPlayer();

    void ref() const final { WebCore::ModelPlayer::ref(); }
    void deref() const final { WebCore::ModelPlayer::deref(); }

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;

    std::optional<WebCore::LayerHostingContextIdentifier> layerHostingContextIdentifier() { return m_layerHostingContextIdentifier; };
    void didUnload();

    void disableUnloadDelayForTesting();

#if ENABLE(SPATIAL_PORTAL)
    void portalInteractionRegionContextsDidChange(WebPage&, WebCore::PlatformLayerIdentifier);
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void volumetricSceneDidChange(WebPage&);
    void volumetricSceneInteractionRegionContextsDidChange(WebPage&);
#endif
#endif

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const { return WebProcess::singleton().sharedPreferencesForWebProcess(); }
    const SharedPreferencesForWebProcess& sharedPreferencesForWebProcessValue() const { return WebProcess::singleton().sharedPreferencesForWebProcessValue(); }

private:
    explicit ModelProcessModelPlayer(WebCore::ModelPlayerIdentifier, WebPage&, WebCore::ModelPlayerClient&);

    WebPage* page() { return m_page.get(); }
    WebCore::ModelPlayerClient* client() { return m_client.get(); }

    template<typename T> void send(T&& message);
    template<typename T, typename C> void sendWithAsyncReply(T&& message, C&& completionHandler);

    bool modelProcessEnabled() const;

    struct NodeAnimationState {
        WebCore::ModelPlayerAnimationState playbackState;
        std::optional<Seconds> pendingCurrentTime;
        std::optional<MonotonicTime> clockTimestampOfLastCurrentTimeSet;
    };
    NodeAnimationState& ensureAnimationState(WebCore::NodeIdentifier) LIFETIME_BOUND;
    NodeAnimationState* animationStateIfExists(WebCore::NodeIdentifier);
    const NodeAnimationState* animationStateIfExists(WebCore::NodeIdentifier) const;

    // Messages
    void didCreateLayer(WebCore::LayerHostingContextIdentifier);
    void didFinishLoading(WebCore::NodeIdentifier, const WebCore::FloatPoint3D&, const WebCore::FloatPoint3D&);
    void didConvertModelData(Ref<WebCore::SharedBuffer>&&, const String& convertedMIMEType);
    void didFailLoading(WebCore::NodeIdentifier);
    void didUpdateEntityTransform(WebCore::NodeIdentifier, const WebCore::TransformationMatrix&);
#if ENABLE(SPATIAL_PORTAL)
    void didUpdatePortalTransform(const WebCore::TransformationMatrix&);
    void didUpdateDisplayedPortalChildren(Vector<WebCore::NodeIdentifier>&&);
    void didUpdateAnchoredPortalChildTransforms(Vector<std::pair<WebCore::NodeIdentifier, WebCore::TransformationMatrix>>&&);
#endif
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void didUpdateVolumetricHitSphere(const WebCore::FloatPoint3D& center, float radius);
#endif
    void didUpdateAnimationPlaybackState(WebCore::NodeIdentifier, bool isPaused, double playbackRate, Seconds duration, Seconds currentTime, MonotonicTime clockTimestamp);
    void didFinishEnvironmentMapLoading(bool succeeded);

    // WebCore::ModelPlayer overrides.
    WebCore::ModelPlayerIdentifier identifier() const final { return m_id; }
    std::optional<WebCore::ModelPlayerAnimationState> currentAnimationState(WebCore::NodeIdentifier) const final;
    std::optional<std::unique_ptr<WebCore::ModelPlayerTransformState>> currentTransformState(WebCore::NodeIdentifier) const final;
    void load(WebCore::NodeIdentifier, WebCore::Model&, WebCore::LayoutSize, bool) final;
    void unload(WebCore::NodeIdentifier) final;
    void reload(WebCore::NodeIdentifier, WebCore::Model&, WebCore::LayoutSize, WebCore::ModelPlayerAnimationState&, std::unique_ptr<WebCore::ModelPlayerTransformState>&&) final;
    void visibilityStateDidChange() final;
    void sizeDidChange(WebCore::LayoutSize) final;
    void configureGraphicsLayer(WebCore::GraphicsLayer&, WebCore::ModelPlayerGraphicsLayerConfiguration&&) final;
    void handleMouseDown(const WebCore::LayoutPoint&, MonotonicTime) final;
    void handleMouseMove(const WebCore::LayoutPoint&, MonotonicTime) final;
    void handleMouseUp(const WebCore::LayoutPoint&, MonotonicTime) final;
    std::optional<WebCore::FloatPoint3D> boundingBoxCenter(WebCore::NodeIdentifier) const final;
    std::optional<WebCore::FloatPoint3D> boundingBoxExtents(WebCore::NodeIdentifier) const final;
    std::optional<WebCore::TransformationMatrix> entityTransform(WebCore::NodeIdentifier) const final;
    void setEntityTransform(WebCore::NodeIdentifier, WebCore::TransformationMatrix) final;
#if ENABLE(SPATIAL_PORTAL)
    void setModelHidden(WebCore::NodeIdentifier, bool hidden) final;
#endif
    bool supportsTransform(WebCore::TransformationMatrix) final;
    void enterFullscreen() final;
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
    void setEnvironmentMap(Ref<WebCore::SharedBuffer>&& data, const URL& sourceURL) final;
    String environmentMapForTesting() const final;
#if ENABLE(SPATIAL_PORTAL)
    void disableEnvironmentMap() final;
    void enableSystemEnvironmentMap() final;
#endif
    void setHasPortal(bool) final;
#if ENABLE(SPATIAL_PORTAL)
    void configurePortalSelectionLayers(WebCore::GraphicsLayer* selectionLayer, WebCore::GraphicsLayer* selectionMaskLayer) final;
    void setSelectedPortalPromotedChild(std::optional<WebCore::NodeIdentifier>) final;
    void setPortalHostedLayerSelections(Vector<WebCore::PortalHostedLayerSelection>&&) final;
    void updatePortalSelectionMaskState();
    void setPortalTransform(const WebCore::UsedPortalTransform&) final;
    void setPortalAction(WebCore::PortalActionKind) final;
    void setAnchor(WebCore::NodeIdentifier, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement) final;
    void setPortalPromotedChildren(const Vector<WebCore::PortalPromotedChild>&) final;
    void portalPromotedChildDidPaint() final;
    bool hostsPortalPromotedChild(WebCore::NodeIdentifier) const final;
    void setPromotedChildAnchor(WebCore::NodeIdentifier rootNodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement) final;
    std::optional<WebCore::TransformationMatrix> anchoredPromotedChildTransform(WebCore::NodeIdentifier rootNodeID) const final;

    // The model process draws each hosted layer of a promoted child from that layer's front buffer.
    struct PortalHostedLayerContentsState {
        PortalHostedLayerContentsState();
        PortalHostedLayerContentsState(PortalHostedLayerContentsState&&);
        PortalHostedLayerContentsState& operator=(PortalHostedLayerContentsState&&);
        ~PortalHostedLayerContentsState();

#if ENABLE(GPU_PROCESS)
        void setSharedBufferSet(RefPtr<RemoteImageBufferSetProxy>&&);
        RefPtr<RemoteImageBufferSetProxy> sharedBufferSet;
#endif
        bool needsUpdate { true };
        bool isRequestPending { false };
    };

    using PortalHostedLayerKey = std::pair<WebCore::NodeIdentifier, uint8_t>;

    void resolvePortalHostedLayers();
    void updatePortalHostedLayerContents();
    void didUpdatePortalHostedLayerContents(WebCore::NodeIdentifier, WebCore::PortalHostedLayerKind, bool didUpdate);
    void setDisplayedPortalChildren(Vector<WebCore::NodeIdentifier>&&);
    void sendPortalInteractionRegionContexts();
    bool hasPendingPortalWork() const;
    void startPortalFrameTimerIfNeeded();
    void portalFrameTimerFired();
#endif
    void setStageMode(WebCore::StageModeOperation) final;
    void beginStageModeTransform(const WebCore::TransformationMatrix&) final;
    void updateStageModeTransform(const WebCore::TransformationMatrix&) final;
    void endStageModeInteraction() final;
    void animateModelToFitPortal(CompletionHandler<void(bool)>&&) final;
    void resetModelTransformAfterDrag() final;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void ensureImmersivePresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&&) final;
    void exitImmersivePresentation(CompletionHandler<void()>&&) final;
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void enterVolumetricPresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&&) final;
    void exitVolumetricPresentation() final;
    void updateVolumetricPresentationSize(const WebCore::FloatSize&) final;
#endif

    void sceneGraphAsTextForTesting(std::optional<WebCore::NodeIdentifier> rootNode, Vector<std::pair<WebCore::NodeIdentifier, String>>&& modelLabels, const WebCore::ModelSceneGraphAsTextOptions&, CompletionHandler<void(String&&)>&&) final;
    void layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&&) final;

    WebCore::ModelPlayerIdentifier m_id;
    WeakPtr<WebPage> m_page;
    WeakPtr<WebCore::ModelPlayerClient> m_client;

    std::optional<WebCore::LayerHostingContextIdentifier> m_layerHostingContextIdentifier;
#if ENABLE(SPATIAL_PORTAL)
    std::optional<WebCore::PlatformLayerIdentifier> m_modelLayerIdentifier;
    bool m_hasSentPortalInteractionRegionContexts { false };
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    WebCore::FloatSize m_lastLayoutSize;
#endif
#endif

    std::optional<WebCore::TransformationMatrix> m_entityTransform;
    std::optional<WebCore::FloatPoint3D> m_boundingBoxCenter;
    std::optional<WebCore::FloatPoint3D> m_boundingBoxExtents;
    bool m_hasPortal { true };
    WebCore::EnvironmentMapKind m_environmentMapKind { WebCore::EnvironmentMapKind::Default };
    URL m_environmentMapURL;
#if ENABLE(SPATIAL_PORTAL)
    WebCore::UsedPortalTransform m_portalTransform;
    WebCore::PortalActionKind m_portalAction { WebCore::PortalActionKind::None };
    Vector<WebCore::PortalPromotedChild> m_portalPromotedChildren;
    Vector<WebCore::PortalHostedLayer> m_portalHostedLayers;
    HashMap<PortalHostedLayerKey, PortalHostedLayerContentsState> m_portalHostedLayerContents;
    Vector<WebCore::NodeIdentifier> m_displayedPortalChildren;
    HashMap<WebCore::NodeIdentifier, WebCore::TransformationMatrix> m_anchoredPortalChildTransforms;
    WeakPtr<WebCore::GraphicsLayer> m_portalSelectionLayer;
    WeakPtr<WebCore::GraphicsLayer> m_portalSelectionMaskLayer;
    std::optional<WebCore::NodeIdentifier> m_selectedPortalChildRootNodeID;
    Vector<WebCore::PortalHostedLayerSelection> m_portalHostedLayerSelections;
    RunLoop::Timer m_portalFrameTimer;
    unsigned m_portalFrameRetries { 0 };
    bool m_portalHostedLayersNeedResolution { false };
#endif
    WebCore::StageModeOperation m_stageModeOperation { WebCore::StageModeOperation::None };
    HashMap<WebCore::NodeIdentifier, NodeAnimationState> m_animationStates;
    SharedPreferencesForWebProcess m_sharedPreferencesForWebProcess;
};

}

#endif // ENABLE(MODEL_PROCESS)
