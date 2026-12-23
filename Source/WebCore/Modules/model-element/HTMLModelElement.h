/*
 * Copyright (C) 2020-2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <wtf/Platform.h>

#if ENABLE(MODEL_ELEMENT)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/CachedRawResource.h>
#include <WebCore/CachedRawResourceClient.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/EventLoop.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/HTMLModelElementCamera.h>
#include <WebCore/IDLTypes.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/ModelPlayer.h>
#include <WebCore/ModelPlayerClient.h>
#include <WebCore/PlatformLayer.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/PortalInteractionGesture.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/VisibilityChangeClient.h>
#include <wtf/UniqueRef.h>

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include <WebCore/ModelPresentationMode.h>
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#include <WebCore/ImmersiveElement.h>
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
#include <WebCore/StageModeOperations.h>
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
#include <WebCore/PlatformDynamicRangeLimit.h>
#endif

namespace WebCore {

class CachedResourceRequest;
class Color;
class DOMMatrixReadOnly;
class DOMPointReadOnly;
class EnvironmentMapLoader;
class Event;
class Exception;
class FloatPoint;
class FloatRect;
class GraphicsContext;
class GraphicsLayer;
class LayoutPoint;
class LayoutSize;
class Model;
class ModelPlayerProvider;
class MouseRelatedEvent;

#if ENABLE(SPATIAL_PORTAL)
class SpatialPortalController;
#endif

template<typename IDLType> class DOMPromiseDeferred;
template<typename IDLType> class DOMPromiseProxy;
template<typename IDLType> class DOMPromiseProxyWithResolveCallback;
template<typename> class ExceptionOr;

class HTMLModelElementEventListener;
class HTMLModelElement final : public HTMLElement, private CachedRawResourceClient, public ModelPlayerClient, public ActiveDOMObject, public VisibilityChangeClient
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    , public ImmersiveElement
#endif
{
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLModelElement);
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    friend class ElementVolumetricScene;
#endif
public:
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    using GCWeakPtrBases = GCWeakPtrBaseList<CachedResourceClient, ModelPlayerClient, ContextDestructionObserver, VisibilityChangeClient, ImmersiveElement>;
#else
    using GCWeakPtrBases = GCWeakPtrBaseList<CachedResourceClient, ModelPlayerClient, ContextDestructionObserver, VisibilityChangeClient>;
#endif
    friend struct GCWeakPtrBaseAccess;
    USING_CAN_MAKE_WEAKPTR(HTMLElement);

    static HTMLModelElement& create(const QualifiedName&, Document&);
    virtual ~HTMLModelElement();

    // ActiveDOMObject.
    void ref() const final { }
    void deref() const final { }
    JSC::JSCell* gcCellForActiveDOMObject() const final { return gcCell(static_cast<const Node&>(*this)); }

    // VisibilityChangeClient.
    void visibilityStateChanged() final;

    void sourcesChanged();
    const URL& currentSrc() const LIFETIME_BOUND { return m_sourceURL; }
    bool complete() const { return m_dataComplete; }

    void configureGraphicsLayer(GraphicsLayer&, Color backgroundColor);

#if ENABLE(SPATIAL_PORTAL)
    void didFinishLoadingInsidePortal();
    void didFailLoadingInsidePortal(const ResourceError&);
    void didUpdateEntityTransformInsidePortal(const TransformationMatrix&);
    void spatialPortalContextDidChange();
    WEBCORE_EXPORT SpatialPortalController* lastRegisteredPortalController() const;
#endif

    std::optional<PlatformLayerIdentifier> layerID() const;

    // MARK: DOM Functions and Attributes

    using ReadyPromise = DOMPromiseProxyWithResolveCallback<IDLGCInterface<HTMLModelElement>>;
    ReadyPromise& ready() LIFETIME_BOUND { return m_readyPromise.get(); }

    NODELETE WEBCORE_EXPORT RefPtr<Model> model() const;

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    const DOMMatrixReadOnly& entityTransform() const;
    ExceptionOr<void> setEntityTransform(const DOMMatrixReadOnly&);
#endif

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    const DOMPointReadOnly& boundingBoxCenter() const;
    const DOMPointReadOnly& boundingBoxExtents() const;
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    using EnvironmentMapPromise = DOMPromiseProxy<IDLUndefined>;
    EnvironmentMapPromise& environmentMapReady() LIFETIME_BOUND { return m_environmentMapReadyPromise.get(); }

    const URL& environmentMap() const;
#if ENABLE(SPATIAL_PORTAL)
    void environmentMapStyleDidChange();
#endif
    WEBCORE_EXPORT String effectiveEnvironmentMapForTesting() const;
#endif

    void enterFullscreen();

    using CameraPromise = DOMPromiseDeferred<IDLDictionary<HTMLModelElementCamera>>;
    void getCamera(CameraPromise&&);
    void setCamera(HTMLModelElementCamera, DOMPromiseDeferred<void>&&);

    using IsPlayingAnimationPromise = DOMPromiseDeferred<IDLBoolean>;
    void isPlayingAnimation(IsPlayingAnimationPromise&&);
    void playAnimation(DOMPromiseDeferred<void>&&);
    void pauseAnimation(DOMPromiseDeferred<void>&&);

    using IsLoopingAnimationPromise = DOMPromiseDeferred<IDLBoolean>;
    void isLoopingAnimation(IsLoopingAnimationPromise&&);
    void setIsLoopingAnimation(bool, DOMPromiseDeferred<void>&&);

    using DurationPromise = DOMPromiseDeferred<IDLDouble>;
    void animationDuration(DurationPromise&&);
    using CurrentTimePromise = DOMPromiseDeferred<IDLDouble>;
    void animationCurrentTime(CurrentTimePromise&&);
    void setAnimationCurrentTime(double, DOMPromiseDeferred<void>&&);

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void requestImmersive(DOMPromiseDeferred<void>&&);
    std::optional<LayerHostingContextIdentifier> immersiveContextID() const { return m_immersiveContextID; }
#endif

    NODELETE WEBCORE_EXPORT bool supportsDragging() const;
    bool isDraggableIgnoringAttributes() const final;

    WEBCORE_EXPORT bool isInteractive() const;

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    double playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(double);
    double duration() const;
    bool paused() const;
    void play(DOMPromiseDeferred<void>&&);
    void pause(DOMPromiseDeferred<void>&&);
    void setPaused(bool, DOMPromiseDeferred<void>&&);
    double currentTime() const;
    void setCurrentTime(double);
    void applyInitialAnimationState(ModelPlayer&);
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    bool canSetEntityTransform() const;
#endif
#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)
    WEBCORE_EXPORT bool supportsStageModeInteraction() const;
    WEBCORE_EXPORT void beginStageModeTransform(const TransformationMatrix&);
    WEBCORE_EXPORT void updateStageModeTransform(const TransformationMatrix&);
    WEBCORE_EXPORT void endStageModeInteraction();
    WEBCORE_EXPORT void tryAnimateModelToFitPortal(bool handledDrag, CompletionHandler<void(bool)>&&);
    WEBCORE_EXPORT void resetModelTransformAfterDrag();
#endif

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
    ModelPlayerAccessibilityChildren accessibilityChildren();
#endif

    void sizeMayHaveChanged();

#if ENABLE(SPATIAL_PORTAL)
    bool isInsidePortal() const;
    void displayInsidePortalMayHaveChanged();
    void updateEntityTransformFromCSS();
    void updateAnchorFromCSS();
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    RefPtr<ModelPlayer> liveModelPlayer() const;
    void exitVolumetricPresentation();
    bool isPresentedInVolumetricScene() const { return m_presentationMode == ModelPresentationMode::Volumetric; }
#endif

    void paintCurrentFrameInContext(GraphicsContext&, const FloatRect&);

    NODELETE size_t memoryCost() const;
#if ENABLE(RESOURCE_USAGE)
    NODELETE size_t externalMemoryCost() const;
#endif

    bool isIntersectingViewport() const { return m_isIntersectingViewport; }
    void lazyLoadIntersectionCallbackInvoked(bool isIntersecting);

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    void dynamicRangeLimitDidChange(PlatformDynamicRangeLimit);
    std::optional<double> getEffectiveDynamicRangeLimitValue() const;
#endif

    WEBCORE_EXPORT String modelElementStateForTesting() const;

#if ENABLE(MODEL_PROCESS)
    WEBCORE_EXPORT void sceneGraphAsTextForTesting(const ModelSceneGraphAsTextOptions&, CompletionHandler<void(String&&)>&&) const;
    String dumpLabelForTesting(unsigned treeOrderPosition) const;
#endif

private:
    HTMLModelElement(const QualifiedName&, Document&);

    struct SelectedModelSource {
        URL url;
        AtomString surfaceColor;
    };
    SelectedModelSource selectModelSource() const;
    void setSource(const URL&, const AtomString& surfaceColor);
    void modelDidChange();
    void createModelPlayer();
    void deleteModelPlayer();
    void deletePendingModelPlayer();
    void unloadModelPlayer(bool onSuspend);
    void reloadModelPlayer();
    void updatePlayerVisibility();
    void startLoadModelTimer();
    void loadModelTimerFired();

    NODELETE HTMLModelElement& readyPromiseResolve();

    CachedResourceRequest createResourceRequest(const URL&, FetchOptions::Destination);

    // ActiveDOMObject.
    NODELETE bool virtualHasPendingActivity() const final;
    void resume() final;
    void suspend(ReasonForSuspension) final;
    void stop() final;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void refImmersiveElement() const final { }
    void derefImmersiveElement() const final { }

    HTMLElement& asHTMLElement() final { return *this; }
    bool isImmersiveEnabled() const final;
    void prepareImmersivePresentation(CompletionHandler<void(ExceptionOr<void>)>&&) final;
    void exitImmersivePresentation(CompletionHandler<void()>&&) final;
#endif

    // DOM overrides.
    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;
    NODELETE bool isURLAttribute(const Attribute&) const final;
    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;

    // StyledElement
    bool hasPresentationalHintsForAttribute(const QualifiedName&) const final;
    void collectPresentationalHintsForAttribute(const QualifiedName&, const AtomString&, MutableStyleProperties&) final;

    // Rendering overrides.
    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) final;
    bool isReplaced(const Style::ComputedStyle* = nullptr) const final;
    NODELETE bool rendersFallbackContent() const;
    bool rendererIsNeeded(const Style::ComputedStyle&) final;
    void didAttachRenderers() final;
    void willDetachRenderers() final;

    // CachedRawResourceClient overrides.
    void dataReceived(CachedResource&, const SharedBuffer&) final;
    void notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess) final;

    // ModelPlayerClient overrides.
    void didFinishLoading(ModelPlayer&, NodeIdentifier) final;
    void didFailLoading(ModelPlayer&, NodeIdentifier, const ResourceError&) final;
#if ENABLE(MODEL_PROCESS)
    void didConvertModelData(ModelPlayer&, Ref<SharedBuffer>&& convertedData, const String& convertedMIMEType) final;
#endif
    void didUnload(ModelPlayer&) final;
    void didUpdate(ModelPlayer&) final;
#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    void didUpdateEntityTransform(ModelPlayer&, NodeIdentifier, const TransformationMatrix&) final;
#endif
#if ENABLE(SPATIAL_PORTAL)
    void didUpdatePortalTransform(ModelPlayer&, const TransformationMatrix&) final { }
#endif
#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    void didUpdateBoundingBox(ModelPlayer&, NodeIdentifier, const FloatPoint3D&, const FloatPoint3D&) final;
#endif
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    void didFinishEnvironmentMapLoading(ModelPlayer&, bool succeeded) final;
#endif
    Document* modelPlayerDocument() const final;
    RefPtr<GraphicsLayer> graphicsLayer() const final;
    bool isVisible() const final;
    void logWarning(ModelPlayer&, const String&) final;

    Node::NeedsPostConnectionSteps insertionSteps(InsertionType , ContainerNode& parentOfInsertedTree) override;
    void removingSteps(RemovalType, ContainerNode& oldParentOfRemovedTree) override;

    void defaultEventHandler(Event&) final;

    void logInteractionDiagnostic();

#if USE(SYSTEM_PREVIEW)
    bool isPointInSystemPreviewBadge(const FloatPoint&) const;
#endif

    void setAnimationIsPlaying(bool, DOMPromiseDeferred<void>&&);

    LayoutSize contentSize() const;
    bool modelContainerSizeIsEmpty() const;

#if ENABLE(SPATIAL_PORTAL)
    const Element* findPortalAncestor() const;
    SpatialPortalController* findPortalController() const;
    void updateSpatialPortalController();
#endif

    ModelPlayer* effectiveModelPlayer() const;

    void reportExtraMemoryCost();

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    bool autoplay() const;
    void updateAutoplay();
    bool loop() const;
    void updateLoop();
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    void updateEnvironmentMap();
    URL selectEnvironmentMapURL() const;
    void setEffectiveEnvironmentMap(EnvironmentMapKind, const URL&);
    void environmentMapRequestResource();
    void environmentMapResetAndReject(Exception&&);
    void environmentMapDidLoad(const URL&, RefPtr<SharedBuffer>&&);
#endif

#if ENABLE(MODEL_ELEMENT_PORTAL)
    bool hasPortal() const;
    void updateHasPortal();
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    WebCore::StageModeOperation stageMode() const;
    void updateStageMode();
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    void updateScreenHeadroom(float currentEDRHeadroom, bool suppressEDR);
#endif

    void modelResourceFinished();
    std::optional<Color> parsedSurfaceColor() const;
    void sourceRequestResource();
    bool shouldDeferLoading() const;
    NODELETE bool isModelDeferred() const;
    bool hasLiveModelPlayer() const;
    bool isModelLoading() const;
    bool isModelLoaded() const;
    bool isModelUnloading() const;
    bool isModelUnloaded() const;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    ModelPresentationMode presentationMode() const { return m_presentationMode; }
    void setPresentationMode(ModelPresentationMode);
#endif

    URL m_sourceURL;
    AtomString m_surfaceColor;
    CachedResourceHandle<CachedRawResource> m_resource;
    String m_originalMIMEType;
    SharedBufferBuilder m_data;
    mutable std::atomic<size_t> m_dataMemoryCost { 0 };
    size_t m_reportedDataMemoryCost { 0 };
    WeakPtr<ModelPlayerProvider> m_modelPlayerProvider;
    RefPtr<Model> m_model;
    UniqueRef<ReadyPromise> m_readyPromise;
#if ENABLE(TOUCH_EVENTS)
    const RefPtr<HTMLModelElementEventListener> m_eventListener;
#endif
    PortalInteractionGesture m_interactionGesture;
    bool m_dataComplete { false };
    bool m_shouldCreateModelPlayerUponRendererAttachment { false };
    bool m_isIntersectingViewport { false };
    bool m_hasFallbackContentQuirk { false };
#if ENABLE(MODEL_PROCESS)
    bool m_didIncrementModelElementCount { false };
#endif

    RefPtr<ModelPlayer> m_modelPlayer;
    RefPtr<ModelPlayer> m_pendingModelPlayer;
    EventLoopTimerHandle m_loadModelTimer;

#if ENABLE(SPATIAL_PORTAL)
    WeakPtr<SpatialPortalController> m_lastRegisteredPortalController;
#endif

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    Ref<DOMMatrixReadOnly> m_entityTransform;
#endif

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    Ref<DOMPointReadOnly> m_boundingBoxCenter;
    Ref<DOMPointReadOnly> m_boundingBoxExtents;
#endif

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    double m_playbackRate { 1.0 };
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    URL m_environmentMapURL;
    RefPtr<SharedBuffer> m_environmentMapData;
    mutable std::atomic<size_t> m_environmentMapDataMemoryCost { 0 };
    EnvironmentMapKind m_environmentMapKind { EnvironmentMapKind::Default };
    bool m_environmentMapFailed { false };

    const RefPtr<EnvironmentMapLoader> m_environmentMapLoader;
    UniqueRef<EnvironmentMapPromise> m_environmentMapReadyPromise;
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    ModelPresentationMode m_presentationMode { ModelPresentationMode::Inline };
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    unsigned m_immersiveDetachGeneration { 0 };
    std::optional<LayerHostingContextIdentifier> m_immersiveContextID;

    Vector<CompletionHandler<void(ExceptionOr<RefPtr<ModelPlayer>>)>> m_modelPlayerCreationCallbacks;
    void ensureModelPlayer(CompletionHandler<void(ExceptionOr<RefPtr<ModelPlayer>>)>&&);
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    PlatformDynamicRangeLimit m_dynamicRangeLimit { PlatformDynamicRangeLimit::initialValue() };
    using ScreenPropertiesChangedObserver = Observer<void(uint32_t)>;
    const RefPtr<ScreenPropertiesChangedObserver> m_screenPropertiesChangedObserver;
    float m_currentEDRHeadroom { 1.f };
    bool m_suppressEDR { false };
#endif

    NODELETE void triggerModelPlayerCreationCallbacksIfNeeded(ExceptionOr<RefPtr<ModelPlayer>>&&);
};

} // namespace WebCore

#endif // ENABLE(MODEL_ELEMENT)
