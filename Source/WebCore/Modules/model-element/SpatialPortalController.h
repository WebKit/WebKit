/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#if ENABLE(SPATIAL_PORTAL)

#include <WebCore/LayoutSize.h>
#include <WebCore/ModelPlayer.h>
#include <WebCore/NodeIdentifier.h>
#include <WebCore/PortalAction.h>
#include <WebCore/PortalInteractionGesture.h>
#include <WebCore/PortalTransform.h>
#include <WebCore/ResolvedScopedName.h>
#include <WebCore/TransformationMatrix.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include <WebCore/ModelPresentationMode.h>
#endif

namespace WebCore {

class Color;
class Document;
class Element;
class EnvironmentMapLoader;
class Event;
class GraphicsLayer;
class HTMLModelElement;
class IntersectionObserver;
class Model;
class ModelPlayer;
class ModelPlayerProvider;
class Node;
class Page;
class PlaceholderModelPlayer;
class PortalModelPlayerClient;
class PortalVisibilityChangeClient;
class RenderBox;
class RenderLayer;
class RenderLayerModelObject;
class ResourceError;
class SharedBuffer;
class SpatialPortalEventListener;
class VisibleSelection;
class WeakPtrImplWithEventTargetData;

namespace Style {
class ComputedStyle;
struct ScopedName;
}

// Manages the portal / ModelPlayer for an element with `spatial: portal`.
class SpatialPortalController : public CanMakeWeakPtr<SpatialPortalController>, public CanMakeCheckedPtr<SpatialPortalController> {
    WTF_MAKE_TZONE_ALLOCATED(SpatialPortalController);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SpatialPortalController);
    friend class PortalModelPlayerClient;
    friend class PortalIntersectionObserverCallback;
    friend class PortalVisibilityChangeClient;
    friend class SpatialPortalEventListener;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    friend class ElementVolumetricScene;
#endif
public:
    explicit SpatialPortalController(Element&);
    ~SpatialPortalController();

    void prepareForRemoval();
    void prepareForDocumentSuspension();
    void resumeFromDocumentSuspension();

    void unregisterChildModel(HTMLModelElement&);
    void registerChildModel(HTMLModelElement&);
    void childModelDidChange(HTMLModelElement&);
    void childVisibilityStateChanged(HTMLModelElement&);
    void childWasSuspended(HTMLModelElement&);
    void childTransformDidChange(HTMLModelElement&, const TransformationMatrix&);
    void scheduleAnchorUpdate();

    Element* portalElement() const { return m_portalElement.get(); }
    unsigned numberOfHostedModels() const { return m_hostedModels.size(); }
    bool childIsLoaded(NodeIdentifier) const;
    WEBCORE_EXPORT bool childIsHidden(NodeIdentifier) const;
    WEBCORE_EXPORT unsigned childLoadCount(NodeIdentifier) const;
    WEBCORE_EXPORT std::optional<TransformationMatrix> fittedPortalTransformForTesting() const;
    ModelPlayer* playerForChild(NodeIdentifier) const;
    WEBCORE_EXPORT HTMLModelElement* anchorModelForChild(NodeIdentifier) const;
    WEBCORE_EXPORT HTMLModelElement* anchorModelForPromotedChild(NodeIdentifier) const;
    void configureGraphicsLayer(GraphicsLayer&, const Color& backgroundColor, GraphicsLayer* selectionLayer = nullptr, GraphicsLayer* selectionMaskLayer = nullptr);
    void setSelectedPromotedChild(std::optional<NodeIdentifier>);
    static void updateActiveSelection(const VisibleSelection&, WeakPtr<SpatialPortalController>& activePortal);
    static bool isNodeInSpatialPortal(const Node&);
    void sizeMayHaveChanged();

    // Creates or clears the controllers of the element and of its descendants with `spatial: portal`, after the element's
    // `spatial` changed or it got a renderer.
    static void spatialStyleDidChange(Element&);

    void updatePortalTransform(const RenderBox&);
    void updatePortalTransform();
    void updatePortalTransformAndAction(const RenderBox&);
    const std::optional<TransformationMatrix>& resolvedPortalTransform() const LIFETIME_BOUND { return m_resolvedPortalTransform; }

    void setPortalAction(PortalActionKind);

    bool hasPortalContent() const { return !m_hostedModels.isEmpty() || !m_promotedChildren.isEmpty(); }
    bool hasPromotedChildren() const { return !m_promotedChildren.isEmpty(); }
    WEBCORE_EXPORT unsigned numberOfHostedPromotedChildren() const;
    void updatePromotedChildren(Vector<PortalPromotedChild>&&);
    bool hostsPromotedChild(NodeIdentifier) const;
    void hostedPromotedChildrenDidChange();
    void promotedChildDidPaint();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    void promotedChildEventRegionDidChange();
#endif
    TransformationMatrix hostedContentProjection() const;
    std::optional<TransformationMatrix> anchoredPromotedChildProjection(NodeIdentifier rootNodeID) const;
    static std::optional<TransformationMatrix> transformForHostedLayer(RenderLayer&, RenderLayer& promotedChild, bool* isAnimating = nullptr);
    static bool canHostPromotedChild(const RenderLayerModelObject&);

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    void environmentMapStyleDidChange();
    WEBCORE_EXPORT String effectiveEnvironmentMapForTesting() const;
#endif

#if ENABLE(MODEL_PROCESS)
    WEBCORE_EXPORT void sceneGraphAsTextForTesting(std::optional<NodeIdentifier> rootNode, const ModelSceneGraphAsTextOptions&, CompletionHandler<void(String&&)>&&);
    WEBCORE_EXPORT void layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&&);
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)
    WEBCORE_EXPORT static CheckedPtr<SpatialPortalController> interactiveControllerForHitTestedElement(Element*);
    WEBCORE_EXPORT bool supportsInteraction() const;
    WEBCORE_EXPORT void beginStageModeTransform(const TransformationMatrix&);
    WEBCORE_EXPORT void updateStageModeTransform(const TransformationMatrix&);
    WEBCORE_EXPORT void endStageModeInteraction();
#endif

    bool isPortalVisible() const;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    RefPtr<ModelPlayer> liveModelPlayer() const;
    void exitVolumetricPresentation();
#endif

private:
    struct HostedModel {
        WeakPtr<HTMLModelElement, WeakPtrImplWithEventTargetData> element;
        RefPtr<Model> loadedModel { };
        RefPtr<PlaceholderModelPlayer> placeholder { };

        std::optional<NodeIdentifier> anchorNode { };
        String anchorPlacement { };
        bool anchorWarningIssued { false };
        bool isHidden { false };
        unsigned loadCount { 0 };
    };

    struct AnchorResolution {
        std::optional<NodeIdentifier> node;
        String warning;
    };

    struct ResolvedAnchor {
        std::optional<NodeIdentifier> node;
        String placement;
    };

    struct PromotedChildAnchor {
        std::optional<NodeIdentifier> anchorNode;
        String anchorPlacement;
        bool anchorWarningIssued { false };
    };

    using AnchorsByName = HashMap<Style::ResolvedScopedName, Vector<NodeIdentifier>>;

    void modelDidFinishLoading(ModelPlayer&, NodeIdentifier);
    void modelDidFailLoading(ModelPlayer&, NodeIdentifier, const ResourceError&);
    void modelDidUnload(ModelPlayer&);
    void modelDidUpdate(ModelPlayer&);
    void modelDidUpdatePortalTransform(ModelPlayer&, const TransformationMatrix&);
    void modelDidUpdateAnchoredPortalChildTransforms(ModelPlayer&);
    void logWarning(ModelPlayer&, const String&);
    RefPtr<GraphicsLayer> portalGraphicsLayer() const;
    void viewportIntersectionChanged(bool isIntersecting);
    void portalVisibilityChanged();
    void documentVisibilityChanged();

    ModelPlayer* ensureModelPlayer();
    void loadChildModelsIfReady();
    void loadChildModelIfReady(HTMLModelElement&);
    void deleteModelPlayer();
    void unloadChildModel(NodeIdentifier);
    void pushChildHidden(NodeIdentifier, HostedModel&, bool hidden, bool force);
    bool hasLoadedChildModel() const;
    void unloadAllChildModels();
    void saveChildState(NodeIdentifier, HostedModel&, bool onSuspend);
    HTMLModelElement* hostedModelElement(NodeIdentifier) const;
    Vector<Ref<HTMLModelElement>> hostedModelsInTreeOrder() const;
    void updateAnchors();
    static AnchorsByName collectAnchorNames(const Vector<Ref<HTMLModelElement>>& modelsInTreeOrder);
    AnchorResolution resolvedAnchorNode(const Element&, const Style::ComputedStyle&, const AnchorsByName&) const;
    ResolvedAnchor resolvedAnchor(const Element&, const Style::ComputedStyle&, const AnchorsByName&, bool& warningIssued) const;
    void updateAnchorForChild(const HTMLModelElement&, HostedModel&, const Style::ComputedStyle&, const AnchorsByName&);
    void updatePromotedChildAnchors(const AnchorsByName&);
    static std::optional<NodeIdentifier> anchorNodeForName(const Element&, const Style::ScopedName&, const AnchorsByName&);
    bool anchorChainReaches(NodeIdentifier startNode, NodeIdentifier targetNode, const AnchorsByName&) const;
    void addConsoleWarning(const String&) const;
    void reconfigurePortalLayer();
    void observePortalVisibility();
    void stopObservingPortalVisibility();
    LayoutSize portalContentSize() const;
    static TransformationMatrix transformForPromotedChild(RenderLayerModelObject&, bool* isAnimating = nullptr);
    void updateGestureHandling();
    void handleGestureEvent(Event&);
    void cancelGesture();
    void pushPromotedChildrenToPlayer();
    bool refreshPromotedChildTransforms();
    void updateSelectionOcclusionState();
    std::optional<Vector<PortalHostedLayerSelection>> computeHostedLayerSelections() const;
    void notifySelectionProjectionChanged();
    void applyHostedContentOrbit(TransformationMatrix&) const;
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    void updatePortalInteractionLayers();
#endif
    Vector<NodeIdentifier> promotedChildRoots() const;

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

    void pushEnvironmentMapToPlayer(ModelPlayer&) const;
    void updateEnvironmentMap();
    void startEnvironmentMapLoad();
    void environmentMapDidLoad(const URL&, RefPtr<SharedBuffer>&&);
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    ModelPresentationMode presentationMode() const { return m_presentationMode; }
    void setPresentationMode(ModelPresentationMode);
#endif

    const WeakPtr<Element, WeakPtrImplWithEventTargetData> m_portalElement;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;

    HashMap<NodeIdentifier, HostedModel> m_hostedModels;
    Vector<PortalPromotedChild> m_promotedChildren;
    HashSet<NodeIdentifier> m_previouslyPromotedChildRoots;
    HashMap<NodeIdentifier, PromotedChildAnchor> m_promotedChildAnchors;

    WeakPtr<ModelPlayerProvider> m_modelPlayerProvider;
#if ENABLE(MODEL_PROCESS)
    WeakPtr<Page> m_page;
#endif
    RefPtr<ModelPlayer> m_modelPlayer;
    const RefPtr<PortalModelPlayerClient> m_playerClient;
    RefPtr<IntersectionObserver> m_intersectionObserver;
    RefPtr<PortalVisibilityChangeClient> m_visibilityChangeClient;
#if ENABLE(GPU_PROCESS_MODEL) || ENABLE(TOUCH_EVENTS)
    const RefPtr<SpatialPortalEventListener> m_eventListener;
#endif
    PortalInteractionGesture m_interactionGesture;
    std::optional<LayoutSize> m_lastPushedContentSize;
    std::optional<NodeIdentifier> m_selectedPromotedChild;
    std::optional<TransformationMatrix> m_resolvedPortalTransform;
    std::optional<FloatPoint> m_savedPortalOrbitRotation;
    UsedPortalTransform m_portalTransform;
    PortalActionKind m_portalAction { PortalActionKind::None };
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    URL m_environmentMapURL;
    RefPtr<SharedBuffer> m_environmentMapData;
    const RefPtr<EnvironmentMapLoader> m_environmentMapLoader;
    EnvironmentMapKind m_environmentMapKind { EnvironmentMapKind::Default };
    bool m_environmentMapFailed { false };
#endif
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    ModelPresentationMode m_presentationMode { ModelPresentationMode::Inline };
    bool m_needsVolumetricSceneReconnection { false };
#endif
    bool m_anchorUpdateScheduled { false };
    bool m_handlesGesture { false };
    bool m_isIntersectingViewport { false };
    bool m_isSuspended { false };
    bool m_isBeingDestroyed { false };
};

} // namespace WebCore

#endif // ENABLE(SPATIAL_PORTAL)
