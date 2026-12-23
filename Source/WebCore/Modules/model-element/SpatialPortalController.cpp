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

#include "config.h"
#include "SpatialPortalController.h"

#if ENABLE(SPATIAL_PORTAL)

#include "AbortSignal.h"
#include "CSSPropertyNames.h"
#include "CSSUnits.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "DocumentEventLoop.h"
#include "DocumentPage.h"
#include "Editing.h"
#include "Editor.h"
#include "EditorClient.h"
#include "Element.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementInlines.h"
#include "EnvironmentMapLoader.h"
#include "Event.h"
#include "EventListener.h"
#include "EventNames.h"
#include "FrameSelection.h"
#include "GraphicsLayer.h"
#include "HTMLModelElement.h"
#if ENABLE(VIDEO)
#include "HTMLVideoElement.h"
#endif
#include "IntersectionObserver.h"
#include "IntersectionObserverCallback.h"
#include "IntersectionObserverEntry.h"
#include "KeyframeEffectStack.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Model.h"
#include "ModelPlayer.h"
#include "ModelPlayerClient.h"
#include "ModelPlayerGraphicsLayerConfiguration.h"
#include "ModelPlayerProvider.h"
#include "ModelPlayerTransformState.h"
#include "NodeInlines.h"
#include "Page.h"
#include "PlaceholderModelPlayer.h"
#include "RenderBlock.h"
#include "RenderBox.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerModelObject.h"
#include "ResourceError.h"
#include "SelectionGeometry.h"
#include "SharedBuffer.h"
#include "SimpleRange.h"
#include "StyleAnchorName.h"
#include "StyleEnvironmentMap.h"
#include "StylePortalTransform.h"
#include "StylePositionAnchor.h"
#include "StyleTransformResolver.h"
#include "Styleable.h"
#include "TaskSource.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "VisibilityChangeClient.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <array>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/RefCounted.h>
#include <wtf/Vector.h>
#include <wtf/text/MakeString.h>

#if ENABLE(TOUCH_EVENTS)
#include "TouchEvent.h"
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include "Chrome.h"
#include "ChromeClient.h"
#include "ElementVolumetricScene.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SpatialPortalController);

#if ENABLE(GPU_PROCESS_MODEL) || ENABLE(TOUCH_EVENTS)
class SpatialPortalEventListener final : public EventListener {
public:
    static Ref<SpatialPortalEventListener> create(SpatialPortalController& controller)
    {
        return adoptRef(*new SpatialPortalEventListener(controller));
    }

    void handleEvent(ScriptExecutionContext&, Event& event) override
    {
        if (CheckedPtr controller = m_controller)
            controller->handleGestureEvent(event);
    }

private:
    explicit SpatialPortalEventListener(SpatialPortalController& controller)
        : EventListener(EventListener::SpatialPortalEventListenerType)
        , m_controller(controller)
    { }

    const WeakPtr<SpatialPortalController> m_controller;
};
#endif

class PortalModelPlayerClient final : public RefCounted<PortalModelPlayerClient>, public ModelPlayerClient {
public:
    static Ref<PortalModelPlayerClient> create(SpatialPortalController& controller)
    {
        return adoptRef(*new PortalModelPlayerClient(controller));
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    explicit PortalModelPlayerClient(SpatialPortalController& controller)
        : m_controller(controller)
    {
    }

    void didFinishLoading(ModelPlayer& player, NodeIdentifier nodeID) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->modelDidFinishLoading(player, nodeID);
    }

    void didFailLoading(ModelPlayer& player, NodeIdentifier nodeID, const ResourceError& error) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->modelDidFailLoading(player, nodeID, error);
    }

#if ENABLE(MODEL_PROCESS)
    void didConvertModelData(ModelPlayer&, Ref<SharedBuffer>&&, const String&) final { }
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    void didFinishEnvironmentMapLoading(ModelPlayer&, bool) final { }
#endif

    void didUnload(ModelPlayer& player) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->modelDidUnload(player);
    }

    void didUpdate(ModelPlayer& player) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->modelDidUpdate(player);
    }

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    void didUpdateEntityTransform(ModelPlayer&, NodeIdentifier, const TransformationMatrix&) final { }
#endif
#if ENABLE(SPATIAL_PORTAL)
    void didUpdatePortalTransform(ModelPlayer& player, const TransformationMatrix& transform) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->modelDidUpdatePortalTransform(player, transform);
    }

    bool willRenderPortalFrame(ModelPlayer& player) final
    {
        CheckedPtr controller = m_controller;
        return controller && controller->m_modelPlayer == &player && controller->refreshPromotedChildTransforms();
    }

    void didUpdateHostedPortalChildren(ModelPlayer& player) final
    {
        if (CheckedPtr controller = m_controller; controller && controller->m_modelPlayer == &player)
            controller->hostedPromotedChildrenDidChange();
    }

    void didUpdateAnchoredPortalChildTransforms(ModelPlayer& player) final
    {
        if (CheckedPtr controller = m_controller; controller && controller->m_modelPlayer == &player)
            controller->modelDidUpdateAnchoredPortalChildTransforms(player);
    }
#endif
#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    void didUpdateBoundingBox(ModelPlayer&, NodeIdentifier, const FloatPoint3D&, const FloatPoint3D&) final { }
#endif

    Document* modelPlayerDocument() const final
    {
        CheckedPtr controller { m_controller };
        RefPtr portalElement = controller ? controller->portalElement() : nullptr;
        return portalElement ? &portalElement->document() : nullptr;
    }

    RefPtr<GraphicsLayer> graphicsLayer() const final
    {
        CheckedPtr controller = m_controller.get();
        return controller ? controller->portalGraphicsLayer() : nullptr;
    }

    bool isVisible() const final
    {
        CheckedPtr controller = m_controller.get();
        return controller && controller->isPortalVisible();
    }

    void logWarning(ModelPlayer& player, const String& warningMessage) final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->logWarning(player, warningMessage);
    }

    const WeakPtr<SpatialPortalController> m_controller;
};

class PortalVisibilityChangeClient final : public RefCounted<PortalVisibilityChangeClient>, public VisibilityChangeClient {
public:
    static Ref<PortalVisibilityChangeClient> create(SpatialPortalController& controller)
    {
        return adoptRef(*new PortalVisibilityChangeClient(controller));
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    explicit PortalVisibilityChangeClient(SpatialPortalController& controller)
        : m_controller(controller)
    {
    }

    void visibilityStateChanged() final
    {
        if (CheckedPtr controller = m_controller.get())
            controller->documentVisibilityChanged();
    }

    const WeakPtr<SpatialPortalController> m_controller;
};

class PortalIntersectionObserverCallback final : public IntersectionObserverCallback {
public:
    static Ref<PortalIntersectionObserverCallback> create(Document& document, SpatialPortalController& controller)
    {
        return adoptRef(*new PortalIntersectionObserverCallback(document, controller));
    }

private:
    PortalIntersectionObserverCallback(Document& document, SpatialPortalController& controller)
        : IntersectionObserverCallback(&document)
        , m_controller(controller)
    {
    }

    NODELETE bool hasCallback() const final { return true; }

    CallbackResult<void> invoke(IntersectionObserver&, const Vector<Ref<IntersectionObserverEntry>>& entries, IntersectionObserver&) final
    {
        CheckedPtr controller = m_controller.get();
        if (!controller)
            return { };
        for (auto& entry : borrow(entries))
            controller->viewportIntersectionChanged(entry->isIntersecting());
        return { };
    }

    CallbackResult<void> invokeRethrowingException(IntersectionObserver& thisObserver, const Vector<Ref<IntersectionObserverEntry>>& entries, IntersectionObserver& observer) final
    {
        return invoke(thisObserver, entries, observer);
    }

    const WeakPtr<SpatialPortalController> m_controller;
};

SpatialPortalController::SpatialPortalController(Element& element)
    : m_portalElement(element)
    , m_document(element.document())
{
    protect(element.document())->registerSpatialPortalController(*this);
#if ENABLE(MODEL_PROCESS)
    if (RefPtr page = element.document().page())
        m_page = *page;
#endif
}

SpatialPortalController::~SpatialPortalController()
{
    m_isBeingDestroyed = true;

    if (RefPtr document = std::exchange(m_document, nullptr))
        document->unregisterSpatialPortalController(*this);

    if (m_handlesGesture) {
        m_portalAction = PortalActionKind::None;
        updateGestureHandling();
    }

    m_intersectionObserver = nullptr;
    m_visibilityChangeClient = nullptr;

    deleteModelPlayer();
}

void SpatialPortalController::prepareForRemoval()
{
    RefPtr element = m_portalElement;
    RefPtr document = std::exchange(m_document, nullptr);
    bool isTearingDown = m_isBeingDestroyed || !element || !document || document->renderTreeState() == Document::RenderTreeState::BeingDestroyed;

    if (document)
        document->unregisterSpatialPortalController(*this);

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (element)
        ElementVolumetricScene::exitVolumetricScene(*element);
#endif

    m_portalAction = PortalActionKind::None;
    m_savedPortalOrbitRotation = std::nullopt;
    updateGestureHandling();

    if (!isTearingDown)
        hostedPromotedChildrenDidChange();
    m_promotedChildren.clear();
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (m_environmentMapLoader)
        m_environmentMapLoader->cancel();
#endif

    stopObservingPortalVisibility();
}

void SpatialPortalController::prepareForDocumentSuspension()
{
    if (m_isSuspended)
        return;
    m_isSuspended = true;

    if (!m_modelPlayer)
        return;

    for (auto& entry : m_hostedModels)
        saveChildState(entry.key, entry.value, /* onSuspend */ true);

    deleteModelPlayer();
}

void SpatialPortalController::resumeFromDocumentSuspension()
{
    if (!m_isSuspended)
        return;
    m_isSuspended = false;

    RefPtr element = m_portalElement;
    if (!element)
        return;

    // Defer model backing creation until after CachedPage::restore() finishes so
    // synchronous GPUProcess IPC does not block navigation completion.
    protect(element->document())->queueTask(TaskSource::ModelElement, [weakThis = WeakPtr { *this }] {
        CheckedPtr controller = weakThis;
        if (!controller || controller->m_isSuspended || controller->m_isBeingDestroyed)
            return;
        controller->pushPromotedChildrenToPlayer();
        controller->loadChildModelsIfReady();
    });
}

HTMLModelElement* SpatialPortalController::hostedModelElement(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end())
        return nullptr;
    return it->value.element.get();
}

Vector<Ref<HTMLModelElement>> SpatialPortalController::hostedModelsInTreeOrder() const
{
    RefPtr portalElement = m_portalElement.get();
    if (!portalElement)
        return { };

    Vector<Ref<HTMLModelElement>> models;
    for (Ref model : descendantsOfType<HTMLModelElement>(*portalElement)) {
        if (hostedModelElement(model->nodeIdentifier()) == model.ptr())
            models.append(WTF::move(model));
    }
    return models;
}

void SpatialPortalController::unregisterChildModel(HTMLModelElement& model)
{
    auto nodeID = model.nodeIdentifier();
    if (hostedModelElement(nodeID) != &model)
        return;

    m_hostedModels.remove(nodeID);

    // Unconditional, unlike unloadChildModel(): the player also tracks nodes that never loaded.
    if (RefPtr player = m_modelPlayer)
        player->unload(nodeID);

    scheduleAnchorUpdate();
    updateSelectionOcclusionState();

    if (m_hostedModels.isEmpty()) {
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        if (RefPtr element = m_portalElement.get())
            ElementVolumetricScene::exitVolumetricScene(*element);
#endif
        if (!hasPortalContent()) {
            deleteModelPlayer();
            stopObservingPortalVisibility();
        }
        reconfigurePortalLayer();
    }
}

void SpatialPortalController::registerChildModel(HTMLModelElement& model)
{
    m_hostedModels.ensure(model.nodeIdentifier(), [&] {
        return HostedModel { .element = model };
    });

    observePortalVisibility();
    scheduleAnchorUpdate();
    updateSelectionOcclusionState();

    model.visibilityStateChanged();
}

void SpatialPortalController::childModelDidChange(HTMLModelElement& model)
{
    if (hostedModelElement(model.nodeIdentifier()) != &model)
        return;
    loadChildModelIfReady(model);
}

void SpatialPortalController::loadChildModelsIfReady()
{
    for (auto& hostedModel : copyToVector(m_hostedModels.values())) {
        if (RefPtr element = hostedModel.element.get())
            loadChildModelIfReady(*element);
    }
}

void SpatialPortalController::pushChildHidden(NodeIdentifier nodeID, HostedModel& hostedModel, bool hidden, bool force)
{
    if (!force && hostedModel.isHidden == hidden)
        return;

    hostedModel.isHidden = hidden;
    if (RefPtr player = m_modelPlayer)
        player->setModelHidden(nodeID, hidden);
}

void SpatialPortalController::loadChildModelIfReady(HTMLModelElement& model)
{
    auto nodeID = model.nodeIdentifier();

    RefPtr modelData = model.model();
    if (!modelData || !model.renderOrDisplayContentsStyle()) {
        unloadChildModel(nodeID);
        return;
    }

    auto contentSize = portalContentSize();
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    bool hasEmptyContentSize = contentSize.isEmpty() && m_presentationMode == ModelPresentationMode::Inline;
#else
    bool hasEmptyContentSize = contentSize.isEmpty();
#endif
    if (!isPortalVisible() || hasEmptyContentSize)
        return;

    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end())
        return;

    // A hidden model stays loaded, so it keeps animating, keeps its bounds in the portal's fit and is not reloaded when it is shown.
    bool hidden = model.isHiddenInsidePortal();
    if (it->value.loadedModel == modelData) {
        pushChildHidden(nodeID, it->value, hidden, false);
        return;
    }

    RefPtr player = ensureModelPlayer();
    if (!player)
        return;

    it->value.loadedModel = modelData;
    ++it->value.loadCount;

    scheduleAnchorUpdate();
    model.updateEntityTransformFromCSS();

    if (RefPtr<ModelPlayer> placeholder = std::exchange(it->value.placeholder, nullptr)) {
        auto animationState = placeholder->currentAnimationState(nodeID);
        auto transformState = placeholder->currentTransformState(nodeID);
        if (animationState && transformState) {
            player->reload(nodeID, *modelData, contentSize, *animationState, WTF::move(*transformState));
            pushChildHidden(nodeID, it->value, hidden, true);
            return;
        }
    }

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    model.applyInitialAnimationState(*player);
#endif
    player->load(nodeID, *modelData, contentSize, false);
    pushChildHidden(nodeID, it->value, hidden, true);
}

bool SpatialPortalController::childIsHidden(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    return it != m_hostedModels.end() && it->value.isHidden;
}

unsigned SpatialPortalController::childLoadCount(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    return it != m_hostedModels.end() ? it->value.loadCount : 0;
}

std::optional<TransformationMatrix> SpatialPortalController::fittedPortalTransformForTesting() const
{
    RefPtr player = m_modelPlayer;
    return player ? player->fittedPortalTransformForTesting() : std::nullopt;
}

bool SpatialPortalController::childIsLoaded(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    return it != m_hostedModels.end() && !!it->value.loadedModel;
}

ModelPlayer* SpatialPortalController::playerForChild(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    if (it != m_hostedModels.end() && it->value.placeholder)
        return it->value.placeholder.get();

    return m_modelPlayer.get();
}

void SpatialPortalController::observePortalVisibility()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    Ref document = element->document();

    if (!m_visibilityChangeClient) {
        Ref visibilityChangeClient = PortalVisibilityChangeClient::create(*this);
        m_visibilityChangeClient = visibilityChangeClient.copyRef();
        document->registerForVisibilityStateChangedCallbacks(visibilityChangeClient);
    }

    if (m_intersectionObserver)
        return;

    auto callback = PortalIntersectionObserverCallback::create(document, *this);
    IntersectionObserver::Init options { .scrollMargin = "100%"_s };
    auto observer = IntersectionObserver::create(document, WTF::move(callback), WTF::move(options));
    if (observer.hasException())
        return;

    m_intersectionObserver = observer.returnValue().ptr();
    protect(m_intersectionObserver)->observe(*element);
}

void SpatialPortalController::stopObservingPortalVisibility()
{
    if (RefPtr observer = std::exchange(m_intersectionObserver, nullptr))
        observer->disconnect();

    if (RefPtr client = std::exchange(m_visibilityChangeClient, nullptr)) {
        if (RefPtr element = m_portalElement.get())
            protect(element->document())->unregisterForVisibilityStateChangedCallbacks(*client);
    }

    m_isIntersectingViewport = false;
}

void SpatialPortalController::viewportIntersectionChanged(bool isIntersecting)
{
    if (isIntersecting == m_isIntersectingViewport)
        return;

    m_isIntersectingViewport = isIntersecting;
    portalVisibilityChanged();
}

void SpatialPortalController::portalVisibilityChanged()
{
    if (RefPtr player = m_modelPlayer)
        player->visibilityStateDidChange();

    for (auto& hostedModel : copyToVector(m_hostedModels.values())) {
        if (RefPtr element = hostedModel.element.get())
            element->visibilityStateChanged();
    }

    pushPromotedChildrenToPlayer();
}

void SpatialPortalController::documentVisibilityChanged()
{
    if (m_isSuspended)
        return;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (RefPtr element = m_portalElement.get())
        ElementVolumetricScene::documentVisibilityDidChange(*element);
#endif

    if (RefPtr player = m_modelPlayer)
        player->visibilityStateDidChange();

    pushPromotedChildrenToPlayer();
}

void SpatialPortalController::childVisibilityStateChanged(HTMLModelElement& child)
{
    if (isPortalVisible())
        loadChildModelIfReady(child);
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
RefPtr<ModelPlayer> SpatialPortalController::liveModelPlayer() const
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer || modelPlayer->isPlaceholder())
        return nullptr;
    return modelPlayer;
}

void SpatialPortalController::exitVolumetricPresentation()
{
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->exitVolumetricPresentation();
}
#endif

ModelPlayer* SpatialPortalController::ensureModelPlayer()
{
    if (m_modelPlayer)
        return m_modelPlayer.get();

    RefPtr element = m_portalElement.get();
    if (!element)
        return nullptr;

    RefPtr page = element->document().page();
    if (!page)
        return nullptr;

    m_modelPlayerProvider = page->modelPlayerProvider();
    RefPtr provider = m_modelPlayerProvider.get();
    if (!provider)
        return nullptr;

    if (!m_playerClient)
        lazyInitialize(m_playerClient, PortalModelPlayerClient::create(*this));

    m_modelPlayer = provider->createModelPlayer(*m_playerClient);
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer)
        return nullptr;

    modelPlayer->setPortalTransform(m_portalTransform);
    modelPlayer->setPortalAction(m_portalAction);
    if (m_portalAction == PortalActionKind::Orbit && m_savedPortalOrbitRotation)
        modelPlayer->setPortalOrbitRotation(*m_savedPortalOrbitRotation);

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    pushEnvironmentMapToPlayer(*modelPlayer);
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    m_needsVolumetricSceneReconnection = m_presentationMode == ModelPresentationMode::Volumetric;
#endif

    return m_modelPlayer.get();
}

void SpatialPortalController::updatePortalTransform()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    if (CheckedPtr box = dynamicDowncast<RenderBox>(element->renderer()))
        updatePortalTransform(*box);
}

void SpatialPortalController::updatePortalTransform(const RenderBox& box)
{
    CheckedRef style = box.style();
    auto& portalTransform = style->portalTransform();
    auto referenceSize = FloatSize { box.borderBoxSize() };
    auto zoom = style->usedZoomForLength();

    UsedPortalTransform used { .fitsContent = portalTransform.hasAuto() };
    portalTransform.applyBeforeAuto(used.transformBeforeAuto, referenceSize, zoom);
    portalTransform.applyAfterAuto(used.transformAfterAuto, referenceSize, zoom);

    if (m_portalTransform == used)
        return;

    m_portalTransform = WTF::move(used);

    if (RefPtr player = m_modelPlayer)
        player->setPortalTransform(m_portalTransform);
    notifySelectionProjectionChanged();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

void SpatialPortalController::setPortalAction(PortalActionKind kind)
{
    if (m_portalAction == kind)
        return;

    m_portalAction = kind;
    if (m_portalAction == PortalActionKind::None)
        m_savedPortalOrbitRotation = std::nullopt;

    updateGestureHandling();

    if (RefPtr player = m_modelPlayer)
        player->setPortalAction(m_portalAction);
}

static PortalActionKind portalActionKind(PortalActionType portalAction)
{
    switch (portalAction) {
    case PortalActionType::None:
        return PortalActionKind::None;
    case PortalActionType::Orbit:
        return PortalActionKind::Orbit;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

// `portal-action: orbit` requires `auto` to be part of the `portal-transform`.
static PortalActionKind usedPortalActionKind(PortalActionKind portalAction, const Style::PortalTransform& portalTransform)
{
    if (!portalTransform.hasAuto())
        return PortalActionKind::None;
    return portalAction;
}

void SpatialPortalController::updatePortalTransformAndAction(const RenderBox& box)
{
    CheckedRef style = box.style();
    updatePortalTransform(box);
    setPortalAction(usedPortalActionKind(portalActionKind(style->portalAction()), style->portalTransform()));
}

static bool isNestedInsideSpatialPortal(const Element& element)
{
    for (Ref ancestor : ancestorsOfType<Element>(element)) {
        if (ancestor->establishesSpatialPortal())
            return true;
    }
    return false;
}

static void updateSpatialPortalController(Element& element)
{
    bool hadController = element.establishesSpatialPortal();

    CheckedPtr box = dynamicDowncast<RenderBox>(element.renderer());
    if (box && box->style().spatial() == SpatialType::Portal && !isNestedInsideSpatialPortal(element))
        element.ensureSpatialPortalController();
    else
        element.clearSpatialPortalController();

    if (box && hadController != element.establishesSpatialPortal()) {
        if (CheckedPtr controller = element.spatialPortalController()) {
            controller->updatePortalTransformAndAction(*box);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
            controller->environmentMapStyleDidChange();
#endif
        }

        if (CheckedPtr layer = box->layer()) {
            layer->setNeedsCompositingConfigurationUpdate();
            layer->setDescendantsNeedCompositingRequirementsTraversal();
        }
    }
}

void SpatialPortalController::spatialStyleDidChange(Element& element)
{
    updateSpatialPortalController(element);

    for (Ref descendant : descendantsOfType<Element>(element)) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(descendant->renderer()); box && box->style().spatial() == SpatialType::Portal)
            updateSpatialPortalController(descendant);
    }

    for (Ref model : descendantsOfType<HTMLModelElement>(element))
        model->spatialPortalContextDidChange();
}

void SpatialPortalController::updatePromotedChildren(Vector<PortalPromotedChild>&& children)
{
    bool isUnchanged = std::ranges::equal(m_promotedChildren, children, [](auto& a, auto& b) {
        return a.nodeID == b.nodeID
            && a.rootNodeID == b.rootNodeID
            && a.kind == b.kind
            && a.layer.get() == b.layer.get()
            && a.quadRectInChildSpace == b.quadRectInChildSpace
            && a.childOriginInPortal == b.childOriginInPortal
            && a.childSize == b.childSize
            && a.transform == b.transform
#if ENABLE(VIDEO)
            && a.videoMediaPlayerIdentifier == b.videoMediaPlayerIdentifier
            && a.videoLayerHostingContextID == b.videoLayerHostingContextID
#endif
            && a.cornerRadius == b.cornerRadius;
    });
    if (isUnchanged)
        return;

    bool hadPromotedChildren = !m_promotedChildren.isEmpty();
    m_promotedChildren = WTF::move(children);
    for (auto& child : borrow(m_promotedChildren))
        m_previouslyPromotedChildRoots.add(child.rootNodeID);
    scheduleAnchorUpdate();

    if (!m_promotedChildren.isEmpty()) {
        if (!hadPromotedChildren)
            observePortalVisibility();
        pushPromotedChildrenToPlayer();
        notifySelectionProjectionChanged();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        updatePortalInteractionLayers();
#endif
        return;
    }

    if (!hadPromotedChildren)
        return;

    hostedPromotedChildrenDidChange();

    if (m_hostedModels.isEmpty()) {
        deleteModelPlayer();
        stopObservingPortalVisibility();
        return;
    }

    pushPromotedChildrenToPlayer();
}

bool SpatialPortalController::hostsPromotedChild(NodeIdentifier rootNodeID) const
{
    RefPtr player = m_modelPlayer;
    return player && player->hostsPortalPromotedChild(rootNodeID);
}

Vector<NodeIdentifier> SpatialPortalController::promotedChildRoots() const
{
    Vector<NodeIdentifier> roots;
    for (auto& child : borrow(m_promotedChildren)) {
        if (!roots.contains(child.rootNodeID))
            roots.append(child.rootNodeID);
    }
    return roots;
}

unsigned SpatialPortalController::numberOfHostedPromotedChildren() const
{
    return std::ranges::count_if(promotedChildRoots(), [&](auto rootNodeID) {
        return hostsPromotedChild(rootNodeID);
    });
}

static CheckedPtr<RenderLayer> layerForNode(NodeIdentifier nodeID)
{
    RefPtr element = dynamicDowncast<Element>(Node::fromIdentifier(nodeID));
    if (!element)
        return nullptr;

    CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(element->renderer());
    if (!renderer)
        return nullptr;
    return renderer->layer();
}

void SpatialPortalController::hostedPromotedChildrenDidChange()
{
    auto roots = promotedChildRoots();
    m_previouslyPromotedChildRoots.removeIf([&](auto rootNodeID) {
        CheckedPtr layer = layerForNode(rootNodeID);
        auto* backing = layer && !layer->renderer().renderTreeBeingDestroyed() ? layer->backing() : nullptr;
        if (!backing)
            return !roots.contains(rootNodeID);

        backing->updateIsHostedInSpatialPortalScene();
        return !roots.contains(rootNodeID) && !backing->graphicsLayer()->isHostedInSpatialPortalScene();
    });

    updateSelectionOcclusionState();
    notifySelectionProjectionChanged();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

void SpatialPortalController::notifySelectionProjectionChanged()
{
    RefPtr element = m_portalElement;
    if (m_isBeingDestroyed)
        return;

    RefPtr document = m_document;
    if (!element || !element->isConnected() || !document || document->renderTreeState() == Document::RenderTreeState::BeingDestroyed)
        return;

    RefPtr frame = document->frame();
    if (!frame)
        return;

    const auto& selection = frame->selection().selection();
    RefPtr anchorNode = selection.start().anchorNode();
    if (!anchorNode)
        anchorNode = selection.anchor().anchorNode();
    if (!anchorNode || !element->isShadowIncludingInclusiveAncestorOf(anchorNode.get()))
        return;

    frame->selection().setCaretRectNeedsUpdate();
    if (CheckedPtr client = frame->editor().client())
        client->respondToChangedSelection(frame.get());
}

void SpatialPortalController::setSelectedPromotedChild(std::optional<NodeIdentifier> rootNodeID)
{
    bool rootChanged = m_selectedPromotedChild != rootNodeID;
    m_selectedPromotedChild = rootNodeID;
#if ENABLE(MODEL_PROCESS)
    UNUSED_PARAM(rootChanged);
    updateSelectionOcclusionState();
#else
    if (rootChanged)
        updateSelectionOcclusionState();
#endif
}

bool SpatialPortalController::isNodeInSpatialPortal(const Node& node)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return false;

    for (CheckedPtr layer = renderer->enclosingLayer(); layer; layer = layer->parent()) {
        if (RefPtr element = layer->renderer().element(); element && element->spatialPortalController())
            return true;
    }
    return false;
}

void SpatialPortalController::updateActiveSelection(const VisibleSelection& selection, WeakPtr<SpatialPortalController>& activePortal)
{
#if PLATFORM(IOS_FAMILY)
    auto findPortalAndPromotedChild = [](Node* node) -> std::pair<CheckedPtr<SpatialPortalController>, std::optional<NodeIdentifier>> {
        if (!node)
            return { nullptr, std::nullopt };

        if (CheckedPtr renderer = node->renderer()) {
            if (CheckedPtr enclosingLayer = renderer->enclosingLayer()) {
                if (CheckedPtr promotedChild = RenderLayerCompositor::promotedSpatialPortalChildForLayer(*enclosingLayer)) {
                    CheckedPtr portalLayer = RenderLayerCompositor::spatialPortalForPromotedChild(*promotedChild);
                    RefPtr portalElement = portalLayer ? portalLayer->renderer().element() : nullptr;
                    CheckedPtr controller = portalElement ? portalElement->spatialPortalController() : nullptr;
                    if (RefPtr promotedElement = promotedChild->renderer().element(); controller && promotedElement)
                        return { controller, promotedElement->nodeIdentifier() };
                }
            }
        }

        Vector<Ref<Element>, 8> ancestors;
        RefPtr current = dynamicDowncast<Element>(node);
        if (!current)
            current = node->parentElementInComposedTree();
        while (current) {
            if (CheckedPtr controller = current->spatialPortalController()) {
                for (auto& ancestor : ancestors) {
                    auto nodeID = ancestor->nodeIdentifier();
                    if (controller->hostsPromotedChild(nodeID))
                        return { controller, nodeID };
                }
                return { nullptr, std::nullopt };
            }
            ancestors.append(*current);
            current = current->parentElementInComposedTree();
        }
        return { nullptr, std::nullopt };
    };

    CheckedPtr<SpatialPortalController> newController;
    std::optional<NodeIdentifier> selectedChildNodeID;
    if (selection.isRange() || (selection.isCaret() && selection.isContentEditable())) {
        RefPtr anchorNode = selection.start().anchorNode();
        if (!anchorNode)
            anchorNode = selection.anchor().anchorNode();
        std::tie(newController, selectedChildNodeID) = findPortalAndPromotedChild(anchorNode.get());
        if (newController && selection.isRange()) {
            auto [endController, endChildNodeID] = findPortalAndPromotedChild(selection.end().anchorNode());
            if (endController != newController || endChildNodeID != selectedChildNodeID)
                selectedChildNodeID = std::nullopt;
        }
    }

    if (activePortal.get() != newController.get()) {
        if (CheckedPtr previousController = activePortal)
            previousController->setSelectedPromotedChild(std::nullopt);
        activePortal = newController.get();
    }

    if (newController)
        newController->setSelectedPromotedChild(selectedChildNodeID);
#else
    UNUSED_PARAM(selection);
    UNUSED_PARAM(activePortal);
#endif
}

void SpatialPortalController::updateSelectionOcclusionState()
{
    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    bool hasHostedSelectedChild = m_selectedPromotedChild && hostsPromotedChild(*m_selectedPromotedChild);
#if ENABLE(MODEL_PROCESS)
    player->setSelectedPortalPromotedChild(hasHostedSelectedChild ? m_selectedPromotedChild : std::nullopt);
    if (!hasHostedSelectedChild)
        player->setPortalHostedLayerSelections({ });
    else if (auto selections = computeHostedLayerSelections())
        player->setPortalHostedLayerSelections(WTF::move(*selections));
#else
    bool hasPotentialOccluders = !m_hostedModels.isEmpty() || promotedChildRoots().size() > 1;
    player->setSelectedPortalPromotedChild((hasHostedSelectedChild && hasPotentialOccluders) ? m_selectedPromotedChild : std::nullopt);
#endif
}

static FloatSize graphicsLayerOffsetFromRenderer(const GraphicsLayer& graphicsLayer, const RenderLayer* layer)
{
    auto offset = graphicsLayer.offsetFromRenderer();
    if (layer) {
        if (auto* backing = layer->backing())
            offset += backing->subpixelOffsetFromRenderer();
    }
    return offset;
}

std::optional<Vector<PortalHostedLayerSelection>> SpatialPortalController::computeHostedLayerSelections() const
{
    if (!m_selectedPromotedChild)
        return Vector<PortalHostedLayerSelection> { };

    RefPtr element = m_portalElement;
    if (!element)
        return Vector<PortalHostedLayerSelection> { };

    RefPtr document = element->document();
    RefPtr frame = document->frame();
    if (!frame)
        return Vector<PortalHostedLayerSelection> { };

    RefPtr view = frame->view();
    if (document->needsStyleRecalc() || (view && view->needsLayout()))
        return std::nullopt;

    const auto& selection = frame->selection().selection();
    if (selection.isNone())
        return Vector<PortalHostedLayerSelection> { };

    auto selectedRootNodeID = *m_selectedPromotedChild;
    Color tintColor = SRGBA<uint8_t> { 0, 122, 255, 255 };
    if (selection.hasEditableStyle()) {
        if (RefPtr editableRoot = selection.rootEditableElement(); editableRoot && editableRoot->renderer()) {
            Color customColor = CaretBase::computeCaretColor(protect(editableRoot->renderer()->style()), editableRoot.get());
            if (customColor.isValid()) {
                if (!customColor.isVisible())
                    return Vector<PortalHostedLayerSelection> { };
                tintColor = customColor;
            }
        }
    }

    auto findOwningHostedNodeID = [&](const RenderObject& renderer) -> NodeIdentifier {
        for (CheckedPtr layer = renderer.enclosingLayer(); layer; layer = layer->parent()) {
            RefPtr layerElement = layer->renderer().element();
            if (!layerElement)
                continue;
            auto candidateID = layerElement->nodeIdentifier();
            if (m_promotedChildren.containsIf([&](const auto& child) { return child.rootNodeID == selectedRootNodeID && child.nodeID == candidateID; }))
                return candidateID;
            if (candidateID == selectedRootNodeID)
                break;
        }
        return selectedRootNodeID;
    };

    auto clipAndOffsetInHostedLayer = [](const RenderObject* clipStart, const RenderLayerModelObject& hostedRenderer, const PortalPromotedChild& hostedChild, FloatRect rectInHostedRenderer) -> std::optional<FloatRect> {
        for (CheckedPtr ancestor = clipStart ? clipStart->containingBlock() : nullptr; ancestor && ancestor != &hostedRenderer && !hostedRenderer.isDescendantOf(ancestor.get()); ancestor = ancestor->containingBlock()) {
            if (!ancestor->hasNonVisibleOverflow())
                continue;
            FloatRect clipRect = ancestor->localToContainerQuad(FloatQuad(FloatRect(ancestor->overflowClipRect({ }))), &hostedRenderer, MapCoordinatesMode::UseTransforms).boundingBox();
            rectInHostedRenderer.intersect(clipRect);
            if (rectInHostedRenderer.isEmpty())
                return std::nullopt;
        }

        FloatSize layerOffset;
        if (RefPtr graphicsLayer = hostedChild.layer)
            layerOffset = graphicsLayerOffsetFromRenderer(*graphicsLayer, hostedRenderer.layer());
        rectInHostedRenderer.move(-layerOffset);
        return rectInHostedRenderer;
    };

    auto mapLocalRectToHostedLayer = [&](const RenderObject& sourceRenderer, const FloatRect& localRect, const RenderLayerModelObject& hostedRenderer, const PortalPromotedChild& hostedChild) -> std::optional<FloatRect> {
        FloatRect mapped = sourceRenderer.localToContainerQuad(FloatQuad(localRect), &hostedRenderer, MapCoordinatesMode::UseTransforms).boundingBox();
        return clipAndOffsetInHostedLayer(&sourceRenderer, hostedRenderer, hostedChild, mapped);
    };

    Vector<PortalHostedLayerSelection> results;
    auto ensureSelectionEntry = [&](NodeIdentifier nodeID) -> PortalHostedLayerSelection& {
        auto index = results.findIf([&](const auto& item) {
            return item.nodeID == nodeID;
        });
        if (index != notFound)
            return results[index];
        results.append(PortalHostedLayerSelection { .nodeID = nodeID, .tintColor = tintColor });
        return results.last();
    };

    auto findPromotedChild = [&](NodeIdentifier nodeID) -> const PortalPromotedChild* {
        auto index = m_promotedChildren.findIf([&](const auto& item) {
            return item.rootNodeID == selectedRootNodeID && item.nodeID == nodeID && item.kind == PortalHostedLayerKind::Content;
        });
        return index != notFound ? &m_promotedChildren[index] : nullptr;
    };

    auto hostedRendererForNode = [](NodeIdentifier nodeID) -> RenderLayerModelObject* {
        RefPtr nodeElement = dynamicDowncast<Element>(Node::fromIdentifier(nodeID));
        return nodeElement ? dynamicDowncast<RenderLayerModelObject>(nodeElement->renderer()) : nullptr;
    };

    auto mapCaret = [&](const VisiblePosition& position) -> std::optional<std::pair<NodeIdentifier, FloatRect>> {
        RenderBlock* caretPainter = nullptr;
        LayoutRect localCaret = localCaretRectInRendererForCaretPainting(position, caretPainter);
        if (!caretPainter || localCaret.isEmpty())
            return std::nullopt;
        auto targetNodeID = findOwningHostedNodeID(*caretPainter);
        const auto* hostedChild = findPromotedChild(targetNodeID);
        if (!hostedChild)
            return std::nullopt;
        CheckedPtr hostedRenderer = hostedRendererForNode(targetNodeID);
        if (!hostedRenderer)
            return std::nullopt;
        FloatRect caretFloatRect(localCaret);
        if (caretFloatRect.width() < 2)
            caretFloatRect.setWidth(2);
        auto mapped = mapLocalRectToHostedLayer(*caretPainter, caretFloatRect, *hostedRenderer, *hostedChild);
        if (!mapped)
            return std::nullopt;
        return std::pair { targetNodeID, *mapped };
    };

    if (selection.isCaret() && selection.isContentEditable()) {
        if (auto mappedCaret = mapCaret(selection.visibleStart()))
            ensureSelectionEntry(mappedCaret->first).caretRect = mappedCaret->second;
    } else if (selection.isRange()) {
        if (auto selectedRange = selection.toNormalizedRange()) {
            RefPtr<Node> clipAnchorNode = selection.rootEditableElement();
            if (!clipAnchorNode)
                clipAnchorNode = selectedRange->start.container.ptr();
            CheckedPtr clipRenderer = clipAnchorNode ? clipAnchorNode->renderer() : nullptr;
            auto targetNodeID = clipRenderer ? findOwningHostedNodeID(*clipRenderer) : selectedRootNodeID;
            if (const auto* hostedChild = findPromotedChild(targetNodeID)) {
                if (CheckedPtr hostedRenderer = hostedRendererForNode(targetNodeID)) {
                    auto geometries = RenderObject::collectSelectionGeometries(*selectedRange).geometries;
                    for (const auto& geometry : borrow(geometries)) {
                        FloatRect unprojected = hostedRenderer->absoluteToLocalQuad(geometry.quad(), MapCoordinatesMode::UseTransforms).boundingBox();
                        if (unprojected.isEmpty())
                            continue;
                        if (auto mapped = clipAndOffsetInHostedLayer(clipRenderer.get(), *hostedRenderer, *hostedChild, unprojected))
                            ensureSelectionEntry(targetNodeID).highlightRects.append(*mapped);
                    }
                }
            }

            if (auto mappedStart = mapCaret(selection.visibleStart()))
                ensureSelectionEntry(mappedStart->first).startGrabberCaretRect = mappedStart->second;
            if (auto mappedEnd = mapCaret(selection.visibleEnd()))
                ensureSelectionEntry(mappedEnd->first).endGrabberCaretRect = mappedEnd->second;
        }
    }

    if (frame->editor().hasComposition()) {
        if (auto compositionRange = protect(frame->editor())->compositionRange()) {
            CheckedPtr compositionRenderer = compositionRange->start.container->renderer();
            auto targetNodeID = compositionRenderer ? findOwningHostedNodeID(*compositionRenderer) : selectedRootNodeID;
            if (const auto* hostedChild = findPromotedChild(targetNodeID)) {
                if (CheckedPtr hostedRenderer = hostedRendererForNode(targetNodeID)) {
                    auto geometries = RenderObject::collectSelectionGeometries(*compositionRange).geometries;
                    for (const auto& geometry : borrow(geometries)) {
                        FloatRect unprojected = hostedRenderer->absoluteToLocalQuad(geometry.quad(), MapCoordinatesMode::UseTransforms).boundingBox();
                        if (unprojected.isEmpty())
                            continue;
                        if (auto mapped = clipAndOffsetInHostedLayer(compositionRenderer.get(), *hostedRenderer, *hostedChild, unprojected))
                            ensureSelectionEntry(targetNodeID).highlightRects.append(*mapped);
                    }
                }
            }
        }
    }

    results.removeAllMatching([](const auto& item) {
        return item.isEmpty();
    });
    return results;
}

void SpatialPortalController::promotedChildDidPaint()
{
    if (RefPtr player = m_modelPlayer)
        player->portalPromotedChildDidPaint();
#if ENABLE(MODEL_PROCESS)
    if (m_selectedPromotedChild)
        updateSelectionOcclusionState();
#endif
}

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
void SpatialPortalController::promotedChildEventRegionDidChange()
{
    updatePortalInteractionLayers();
}
#endif

static TransformationMatrix rotationOf(const TransformationMatrix& transform)
{
    TransformationMatrix::Decomposed4Type decomposition;
    if (!transform.decompose4(decomposition))
        return { };
    return TransformationMatrix::fromQuaternion(decomposition.quaternion);
}

#if !HAVE(CORE_ANIMATION_SEPARATED_PORTALS)
// The distance, in CSS pixels, from the portal's center to the viewer that hosted content is projected for.
static constexpr double hostedContentViewerDistance()
{
    // The GPU process camera, 0.5 m in front of the portal.
    return 0.5 * CSS::pixelsPerCm * 100;
}
#endif

void SpatialPortalController::applyHostedContentOrbit(TransformationMatrix& transform) const
{
    TransformationMatrix orbit;
    if (m_resolvedPortalTransform) {
        orbit = rotationOf(*m_resolvedPortalTransform);
        if (auto contentRotation = rotationOf(m_portalTransform.contentTransform()).inverse())
            orbit.multiply(*contentRotation);
    }

    transform.scaleNonUniform(1, -1);
    transform.multiply(orbit);
    transform.multiply(m_portalTransform.transformAfterAuto);
    transform.scaleNonUniform(1, -1);
}

TransformationMatrix SpatialPortalController::hostedContentProjection() const
{
    RefPtr element = m_portalElement;
    CheckedPtr portalBox = element ? dynamicDowncast<RenderBox>(element->renderer()) : nullptr;
    if (!portalBox)
        return { };

    auto center = FloatRect { portalBox->paddingBoxRect() }.center();
    TransformationMatrix projection;
    projection.translate(center.x(), center.y());
#if !HAVE(CORE_ANIMATION_SEPARATED_PORTALS)
    projection.applyPerspective(hostedContentViewerDistance());
#endif
    applyHostedContentOrbit(projection);
    projection.translate(-center.x(), -center.y());
    return projection;
}

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
void SpatialPortalController::updatePortalInteractionLayers()
{
    RefPtr graphicsLayer = portalGraphicsLayer();
    if (!graphicsLayer)
        return;

    Markable<NodeIdentifier> volumetricSceneNodeID;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (RefPtr element = m_portalElement; element && ElementVolumetricScene::inVolumetricScene(*element))
        volumetricSceneNodeID = element->nodeIdentifier();
#endif

    RefPtr player = m_modelPlayer;
    if (!player || m_promotedChildren.isEmpty()) {
        graphicsLayer->setPortalInteractionLayers({ }, volumetricSceneNodeID);
        return;
    }

    auto size = portalContentSize();
    float width = size.width().toFloat();
    float height = size.height().toFloat();

    TransformationMatrix portalToLayer;
    portalToLayer.translate(width / 2, height / 2);
    applyHostedContentOrbit(portalToLayer);
    portalToLayer.translate(-width / 2, -height / 2);

    Vector<PortalInteractionLayer> layers;
    for (auto& child : m_promotedChildren) {
        if (child.kind != PortalHostedLayerKind::Content || !hostsPromotedChild(child.rootNodeID))
            continue;

        RefPtr childLayer = child.layer;
        if (!childLayer)
            continue;

        const auto& interactionRegions = childLayer->eventRegion().interactionRegions();
        if (interactionRegions.isEmpty())
            continue;

        auto quadRect = child.quadRectInChildSpace;
        if (quadRect.isEmpty())
            continue;

        TransformationMatrix transform;
        if (auto anchoredTransform = player->anchoredPromotedChildTransform(child.rootNodeID))
            transform = *anchoredTransform;
        else {
            transform = portalToLayer;
            transform.translate(child.childOriginInPortal.x(), child.childOriginInPortal.y());
        }
        transform.multiply(child.transform);
        transform.translate(quadRect.x(), quadRect.y());

        layers.append({
            .nodeID = child.nodeID,
            .size = quadRect.size(),
            .transform = transform,
            .interactionRegions = interactionRegions,
        });
    }

    graphicsLayer->setPortalInteractionLayers(layers, volumetricSceneNodeID);
}
#endif

std::optional<TransformationMatrix> SpatialPortalController::anchoredPromotedChildProjection(NodeIdentifier rootNodeID) const
{
    RefPtr player = m_modelPlayer;
    auto anchoredTransform = player ? player->anchoredPromotedChildTransform(rootNodeID) : std::nullopt;
    if (!anchoredTransform)
        return std::nullopt;

    RefPtr element = m_portalElement;
    CheckedPtr portalBox = element ? dynamicDowncast<RenderBox>(element->renderer()) : nullptr;
    if (!portalBox)
        return std::nullopt;

    auto center = FloatRect { portalBox->paddingBoxRect() }.center();
    TransformationMatrix projection;
    projection.translate(center.x(), center.y());
#if !HAVE(CORE_ANIMATION_SEPARATED_PORTALS)
    projection.applyPerspective(hostedContentViewerDistance());
#endif
    projection.translate(-center.x(), -center.y());
    projection.translate(portalBox->borderLeft().toFloat(), portalBox->borderTop().toFloat());
    projection.multiply(*anchoredTransform);
    return projection;
}

bool SpatialPortalController::canHostPromotedChild(const RenderLayerModelObject& renderer)
{
    if (renderer.isTransparent() || renderer.hasMask() || renderer.hasClip() || renderer.hasClipPath() || renderer.hasFilter() || renderer.hasBackdropFilter() || renderer.hasBlendMode() || renderer.hasReflection())
        return false;

    if (renderer.style().backfaceVisibility() == BackfaceVisibility::Hidden)
        return false;

    auto styleable = Styleable::fromRenderer(renderer);
    auto* effectStack = styleable ? styleable->keyframeEffectStack() : nullptr;
    if (!effectStack)
        return true;

    constexpr std::array layerEffectProperties { CSSPropertyID::Opacity, CSSPropertyID::Filter, CSSPropertyID::BackdropFilter, CSSPropertyID::WebkitBackdropFilter, CSSPropertyID::ClipPath, CSSPropertyID::MixBlendMode };
    return !std::ranges::any_of(layerEffectProperties, [&](auto property) {
        return effectStack->isCurrentlyAffectingProperty(property);
    });
}

static bool canFlattenThroughGraphicsLayer(const GraphicsLayer& layer)
{
    return !layer.masksToBounds() && !layer.maskLayer() && layer.opacity() == 1 && layer.filters().isEmpty() && layer.backdropFilters().isEmpty() && layer.boundsOrigin().isZero();
}

static TransformationMatrix transformInParentGraphicsLayer(const GraphicsLayer& layer, const TransformationMatrix* customTransform, bool ignoresParentPerspective)
{
    TransformationMatrix transform { layer.position().x(), layer.position().y() };

    auto& currentTransform = customTransform ? *customTransform : layer.transform();
    if (!currentTransform.isIdentity()) {
        FloatPoint3D anchorPoint = layer.anchorPoint();
        anchorPoint.scale(layer.size().width(), layer.size().height(), 1);
        transform.translate3d(anchorPoint.x(), anchorPoint.y(), anchorPoint.z());
        transform.multiply(currentTransform);
        transform.translate3d(-anchorPoint.x(), -anchorPoint.y(), -anchorPoint.z());
    }

    if (RefPtr parent = layer.parent(); parent && !ignoresParentPerspective && parent->hasNonIdentityChildrenTransform()) {
        FloatPoint3D parentAnchorPoint = parent->anchorPoint();
        parentAnchorPoint.scale(parent->size().width(), parent->size().height(), 1);
        transform.translateRight3d(-parentAnchorPoint.x(), -parentAnchorPoint.y(), -parentAnchorPoint.z());
        transform = parent->childrenTransform() * transform;
        transform.translateRight3d(parentAnchorPoint.x(), parentAnchorPoint.y(), parentAnchorPoint.z());
    }

    return transform;
}

std::optional<TransformationMatrix> SpatialPortalController::transformForHostedLayer(RenderLayer& layer, RenderLayer& promotedChild, bool* isAnimating)
{
    auto promotedChildTransform = transformForPromotedChild(promotedChild.renderer(), isAnimating);
    if (&layer == &promotedChild)
        return promotedChildTransform;

    auto* backing = layer.backing();
    auto* promotedChildBacking = promotedChild.backing();
    if (!backing || !promotedChildBacking)
        return std::nullopt;

    RefPtr promotedChildGraphicsLayer = promotedChildBacking->graphicsLayer();
    RefPtr graphicsLayer = backing->graphicsLayer();
    CheckedPtr<RenderLayer> owner = &layer;
    CheckedPtr nextCompositedAncestor = layer.ancestorCompositingLayer();
    TransformationMatrix layerToPromotedChild;

    RefPtr<GraphicsLayer> outermostFlatteningLayer;
    for (RefPtr current = graphicsLayer->parent(); current; current = current->parent()) {
        if (!current->preserves3D())
            outermostFlatteningLayer = current;
        if (current == promotedChildGraphicsLayer)
            break;
    }
    bool parentIsInSpatialContext = !outermostFlatteningLayer;

    while (graphicsLayer != promotedChildGraphicsLayer) {
        RefPtr parent = graphicsLayer->parent();
        if (!parent)
            return std::nullopt;

        std::optional<TransformationMatrix> animatedTransform;
        if (owner && owner->transform() && protect(owner->compositor())->isRunningTransformAnimation(owner->renderer())) {
            animatedTransform = owner->currentTransform(Style::TransformResolver::individualTransformOperations);
            if (isAnimating)
                *isAnimating = true;
        }

        layerToPromotedChild = transformInParentGraphicsLayer(*graphicsLayer, animatedTransform ? &*animatedTransform : nullptr, parentIsInSpatialContext) * layerToPromotedChild;
        if (!parent->preserves3D())
            layerToPromotedChild.flatten();
        if (parent == outermostFlatteningLayer)
            parentIsInSpatialContext = true;

        owner = nullptr;
        if (nextCompositedAncestor && nextCompositedAncestor->backing() && parent == nextCompositedAncestor->backing()->graphicsLayer()) {
            owner = nextCompositedAncestor;
            nextCompositedAncestor = owner == &promotedChild ? nullptr : owner->ancestorCompositingLayer();
        }

        if (parent != promotedChildGraphicsLayer && !canFlattenThroughGraphicsLayer(*parent))
            return std::nullopt;

        graphicsLayer = WTF::move(parent);
    }

    auto offsetFromRenderer = graphicsLayerOffsetFromRenderer(*promotedChildGraphicsLayer, &promotedChild);
    promotedChildTransform.translate(offsetFromRenderer.width(), offsetFromRenderer.height());
    promotedChildTransform.multiply(layerToPromotedChild);
    return promotedChildTransform;
}

TransformationMatrix SpatialPortalController::transformForPromotedChild(RenderLayerModelObject& renderer, bool* isAnimating)
{
    CheckedPtr layer = renderer.layer();
    if (!layer || !layer->transform())
        return { };

    if (!protect(layer->compositor())->isRunningTransformAnimation(renderer))
        return *layer->transform();

    auto animatedStyle = renderer.animatedStyle();
    if (!animatedStyle)
        return *layer->transform();

    if (isAnimating)
        *isAnimating = true;

    TransformationMatrix transform;
    layer->updateTransformFromStyle(transform, *animatedStyle, Style::TransformResolver::allTransformOperations);
    return transform;
}

void SpatialPortalController::pushPromotedChildrenToPlayer()
{
    if (m_isSuspended || m_isBeingDestroyed)
        return;

    if (m_promotedChildren.isEmpty()) {
        if (RefPtr player = m_modelPlayer)
            player->setPortalPromotedChildren({ });
        return;
    }

    if (!isPortalVisible())
        return;

    RefPtr player = ensureModelPlayer();
    if (!player)
        return;

    sizeMayHaveChanged();
    player->setPortalPromotedChildren(m_promotedChildren);
    scheduleAnchorUpdate();
}

bool SpatialPortalController::refreshPromotedChildTransforms()
{
    bool didChange = false;
    bool isAnimating = false;
    for (auto& child : borrow(m_promotedChildren)) {
        CheckedPtr layer = layerForNode(child.nodeID);
        CheckedPtr promotedChild = layerForNode(child.rootNodeID);
        if (!layer || !promotedChild)
            continue;

#if ENABLE(VIDEO)
        if (child.kind == PortalHostedLayerKind::Video) {
            if (RefPtr video = dynamicDowncast<HTMLVideoElement>(layer->renderer().element()); video && !video->paused() && !video->ended())
                isAnimating = true;
        }
#endif

        auto transform = transformForHostedLayer(*layer, *promotedChild, &isAnimating);
        if (!transform || *transform == child.transform)
            continue;

        child.transform = *transform;
        didChange = true;
    }

    if (didChange) {
        if (RefPtr player = m_modelPlayer)
            player->setPortalPromotedChildren(m_promotedChildren);
        notifySelectionProjectionChanged();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        updatePortalInteractionLayers();
#endif
    }

    return isAnimating;
}

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

void SpatialPortalController::environmentMapStyleDidChange()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    protect(element->document())->queueTask(TaskSource::ModelElement, [weakThis = WeakPtr { *this }] {
        if (CheckedPtr controller = weakThis.get())
            controller->updateEnvironmentMap();
    });
}

void SpatialPortalController::updateEnvironmentMap()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    CheckedPtr style = element->existingComputedStyle();
    if (!style)
        return;

    auto& environmentMap = style->environmentMap();

    auto kind = EnvironmentMapKind::Default;
    URL url;
    if (environmentMap.isNone())
        kind = EnvironmentMapKind::None;
    else if (!environmentMap.isAuto()) {
        if (auto resolvedURL = resolvedEnvironmentMapURL(*element, environmentMap)) {
            kind = EnvironmentMapKind::Custom;
            url = WTF::move(*resolvedURL);
        }
    }

    if (m_environmentMapKind == kind && m_environmentMapURL == url)
        return;

    m_environmentMapKind = kind;
    m_environmentMapURL = WTF::move(url);
    m_environmentMapData = nullptr;
    m_environmentMapFailed = false;

    if (RefPtr loader = m_environmentMapLoader)
        loader->cancel();

    if (m_environmentMapKind != EnvironmentMapKind::Custom) {
        if (RefPtr player = m_modelPlayer)
            pushEnvironmentMapToPlayer(*player);
        return;
    }

    startEnvironmentMapLoad();
}

void SpatialPortalController::startEnvironmentMapLoad()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    if (!m_environmentMapLoader)
        lazyInitialize(m_environmentMapLoader, EnvironmentMapLoader::create());

    RefPtr loader = m_environmentMapLoader;
    loader->load(*element, m_environmentMapURL, [weakThis = WeakPtr { *this }, url = m_environmentMapURL](RefPtr<SharedBuffer>&& data) {
        if (CheckedPtr controller = weakThis.get())
            controller->environmentMapDidLoad(url, WTF::move(data));
    });
}

void SpatialPortalController::environmentMapDidLoad(const URL& url, RefPtr<SharedBuffer>&& data)
{
    if (m_environmentMapKind != EnvironmentMapKind::Custom || m_environmentMapURL != url)
        return;

    m_environmentMapData = WTF::move(data);
    m_environmentMapFailed = !m_environmentMapData;

    if (m_environmentMapFailed)
        RELEASE_LOG_ERROR(ModelElement, "%p - SpatialPortalController failed to load the environment map, falling back to the default lighting", this);

    if (RefPtr player = m_modelPlayer)
        pushEnvironmentMapToPlayer(*player);
}

void SpatialPortalController::pushEnvironmentMapToPlayer(ModelPlayer& player) const
{
    switch (m_environmentMapKind) {
    case EnvironmentMapKind::None:
        player.disableEnvironmentMap();
        return;

    case EnvironmentMapKind::Default:
        player.enableSystemEnvironmentMap();
        return;

    case EnvironmentMapKind::Custom:
        if (RefPtr environmentMapData = m_environmentMapData)
            player.setEnvironmentMap(environmentMapData.releaseNonNull(), m_environmentMapURL);
        else if (m_environmentMapFailed)
            player.enableSystemEnvironmentMap();
        return;
    }
}

String SpatialPortalController::effectiveEnvironmentMapForTesting() const
{
    if (RefPtr player = m_modelPlayer)
        return player->environmentMapForTesting();

    return "no player"_s;
}

#endif // ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

#if ENABLE(MODEL_PROCESS)
void SpatialPortalController::sceneGraphAsTextForTesting(std::optional<NodeIdentifier> rootNode, const ModelSceneGraphAsTextOptions& options, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr player = m_modelPlayer;
    if (!player) {
        completionHandler({ });
        return;
    }

    updateAnchors();

    Vector<std::pair<NodeIdentifier, String>> labels;
    unsigned treeOrderPosition = 0;
    for (Ref model : hostedModelsInTreeOrder())
        labels.append({ model->nodeIdentifier(), model->dumpLabelForTesting(++treeOrderPosition) });

    // The layers of promoted children are labeled by the elements they belong to.
    unsigned promotedPosition = 0;
    for (auto& child : m_promotedChildren) {
        if (labels.containsIf([&](auto& label) { return label.first == child.nodeID; }))
            continue;
        RefPtr element = dynamicDowncast<Element>(Node::fromIdentifier(child.nodeID));
        if (!element)
            continue;
        ++promotedPosition;
        auto& id = element->getIdAttribute();
        labels.append({ child.nodeID, id.isEmpty() ? makeString(element->localName(), '[', promotedPosition, ']') : makeString('#', id) });
    }

    player->sceneGraphAsTextForTesting(rootNode, WTF::move(labels), options, WTF::move(completionHandler));
}

void SpatialPortalController::layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr player = m_modelPlayer;
    if (!player) {
        completionHandler({ });
        return;
    }

    player->layerTreeAsTextForTesting(options, WTF::move(completionHandler));
}
#endif

void SpatialPortalController::updateGestureHandling()
{
    bool shouldHandleGesture = m_portalAction != PortalActionKind::None;
    if (m_handlesGesture == shouldHandleGesture)
        return;

    m_handlesGesture = shouldHandleGesture;

    if (!shouldHandleGesture)
        cancelGesture();

#if ENABLE(GPU_PROCESS_MODEL) || ENABLE(TOUCH_EVENTS)
    if (RefPtr element = m_portalElement; element && !m_isBeingDestroyed) {
        if (!m_eventListener)
            lazyInitialize(m_eventListener, SpatialPortalEventListener::create(*this));

        auto updateListener = [&](const AtomString& eventName) {
            if (shouldHandleGesture)
                element->addEventListener(eventName, *m_eventListener, { });
            else
                element->removeEventListener(eventName, *m_eventListener, { });
        };

        auto& names = eventNames();
#if ENABLE(GPU_PROCESS_MODEL)
        updateListener(names.mousedownEvent);
        updateListener(names.mousemoveEvent);
        updateListener(names.mouseupEvent);
#endif
#if ENABLE(TOUCH_EVENTS)
        updateListener(names.touchstartEvent);
        updateListener(names.touchmoveEvent);
        updateListener(names.touchendEvent);
        updateListener(names.touchcancelEvent);
#endif
    }
#endif

#if ENABLE(MODEL_PROCESS)
    if (RefPtr page = m_page.get()) {
        if (shouldHandleGesture)
            page->incrementModelElementCount();
        else
            page->decrementModelElementCount();
    }
#endif
}

void SpatialPortalController::handleGestureEvent(Event& event)
{
    RefPtr element = m_portalElement;
    RefPtr player = m_modelPlayer;
    if (!element || !player || !player->supportsMouseInteraction())
        return;

    m_interactionGesture.handleEvent(*element, *player, event, [&](FloatPoint) {
        RefPtr target = dynamicDowncast<Element>(event.target());
        if (target != element) {
            RefPtr model = dynamicDowncast<HTMLModelElement>(target);
            if (!model || model->lastRegisteredPortalController() != this)
                return false;
        }

#if ENABLE(TOUCH_EVENTS)
        auto isTouchNearActiveSelectionHandle = [&] {
            RefPtr touchEvent = dynamicDowncast<TouchEvent>(event);
            if (!touchEvent)
                return false;

            RefPtr frame = element->document().frame();
            if (!frame)
                return false;

            const auto& selection = frame->selection().selection();
            RefPtr anchorNode = selection.start().anchorNode();
            if (!anchorNode || !element->isShadowIncludingInclusiveAncestorOf(anchorNode.get()))
                return false;

            FloatPoint touchPoint(touchEvent->absoluteLocation());
            auto isTouchNearCaretBounds = [&](const IntRect& caretBounds, float padding) {
                if (caretBounds.isEmpty())
                    return false;
                FloatRect hitArea(caretBounds);
                hitArea.inflate(padding);
                return hitArea.contains(touchPoint);
            };

            static constexpr float selectionHandleHitTestPadding = 44;
            static constexpr float caretHandleHitTestPadding = 32;
            if (selection.isRange()) {
                return isTouchNearCaretBounds(selection.visibleStart().absoluteCaretBounds(), selectionHandleHitTestPadding)
                    || isTouchNearCaretBounds(selection.visibleEnd().absoluteCaretBounds(), selectionHandleHitTestPadding);
            }
            if (selection.isCaret() && selection.isContentEditable())
                return isTouchNearCaretBounds(frame->selection().absoluteCaretBounds(), caretHandleHitTestPadding);
            return false;
        };

        if (isTouchNearActiveSelectionHandle())
            return false;
#endif

        return true;
    });
}

void SpatialPortalController::cancelGesture()
{
    RefPtr player = m_modelPlayer;
    m_interactionGesture.cancel(player.get());
}

#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)

CheckedPtr<SpatialPortalController> SpatialPortalController::interactiveControllerForHitTestedElement(Element* element)
{
    if (!element)
        return nullptr;

    CheckedPtr controller = element->spatialPortalController();
    if (!controller) {
        if (RefPtr model = dynamicDowncast<HTMLModelElement>(*element))
            controller = model->lastRegisteredPortalController();
    }

    if (!controller || !controller->supportsInteraction())
        return nullptr;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (controller->presentationMode() == ModelPresentationMode::Volumetric)
        return nullptr;
#endif

    return controller;
}

bool SpatialPortalController::supportsInteraction() const
{
    return m_portalAction != PortalActionKind::None;
}

void SpatialPortalController::beginStageModeTransform(const TransformationMatrix& transform)
{
    if (RefPtr player = m_modelPlayer)
        player->beginStageModeTransform(transform);
}

void SpatialPortalController::updateStageModeTransform(const TransformationMatrix& transform)
{
    if (RefPtr player = m_modelPlayer)
        player->updateStageModeTransform(transform);
}

void SpatialPortalController::endStageModeInteraction()
{
    if (RefPtr player = m_modelPlayer)
        player->endStageModeInteraction();
}

#endif

void SpatialPortalController::deleteModelPlayer()
{
    bool hadModelPlayer = !!m_modelPlayer;
    if (RefPtr player = std::exchange(m_modelPlayer, nullptr)) {
        if (!m_isBeingDestroyed && m_portalAction == PortalActionKind::Orbit)
            m_savedPortalOrbitRotation = player->portalOrbitRotation();
        cancelGesture();
        if (RefPtr provider = m_modelPlayerProvider.get())
            provider->deleteModelPlayer(*player);
    }
    for (auto& hostedModel : m_hostedModels.values()) {
        hostedModel.loadedModel = nullptr;

        hostedModel.anchorNode = std::nullopt;
        hostedModel.anchorPlacement = { };
        hostedModel.anchorWarningIssued = false;
    }
    m_promotedChildAnchors.clear();

    m_lastPushedContentSize = std::nullopt;
    m_resolvedPortalTransform = std::nullopt;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    m_needsVolumetricSceneReconnection = false;
#endif

    if (hadModelPlayer && !m_isBeingDestroyed)
        hostedPromotedChildrenDidChange();
}

void SpatialPortalController::unloadChildModel(NodeIdentifier nodeID)
{
    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end())
        return;

    it->value.placeholder = nullptr;

    if (!it->value.loadedModel)
        return;

    it->value.loadedModel = nullptr;
    it->value.isHidden = false;
    it->value.anchorNode = std::nullopt;
    it->value.anchorPlacement = { };

    if (RefPtr player = m_modelPlayer)
        player->unload(nodeID);
}

void SpatialPortalController::saveChildState(NodeIdentifier nodeID, HostedModel& hostedModel, bool onSuspend)
{
    RefPtr player = m_modelPlayer;
    if (!player || !hostedModel.loadedModel)
        return;

    auto animationState = player->currentAnimationState(nodeID);
    auto transformState = player->currentTransformState(nodeID);
    if (!animationState || !transformState)
        return;

    hostedModel.placeholder = PlaceholderModelPlayer::create(onSuspend, *animationState, WTF::move(*transformState));
}

void SpatialPortalController::unloadAllChildModels()
{
    if (!m_modelPlayer)
        return;

    for (auto& entry : m_hostedModels)
        saveChildState(entry.key, entry.value, /* onSuspend */ false);

    deleteModelPlayer();
}

void SpatialPortalController::childWasSuspended(HTMLModelElement& child)
{
    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    auto nodeID = child.nodeIdentifier();
    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end())
        return;

    saveChildState(nodeID, it->value, /* onSuspend */ true);
    it->value.loadedModel = nullptr;
    player->unload(nodeID);

    for (auto& hostedModel : m_hostedModels.values()) {
        if (hostedModel.loadedModel)
            return;
    }

    if (m_promotedChildren.isEmpty())
        deleteModelPlayer();
}

LayoutSize SpatialPortalController::portalContentSize() const
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return { };
    if (CheckedPtr box = dynamicDowncast<RenderBox>(element->renderer()))
        return box->paddingBoxRect().size();
    return { };
}

void SpatialPortalController::configureGraphicsLayer(GraphicsLayer& graphicsLayer, const Color& backgroundColor, GraphicsLayer* selectionLayer, GraphicsLayer* selectionMaskLayer)
{
    if (!hasPortalContent()) {
        if (selectionLayer)
            selectionLayer->setMaskLayer(nullptr);
        graphicsLayer.removeModelContents();
        return;
    }

    RefPtr player = ensureModelPlayer();
    if (!player)
        return;

    player->configureGraphicsLayer(graphicsLayer, {
        .model = nullptr,
        .contentSize = portalContentSize(),
        .contentOrigin = LayoutPoint(graphicsLayer.contentsRect().location()),
        .backgroundColor = backgroundColor,
        .isInteractive = false,
#if ENABLE(MODEL_ELEMENT_PORTAL)
        .hasPortal = true, // N/A
#endif
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        .presentationMode = m_presentationMode,
#endif
    });
    player->configurePortalSelectionLayers(selectionLayer, selectionMaskLayer);
    updateSelectionOcclusionState();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

void SpatialPortalController::sizeMayHaveChanged()
{
    updatePortalTransform();

    auto size = portalContentSize();
    if (!size.isEmpty())
        loadChildModelsIfReady();

    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    if (m_lastPushedContentSize == size)
        return;

    m_lastPushedContentSize = size;
    player->sizeDidChange(size);
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

void SpatialPortalController::modelDidFinishLoading(ModelPlayer& player, NodeIdentifier nodeID)
{
    RefPtr child = hostedModelElement(nodeID);
    if (!child)
        return;

    child->didFinishLoadingInsidePortal();

    reconfigurePortalLayer();

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (&player != m_modelPlayer)
        return;

    if (!std::exchange(m_needsVolumetricSceneReconnection, false))
        return;

    if (m_presentationMode != ModelPresentationMode::Volumetric)
        return;

    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    if (RefPtr page = element->document().page())
        page->chrome().client().reconnectVolumetricSceneForElement(*element);
#else
    UNUSED_PARAM(player);
#endif
}

void SpatialPortalController::modelDidFailLoading(ModelPlayer&, NodeIdentifier nodeID, const ResourceError& error)
{
    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end())
        return;

    it->value.loadedModel = nullptr;

    if (RefPtr child = it->value.element.get())
        child->didFailLoadingInsidePortal(error);
}

void SpatialPortalController::childTransformDidChange(HTMLModelElement& model, const TransformationMatrix& transform)
{
    auto nodeID = model.nodeIdentifier();
    if (hostedModelElement(nodeID) != &model)
        return;

    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    if (!player->supportsTransform(transform)) {
        logWarning(*player, "Ignoring a transform on a <model> inside a spatial portal: only uniform, shear-free transforms are supported."_s);
        return;
    }

    player->setEntityTransform(nodeID, transform);

    model.didUpdateEntityTransformInsidePortal(transform);
}

HTMLModelElement* SpatialPortalController::anchorModelForChild(NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    if (it == m_hostedModels.end() || !it->value.anchorNode)
        return nullptr;

    return hostedModelElement(*it->value.anchorNode);
}

HTMLModelElement* SpatialPortalController::anchorModelForPromotedChild(NodeIdentifier rootNodeID) const
{
    auto it = m_promotedChildAnchors.find(rootNodeID);
    if (it == m_promotedChildAnchors.end() || !it->value.anchorNode)
        return nullptr;

    return hostedModelElement(*it->value.anchorNode);
}

auto SpatialPortalController::collectAnchorNames(const Vector<Ref<HTMLModelElement>>& modelsInTreeOrder) -> AnchorsByName
{
    AnchorsByName anchorsByName;

    for (Ref candidate : modelsInTreeOrder) {
        CheckedPtr candidateStyle = candidate->computedStyle();
        if (!candidateStyle)
            continue;

        for (auto& scopedName : candidateStyle->anchorNamesOutOfLine())
            anchorsByName.add(Style::ResolvedScopedName::createFromScopedName(candidate, scopedName), Vector<NodeIdentifier> { }).iterator->value.append(candidate->nodeIdentifier());
    }

    return anchorsByName;
}

std::optional<NodeIdentifier> SpatialPortalController::anchorNodeForName(const Element& element, const Style::ScopedName& anchorName, const AnchorsByName& anchorsByName)
{
    auto it = anchorsByName.find(Style::ResolvedScopedName::createFromScopedName(element, anchorName));
    if (it == anchorsByName.end())
        return std::nullopt;

    for (auto candidateID : it->value | std::views::reverse) {
        if (candidateID != element.nodeIdentifier())
            return candidateID;
    }

    return std::nullopt;
}

bool SpatialPortalController::anchorChainReaches(NodeIdentifier startNode, NodeIdentifier targetNode, const AnchorsByName& anchorsByName) const
{
    auto currentNode = startNode;

    for (unsigned step = 0; step <= m_hostedModels.size(); ++step) {
        if (currentNode == targetNode)
            return true;

        RefPtr current = hostedModelElement(currentNode);
        if (!current)
            return false;

        CheckedPtr currentStyle = current->computedStyle();
        if (!currentStyle || currentStyle->positionContextOutOfLine() != PositionContextType::Anchor)
            return false;

        auto anchorName = currentStyle->positionAnchorOutOfLine().tryName();
        if (!anchorName)
            return false;

        auto nextNode = anchorNodeForName(*current, *anchorName, anchorsByName);
        if (!nextNode)
            return false;

        currentNode = *nextNode;
    }

    return false;
}

SpatialPortalController::AnchorResolution SpatialPortalController::resolvedAnchorNode(const Element& element, const Style::ComputedStyle& style, const AnchorsByName& anchorsByName) const
{
    auto anchorName = style.positionAnchorOutOfLine().tryName();
    if (!anchorName)
        return { };

    if (style.positionContextOutOfLine() != PositionContextType::Anchor) {
        if (!is<HTMLModelElement>(element))
            return { };
        return { { }, "position-anchor on a <model> inside a spatial portal has no effect without position-context: anchor."_s };
    }

    auto anchorNode = anchorNodeForName(element, *anchorName, anchorsByName);
    if (!anchorNode)
        return { { }, makeString("No other <model> in this spatial portal has anchor-name: "_s, anchorName->name, '.') };

    if (anchorChainReaches(*anchorNode, element.nodeIdentifier(), anchorsByName))
        return { { }, makeString("Ignoring position-anchor: "_s, anchorName->name, " because it would create a cycle between anchored models."_s) };

    return { anchorNode, { } };
}

auto SpatialPortalController::resolvedAnchor(const Element& element, const Style::ComputedStyle& style, const AnchorsByName& anchorsByName, bool& warningIssued) const -> ResolvedAnchor
{
    auto resolution = resolvedAnchorNode(element, style, anchorsByName);

    if (resolution.node)
        warningIssued = false;
    else if (!resolution.warning.isNull() && !warningIssued) {
        warningIssued = true;
        addConsoleWarning(resolution.warning);
    }

    String placement;
    if (resolution.node) {
        if (auto attachment = style.positionAnchorOutOfLine().tryAttachment())
            placement = attachment->value;
    }

    return { resolution.node, WTF::move(placement) };
}

void SpatialPortalController::updateAnchorForChild(const HTMLModelElement& model, HostedModel& hostedModel, const Style::ComputedStyle& style, const AnchorsByName& anchorsByName)
{
    auto anchor = resolvedAnchor(model, style, anchorsByName, hostedModel.anchorWarningIssued);

    if (hostedModel.anchorNode == anchor.node && hostedModel.anchorPlacement == anchor.placement)
        return;

    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    hostedModel.anchorNode = anchor.node;
    hostedModel.anchorPlacement = anchor.placement;

    player->setAnchor(model.nodeIdentifier(), anchor.node, anchor.placement);
}

void SpatialPortalController::updatePromotedChildAnchors(const AnchorsByName& anchorsByName)
{
    RefPtr player = m_modelPlayer;
    if (!player)
        return;

    auto roots = promotedChildRoots();
    for (auto rootNodeID : roots) {
        RefPtr element = dynamicDowncast<Element>(Node::fromIdentifier(rootNodeID));
        CheckedPtr renderer = element ? element->renderer() : nullptr;
        if (!renderer)
            continue;

        auto& state = m_promotedChildAnchors.add(rootNodeID, PromotedChildAnchor { }).iterator->value;
        auto anchor = resolvedAnchor(*element, protect(renderer->style()), anchorsByName, state.anchorWarningIssued);
        if (state.anchorNode == anchor.node && state.anchorPlacement == anchor.placement)
            continue;

        state.anchorNode = anchor.node;
        state.anchorPlacement = WTF::move(anchor.placement);
        player->setPromotedChildAnchor(rootNodeID, state.anchorNode, state.anchorPlacement);
    }

    m_promotedChildAnchors.removeIf([&](auto& entry) {
        if (roots.contains(entry.key))
            return false;
        if (entry.value.anchorNode)
            player->setPromotedChildAnchor(entry.key, std::nullopt, { });
        return true;
    });
}

void SpatialPortalController::updateAnchors()
{
    if (!m_modelPlayer)
        return;

    auto models = hostedModelsInTreeOrder();
    auto anchorsByName = collectAnchorNames(models);

    for (Ref model : models) {
        auto it = m_hostedModels.find(model->nodeIdentifier());
        if (it == m_hostedModels.end())
            continue;

        CheckedPtr style = model->computedStyle();
        if (!style)
            continue;

        updateAnchorForChild(model, it->value, *style, anchorsByName);
    }

    updatePromotedChildAnchors(anchorsByName);
}

void SpatialPortalController::scheduleAnchorUpdate()
{
    if (m_anchorUpdateScheduled)
        return;

    RefPtr portalElement = m_portalElement.get();
    if (!portalElement)
        return;

    m_anchorUpdateScheduled = true;
    Node::queueTaskKeepingNodeAlive(*portalElement, TaskSource::ModelElement, [](Element& element) {
        if (CheckedPtr controller = element.spatialPortalController()) {
            controller->m_anchorUpdateScheduled = false;
            controller->updateAnchors();
        }
    });
}

void SpatialPortalController::modelDidUnload(ModelPlayer& player)
{
    //  Mirrors HTMLModelElement::didUnload().
    if (m_modelPlayer != &player)
        return;

    unloadAllChildModels();
    // FIXME: rdar://148027600 Prevent infinite reloading of model.
    loadChildModelsIfReady();
    pushPromotedChildrenToPlayer();
}

void SpatialPortalController::modelDidUpdate(ModelPlayer&)
{
    reconfigurePortalLayer();
}

void SpatialPortalController::modelDidUpdatePortalTransform(ModelPlayer& player, const TransformationMatrix& transform)
{
    if (&player != m_modelPlayer)
        return;

    if (m_resolvedPortalTransform == transform)
        return;

    m_resolvedPortalTransform = transform;
    notifySelectionProjectionChanged();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

void SpatialPortalController::modelDidUpdateAnchoredPortalChildTransforms(ModelPlayer& player)
{
    if (&player != m_modelPlayer)
        return;

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    updatePortalInteractionLayers();
#endif
}

// Mirrors HTMLModelElement::logWarning().
void SpatialPortalController::addConsoleWarning(const String& warningMessage) const
{
    RefPtr element = m_portalElement;
    if (!element)
        return;

    Ref document = element->document();
    document->addConsoleMessage(MessageSource::Rendering, MessageLevel::Warning, warningMessage);
}

void SpatialPortalController::logWarning(ModelPlayer& player, const String& warningMessage)
{
    ASSERT_UNUSED(player, &player == m_modelPlayer);

    addConsoleWarning(warningMessage);
}

void SpatialPortalController::reconfigurePortalLayer()
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return;

    CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(element->renderer());
    if (!renderer || renderer->renderTreeBeingDestroyed())
        return;

    renderer->contentChanged(ContentChangeType::Model);
}

RefPtr<GraphicsLayer> SpatialPortalController::portalGraphicsLayer() const
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return nullptr;

    CheckedPtr renderLayerModelObject = dynamicDowncast<RenderLayerModelObject>(element->renderer());
    if (!renderLayerModelObject || !renderLayerModelObject->isComposited())
        return nullptr;

    return renderLayerModelObject->layer()->backing()->graphicsLayer();
}

bool SpatialPortalController::isPortalVisible() const
{
    RefPtr element = m_portalElement.get();
    if (!element)
        return false;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    // The portal's inline box is blank while its content is presented elsewhere, so scrolling it away must not
    // unload what that scene is showing.
    if (m_presentationMode != ModelPresentationMode::Inline)
        return true;
#endif
    return !protect(element->document())->hidden() && m_isIntersectingViewport;
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void SpatialPortalController::setPresentationMode(ModelPresentationMode mode)
{
    if (m_presentationMode == mode)
        return;

    m_presentationMode = mode;
    reconfigurePortalLayer();
    portalVisibilityChanged();
}

#endif

} // namespace WebCore

#endif // ENABLE(SPATIAL_PORTAL)
