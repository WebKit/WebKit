/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "HTMLModelElement.h"

#if ENABLE(MODEL_ELEMENT)

#include "ARKitBadgeSystemImage.h"
#include "AbortSignal.h"
#include "CSSPropertyParserConsumer+ColorInlines.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "DOMMatrixReadOnly.h"
#include "DOMPointReadOnly.h"
#include "DOMPromiseProxy.h"
#include "DiagnosticLoggingClient.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentView.h"
#include "ElementChildIteratorInlines.h"
#include "ElementInlines.h"
#include "EventHandler.h"
#include "EventNames.h"
#include "Exception.h"
#include "FloatPoint3D.h"
#include "FloatRect.h"
#include "FrameDestructionObserverInlines.h"
#include "GCWeak.h"
#include "GraphicsContext.h"
#include "GraphicsLayer.h"
#include "HTMLAnchorElement.h"
#include "HTMLModelElementCamera.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "HTMLSourceElement.h"
#include "ImageBuffer.h"
#include "JSDOMConvertBoolean.h"
#include "JSDOMConvertNumbers.h"
#include "JSDOMPromiseDeferred.h"
#include "JSEventTarget.h"
#include "JSHTMLModelElement.h"
#include "JSHTMLModelElementCamera.h"
#include "LayoutRect.h"
#include "LayoutSize.h"
#include "LazyLoadElementObserver.h"
#include "LegacySchemeRegistry.h"
#include "Logging.h"
#include "MIMESniffer.h"
#include "MIMETypeRegistry.h"
#include "MediaQueryEvaluator.h"
#include "Model.h"
#include "ModelPlayer.h"
#include "ModelPlayerAnimationState.h"
#include "ModelPlayerGraphicsLayerConfiguration.h"
#include "ModelPlayerProvider.h"
#include "ModelPlayerTransformState.h"
#include "MouseEvent.h"
#include "Page.h"
#include "PlaceholderModelPlayer.h"
#include "PlatformScreen.h"
#include "Quirks.h"
#include "RenderBoxInlines.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerModelObject.h"
#include "RenderModel.h"
#include "RenderReplaced.h"
#include "ScreenProperties.h"
#include "ScriptController.h"
#include "Settings.h"
#include "TaskSource.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/HeapInlines.h>
#include <WebCore/HTTPStatusCodes.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/text/MakeString.h>

#if ENABLE(MODEL_CONTEXT)
#include "ModelContext.h"
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#include "DocumentImmersive.h"
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include "Chrome.h"
#include "ChromeClient.h"
#include "ElementVolumetricScene.h"
#endif

#if ENABLE(SPATIAL_PORTAL)
#include "ElementAncestorIteratorInlines.h"
#include "SpatialPortalController.h"
#include "StyleEnvironmentMap.h"
#include "StyleTransformResolver.h"
#include "TransformOperationData.h"
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
#include "EnvironmentMapLoader.h"
#endif

namespace WebCore {

using namespace HTMLNames;

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLModelElement);

static_assert(gcWeakPtrBasesAreValid<HTMLModelElement>());

static const Seconds reloadModelDelay { 1_s };

#if ENABLE(TOUCH_EVENTS)
class HTMLModelElementEventListener final : public EventListener {
public:
    static Ref<HTMLModelElementEventListener> create()
    {
        return adoptRef(*new HTMLModelElementEventListener());
    }

    void handleEvent(ScriptExecutionContext&, Event&) override { }

private:
    explicit HTMLModelElementEventListener()
        : EventListener(EventListener::CPPEventListenerType)
    { }
};
#endif

HTMLModelElement::HTMLModelElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document, { TypeFlag::HasCustomStyleResolveCallbacks, TypeFlag::HasDidMoveToNewDocument })
    , ActiveDOMObject(document)
    , m_readyPromise { makeUniqueRef<ReadyPromise>(*this, &HTMLModelElement::readyPromiseResolve) }
#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    , m_entityTransform(DOMMatrixReadOnly::create(TransformationMatrix::identity, DOMMatrixReadOnly::Is2D::No))
#endif
#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    , m_boundingBoxCenter(DOMPointReadOnly::create({ }))
    , m_boundingBoxExtents(DOMPointReadOnly::create({ }))
#endif
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    , m_environmentMapReadyPromise(makeUniqueRef<EnvironmentMapPromise>())
#endif
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    , m_screenPropertiesChangedObserver(ScreenPropertiesChangedObserver::create([weakThis = GCWeak { *this }](PlatformDisplayID displayID) {
        auto* protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        auto platformScreen = PlatformScreen::singleton();
        if (auto* data = platformScreen->screenData(displayID))
            protectedThis->updateScreenHeadroom(data->currentEDRHeadroom, data->suppressEDR);
    }))
#endif
{
    m_hasFallbackContentQuirk = document.quirks().shouldRenderModelElementFallbackContentQuirk();

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    if (RefPtr screenPropertiesChangedObserver = m_screenPropertiesChangedObserver)
        document.addScreenPropertiesChangedObserver(*screenPropertiesChangedObserver);
#endif
}

HTMLModelElement::~HTMLModelElement()
{
    CachedResource::removeClientsDestroyedByGCAfterSweep(WTF::move(m_resource));
    m_loadModelTimer = nullptr;
    deferUntilAfterSweep([modelPlayerProvider = m_modelPlayerProvider, modelPlayer = std::exchange(m_modelPlayer, nullptr), pendingModelPlayer = std::exchange(m_pendingModelPlayer, nullptr)] {
        RefPtr provider = modelPlayerProvider;
        if (!provider)
            return;
#if ENABLE(GPU_PROCESS_MODEL)
        if (pendingModelPlayer)
            provider->deleteModelPlayer(*pendingModelPlayer);
#else
        UNUSED_PARAM(pendingModelPlayer);
#endif
        if (modelPlayer)
            provider->deleteModelPlayer(*modelPlayer);
    });
}

HTMLModelElement& HTMLModelElement::create(const QualifiedName& tagName, Document& document)
{
    auto& model = *new HTMLModelElement(tagName, document);
    model.suspendIfNeeded();
    return model;
}

void HTMLModelElement::suspend(ReasonForSuspension reasonForSuspension)
{
    RELEASE_LOG(ModelElement, "%p - HTMLModelElement::suspend(): %d", this, static_cast<int>(reasonForSuspension));

    if (reasonForSuspension != ReasonForSuspension::BackForwardCache)
        return;

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get()) {
        controller->childWasSuspended(*this);
        return;
    }
#endif

    unloadModelPlayer(true);
}

void HTMLModelElement::resume()
{
    RELEASE_LOG(ModelElement, "%p - HTMLModelElement::resume()", this);

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get()) {
        controller->childVisibilityStateChanged(*this);
        return;
    }
#endif

    startLoadModelTimer();
}

RefPtr<Model> HTMLModelElement::model() const
{
    if (!m_dataComplete)
        return nullptr;

    return m_model;
}

NODELETE static bool isSupportedModelType(const AtomString& type)
{
    return type.isEmpty() || MIMETypeRegistry::isSupportedModelMIMEType(type);
}

auto HTMLModelElement::selectModelSource() const -> SelectedModelSource
{
    // FIXME: This should probably work more like media element resource
    // selection, where if a <source> element fails to load, an error event
    // is dispatched to it, and we continue to try subsequent <source>s.

    if (!document().hasBrowsingContext())
        return { };

    bool isSTLEnabled = document().settings().modelElementSTLEnabled();
    auto& surfaceColor = isSTLEnabled ? attributeWithoutSynchronization(surfacecolorAttr) : nullAtom();

    if (auto src = getNonEmptyURLAttribute(srcAttr); src.isValid())
        return { WTF::move(src), surfaceColor };

    auto& document = this->document();
    for (auto& element : childrenOfType<HTMLSourceElement>(*this)) {
        auto& type = element.attributeWithoutSynchronization(typeAttr);
        if (!isSupportedModelType(type))
            continue;

        if (MIMETypeRegistry::isSTLMIMEType(type) && !isSTLEnabled)
            continue;

        auto& queries = element.parsedMediaAttribute(document);
        if (!queries.isEmpty() && !MQ::MediaQueryEvaluator { screenAtom(), document }.evaluate(queries))
            continue;

        auto rawSrc = element.attributeWithoutSynchronization(srcAttr).string().trim(isASCIIWhitespace);
        if (!rawSrc.isEmpty()) {
            if (auto src = document.encodingParseURL(rawSrc); src.isValid()) {
                bool mayBeSTL = isSTLEnabled && (type.isEmpty() || MIMETypeRegistry::isSTLMIMEType(type));
                if (!mayBeSTL)
                    return { WTF::move(src), nullAtom() };
                auto& sourceSurfaceColor = element.attributeWithoutSynchronization(surfacecolorAttr);
                return { WTF::move(src), sourceSurfaceColor.isNull() ? surfaceColor : sourceSurfaceColor };
            }
        }
    }

    return { };
}

void HTMLModelElement::sourcesChanged()
{
    auto [url, surfaceColor] = selectModelSource();
    setSource(url, surfaceColor);
}

CachedResourceRequest HTMLModelElement::createResourceRequest(const URL& resourceURL, FetchOptions::Destination destination)
{
    ResourceLoaderOptions options = CachedResourceLoader::defaultCachedResourceOptions();
    options.destination = destination;
    options.sameOriginDataURLFlag = SameOriginDataURLFlag::Set;

    auto crossOriginAttribute = parseCORSSettingsAttribute(attributeWithoutSynchronization(HTMLNames::crossoriginAttr));
    // Make sure CORS is always enabled by passing a non-null cross origin attribute
    auto& document = this->document();
    if (crossOriginAttribute.isNull()) {
        Ref documentOrigin = document.securityOrigin();
        if (LegacySchemeRegistry::shouldTreatURLSchemeAsCORSEnabled(documentOrigin->protocol()) || documentOrigin->protocol() != resourceURL.protocol())
            crossOriginAttribute = "anonymous"_s;
    }
    auto request = createPotentialAccessControlRequest(ResourceRequest { URL { resourceURL } }, WTF::move(options), document, crossOriginAttribute);
    request.setInitiator(*this);

    return request;
}

void HTMLModelElement::setSource(const URL& url, const AtomString& surfaceColor)
{
    if (url == m_sourceURL && surfaceColor == m_surfaceColor)
        return;

    bool rendersFallbackContentBefore = rendersFallbackContent();
    m_sourceURL = url;
    m_surfaceColor = surfaceColor;

    m_data.reset();
    m_dataMemoryCost.store(0, std::memory_order_relaxed);
    m_dataComplete = false;
    m_model = nullptr;
    m_originalMIMEType = String();

    if (RefPtr resource = std::exchange(m_resource, nullptr))
        resource->removeClient(*this);

#if ENABLE(GPU_PROCESS_MODEL)
    deletePendingModelPlayer();
    if (url.isEmpty())
        deleteModelPlayer();
#else
    deleteModelPlayer();
#endif

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    m_entityTransform = DOMMatrixReadOnly::create(TransformationMatrix::identity, DOMMatrixReadOnly::Is2D::No);
#endif
#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    m_boundingBoxCenter = DOMPointReadOnly::create({ });
    m_boundingBoxExtents = DOMPointReadOnly::create({ });
#endif

    if (!m_readyPromise->isFulfilled())
        m_readyPromise->reject(Exception { ExceptionCode::AbortError });

    triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "The model URL was updated"_s });

    m_readyPromise = makeUniqueRef<ReadyPromise>(*this, &HTMLModelElement::readyPromiseResolve);
    m_shouldCreateModelPlayerUponRendererAttachment = false;

    if (rendersFallbackContent() != rendersFallbackContentBefore)
        invalidateStyleAndRenderersForSubtree();

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = findPortalController())
        controller->childModelDidChange(*this);
#endif

    if (m_sourceURL.isEmpty()) {
        ActiveDOMObject::queueTaskToDispatchEvent(*this, TaskSource::DOMManipulation, Event::create(eventNames().errorEvent, Event::CanBubble::No, Event::IsCancelable::No));
        reportExtraMemoryCost();
        return;
    }

    if (shouldDeferLoading())
        return;

    sourceRequestResource();
}

HTMLModelElement& HTMLModelElement::readyPromiseResolve()
{
    return *this;
}

// MARK: - VisibilityChangeClient overrides.

void HTMLModelElement::visibilityStateChanged()
{
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    ElementVolumetricScene::documentVisibilityDidChange(*this);
#endif

    updatePlayerVisibility();
}

void HTMLModelElement::updatePlayerVisibility()
{
#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get()) {
        controller->childVisibilityStateChanged(*this);

        if (!isVisible()) {
            m_loadModelTimer = nullptr;
            return;
        }

        if (isModelDeferred()) {
            if (controller->isPortalVisible())
                sourceRequestResource();
            else
                startLoadModelTimer();
        }
        return;
    }
#endif

    RefPtr modelPlayer = m_modelPlayer;
    if (modelPlayer)
        modelPlayer->visibilityStateDidChange();

    if (!isVisible()) {
        m_loadModelTimer = nullptr;
        return;
    }

    if (modelPlayer && !modelPlayer->isPlaceholder())
        return;

    startLoadModelTimer();
}

// MARK: - DOM overrides.

void HTMLModelElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    ActiveDOMObject::didMoveToNewDocument(newDocument);
    HTMLElement::didMoveToNewDocument(oldDocument, newDocument);
    m_hasFallbackContentQuirk = newDocument.quirks().shouldRenderModelElementFallbackContentQuirk();
    sourcesChanged();
}

// MARK: - Rendering overrides.

RenderPtr<RenderElement> HTMLModelElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition& position)
{
#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal())
        return nullptr;
#endif

    if (rendersFallbackContent())
        return HTMLElement::createElementRenderer(WTF::move(style), position);

    if (RefPtr page = document().page()) {
        if (RefPtr provider = page->modelPlayerProvider(); provider && !provider->isAvailable())
            return HTMLElement::createElementRenderer(WTF::move(style), position);
    }
    return createRenderer<RenderModel>(*this, WTF::move(style));
}

bool HTMLModelElement::isReplaced(const Style::ComputedStyle*) const
{
    return !rendersFallbackContent();
}

bool HTMLModelElement::rendersFallbackContent() const
{
    return m_hasFallbackContentQuirk && m_sourceURL.isEmpty();
}

bool HTMLModelElement::rendererIsNeeded(const Style::ComputedStyle& style)
{
#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal())
        return false;
#endif
    return HTMLElement::rendererIsNeeded(style);
}

ModelPlayer* HTMLModelElement::effectiveModelPlayer() const
{
    if (m_modelPlayer)
        return m_modelPlayer.get();

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get())
        return controller->playerForChild(nodeIdentifier());
#endif

    return nullptr;
}

#if ENABLE(SPATIAL_PORTAL)
const Element* HTMLModelElement::findPortalAncestor() const
{
    if (!document().settings().spatialPortalEnabled())
        return nullptr;

    for (auto& ancestor : ancestorsOfType<Element>(*this)) {
        if (ancestor.establishesSpatialPortal())
            return &ancestor;
    }

    return nullptr;
}

bool HTMLModelElement::isInsidePortal() const
{
    return !!findPortalAncestor();
}

void HTMLModelElement::displayInsidePortalMayHaveChanged()
{
    queueTaskKeepingObjectAlive(*this, TaskSource::DOMManipulation, [](auto& element) {
        if (CheckedPtr controller = element.findPortalController())
            controller->childModelDidChange(element);
    });
}

SpatialPortalController* HTMLModelElement::findPortalController() const
{
    auto* ancestor = findPortalAncestor();
    return ancestor ? ancestor->spatialPortalController() : nullptr;
}

SpatialPortalController* HTMLModelElement::lastRegisteredPortalController() const
{
    return m_lastRegisteredPortalController.get();
}

void HTMLModelElement::updateEntityTransformFromCSS()
{
    CheckedPtr controller = findPortalController();
    if (!controller)
        return;

    CheckedPtr style = computedStyle();
    if (!style)
        return;

    using TransformOption = Style::TransformResolver::Option;
    auto transform = Style::TransformResolver::computeTransform(*style, TransformOperationData(FloatRect { }), { TransformOption::Translate, TransformOption::Rotate, TransformOption::Scale });

    controller->childTransformDidChange(*this, transform);
}

void HTMLModelElement::updateAnchorFromCSS()
{
    if (CheckedPtr controller = findPortalController())
        controller->scheduleAnchorUpdate();
}

void HTMLModelElement::updateSpatialPortalController()
{
    CheckedPtr controller = findPortalController();

    if (CheckedPtr previous = m_lastRegisteredPortalController.get(); previous && previous.get() != controller.get())
        previous->unregisterChildModel(*this);

    if (controller) {
        m_lastRegisteredPortalController = *controller;
        controller->registerChildModel(*this);
    } else
        m_lastRegisteredPortalController = nullptr;
}

void HTMLModelElement::didFinishLoadingInsidePortal()
{
    reportExtraMemoryCost();
    if (!m_readyPromise->isFulfilled())
        m_readyPromise->resolve(*this);
}

void HTMLModelElement::didFailLoadingInsidePortal(const ResourceError&)
{
    if (!m_readyPromise->isFulfilled())
        m_readyPromise->reject(Exception { ExceptionCode::AbortError });

    m_dataMemoryCost.store(0, std::memory_order_relaxed);
    reportExtraMemoryCost();
}

void HTMLModelElement::didUpdateEntityTransformInsidePortal(const TransformationMatrix& transform)
{
    m_entityTransform = DOMMatrixReadOnly::create(transform, DOMMatrixReadOnly::Is2D::No);
}

void HTMLModelElement::spatialPortalContextDidChange()
{
    updateSpatialPortalController();

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    updateStageMode();
#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP) && ENABLE(SPATIAL_PORTAL)
    environmentMapStyleDidChange();
#endif

    queueTaskKeepingObjectAlive(*this, TaskSource::DOMManipulation, [](auto& element) {
        element.deletePendingModelPlayer();
        element.deleteModelPlayer();
        element.m_shouldCreateModelPlayerUponRendererAttachment = true;
        element.invalidateStyleAndRenderersForSubtree();

        if (CheckedPtr controller = element.findPortalController())
            controller->childModelDidChange(element);
    });
}
#endif

void HTMLModelElement::didAttachRenderers()
{
#if ENABLE(MODEL_PROCESS)
    if (RefPtr page = document().page()) {
        page->incrementModelElementCount();
        m_didIncrementModelElementCount = true;
    }
#endif

    if (!m_shouldCreateModelPlayerUponRendererAttachment)
        return;

    m_shouldCreateModelPlayerUponRendererAttachment = false;
    createModelPlayer();
}

void HTMLModelElement::willDetachRenderers()
{
#if ENABLE(MODEL_PROCESS)
    if (RefPtr page = document().page(); m_didIncrementModelElementCount && page)
        page->decrementModelElementCount();
    m_didIncrementModelElementCount = false;
#endif

#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal()) {
        clearDisplayContentsOrNoneStyle();
        displayInsidePortalMayHaveChanged();
    }
#endif
}

// MARK: - CachedRawResourceClient overrides.

void HTMLModelElement::dataReceived(CachedResource& resource, const SharedBuffer& buffer)
{
    if (&resource == m_resource)
        m_data.append(buffer);
    else
        ASSERT_NOT_REACHED();
}

void HTMLModelElement::notifyFinished(CachedResource& resource, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    if (&resource == m_resource)
        modelResourceFinished();
}

// MARK: - ModelPlayerClient overrides.

void HTMLModelElement::didFinishLoading(ModelPlayer& modelPlayer, NodeIdentifier nodeID)
{
    if (nodeID != nodeIdentifier()) {
        ASSERT_NOT_REACHED();
        return;
    }

#if ENABLE(GPU_PROCESS_MODEL)
    if (&modelPlayer == m_pendingModelPlayer) {
        // The pending player has finished loading. Promote it to live and
        // tear down the previous one. Re-run configureGraphicsLayer with the
        // new player BEFORE destroying the old one so the layer's contents
        // are atomically re-pointed to the new model surface.
        RefPtr oldPlayer = m_modelPlayer;
        m_modelPlayer = std::exchange(m_pendingModelPlayer, nullptr);

        if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
            renderer->modelChanged();

        if (oldPlayer) {
            if (RefPtr provider = m_modelPlayerProvider)
                provider->deleteModelPlayer(*oldPlayer);
        }

        reportExtraMemoryCost();
        if (!m_readyPromise->isFulfilled())
            m_readyPromise->resolve(*this);
        triggerModelPlayerCreationCallbacksIfNeeded(RefPtr<ModelPlayer> { m_modelPlayer });
        return;
    }
#else
    ASSERT_UNUSED(modelPlayer, &modelPlayer == m_modelPlayer);
#endif

    reportExtraMemoryCost();

    if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
        renderer->modelChanged();
    if (!m_readyPromise->isFulfilled())
        m_readyPromise->resolve(*this);

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (m_presentationMode == ModelPresentationMode::Volumetric) {
        if (RefPtr page = document().page())
            page->chrome().client().reconnectVolumetricSceneForElement(*this);
    }
#endif
}

void HTMLModelElement::didFailLoading(ModelPlayer& modelPlayer, NodeIdentifier nodeID, const ResourceError&)
{
    if (nodeID != nodeIdentifier()) {
        ASSERT_NOT_REACHED();
        return;
    }

#if ENABLE(GPU_PROCESS_MODEL)
    if (&modelPlayer == m_pendingModelPlayer) {
        // The pending reload failed. Tear down only the pending player and
        // keep the existing live player on screen.
        deletePendingModelPlayer();
        if (!m_readyPromise->isFulfilled())
            m_readyPromise->reject(Exception { ExceptionCode::AbortError });
        reportExtraMemoryCost();
        return;
    }
#else
    ASSERT_UNUSED(modelPlayer, &modelPlayer == m_modelPlayer);
#endif

    if (!m_readyPromise->isFulfilled())
        m_readyPromise->reject(Exception { ExceptionCode::AbortError });

    deleteModelPlayer();

    m_dataMemoryCost.store(0, std::memory_order_relaxed);
    reportExtraMemoryCost();
}

#if ENABLE(MODEL_PROCESS)

void HTMLModelElement::didConvertModelData(ModelPlayer& modelPlayer, Ref<SharedBuffer>&& convertedData, const String& convertedMIMEType)
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (&modelPlayer != m_modelPlayer && &modelPlayer != m_pendingModelPlayer)
        return;
#else
    ASSERT_UNUSED(modelPlayer, &modelPlayer == m_modelPlayer);
#endif
    ASSERT(m_dataComplete);

    RELEASE_LOG(ModelElement, "%p - HTMLModelElement::didConvertModelData: Received converted model data, size=%zu mimeType=%s", this, convertedData->size(), convertedMIMEType);

    m_model = Model::create(WTF::move(convertedData), String { convertedMIMEType }, URL { m_sourceURL }, std::nullopt, true /* isConverted */);
    m_dataMemoryCost.store(m_model->data()->size(), std::memory_order_relaxed);
    reportExtraMemoryCost();
}

#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

void HTMLModelElement::didFinishEnvironmentMapLoading(ModelPlayer&, bool succeeded)
{
    if (m_environmentMapKind == EnvironmentMapKind::Custom && !m_environmentMapReadyPromise->isFulfilled()) {
        if (succeeded)
            m_environmentMapReadyPromise->resolve();
        else {
            m_environmentMapReadyPromise->reject(Exception { ExceptionCode::AbortError });
            m_environmentMapDataMemoryCost.store(0, std::memory_order_relaxed);
        }
        reportExtraMemoryCost();
    }
}

#endif

void HTMLModelElement::didUnload(ModelPlayer& modelPlayer)
{
    if (m_modelPlayer != &modelPlayer)
        return;

    unloadModelPlayer(false);

    if (!isVisible())
        return;

    // FIXME: rdar://148027600 Prevent infinite reloading of model.
    startLoadModelTimer();
}

void HTMLModelElement::didUpdate(ModelPlayer& modelPlayer)
{
#if ENABLE(GPU_PROCESS_MODEL)
    // Pending-player updates do not yet contribute to the rendered layer;
    // ignore them until the swap in didFinishLoading().
    if (&modelPlayer != m_modelPlayer)
        return;
#else
    ASSERT_UNUSED(modelPlayer, &modelPlayer == m_modelPlayer);
#endif

    if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
        renderer->modelChanged();
}

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)

void HTMLModelElement::didUpdateEntityTransform(ModelPlayer&, NodeIdentifier nodeID, const TransformationMatrix& transform)
{
    if (nodeID != nodeIdentifier()) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_entityTransform = DOMMatrixReadOnly::create(transform, DOMMatrixReadOnly::Is2D::No);
}

#endif

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)

void HTMLModelElement::didUpdateBoundingBox(ModelPlayer&, NodeIdentifier nodeID, const FloatPoint3D& center, const FloatPoint3D& extents)
{
    if (nodeID != nodeIdentifier()) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_boundingBoxCenter = DOMPointReadOnly::fromFloatPoint(center);
    m_boundingBoxExtents = DOMPointReadOnly::fromFloatPoint(extents);
}

#endif

Document* HTMLModelElement::modelPlayerDocument() const
{
    return &document();
}

RefPtr<GraphicsLayer> HTMLModelElement::graphicsLayer() const
{
    auto* page = document().page();
    if (!page)
        return nullptr;

    auto* renderLayerModelObject = dynamicDowncast<RenderLayerModelObject>(this->renderer());
    if (!renderLayerModelObject)
        return nullptr;

    if (!renderLayerModelObject->isComposited())
        return nullptr;

    return renderLayerModelObject->layer()->backing()->graphicsLayer();
}

bool HTMLModelElement::isVisible() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (auto* portal = findPortalAncestor()) {
        if (CheckedPtr controller = portal->spatialPortalController())
            return controller->isPortalVisible();
        return !document().hidden();
    }
#endif
    bool isVisibleInline = !document().hidden() && m_isIntersectingViewport;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    return isVisibleInline || m_presentationMode != ModelPresentationMode::Inline;
#else
    return isVisibleInline;
#endif
}

void HTMLModelElement::logWarning(ModelPlayer& modelPlayer, const String& warningMessage)
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (&modelPlayer != m_modelPlayer && &modelPlayer != m_pendingModelPlayer)
        return;
#else
    ASSERT_UNUSED(modelPlayer, &modelPlayer == m_modelPlayer);
#endif

    document().addConsoleMessage(MessageSource::Rendering, MessageLevel::Warning, warningMessage);
}

// MARK: - ModelPlayer support

void HTMLModelElement::modelDidChange()
{
    RefPtr page = document().page();
    if (!page) {
        if (!m_readyPromise->isFulfilled())
            m_readyPromise->reject(Exception { ExceptionCode::AbortError });
        triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "Model not associated with a page"_s });
        return;
    }

#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal()) {
        if (CheckedPtr controller = findPortalController())
            controller->childModelDidChange(*this);
        return;
    }
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    bool hasRenderer = this->renderer() || m_presentationMode != ModelPresentationMode::Inline;
#else
    bool hasRenderer = this->renderer();
#endif
    if (!hasRenderer) {
        m_shouldCreateModelPlayerUponRendererAttachment = true;
        triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "Model cannot be rendered"_s });
        return;
    }

    createModelPlayer();
}

void HTMLModelElement::createModelPlayer()
{
    RefPtr model = m_model;
    if (!model)
        return;

#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal())
        return triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "Model is hosted by a spatial portal"_s });
#endif

    if (modelContainerSizeIsEmpty())
        return triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "Model container size is empty"_s });

#if ENABLE(GPU_PROCESS_MODEL)
    // If a live player is already showing content, route the new player into
    // m_pendingModelPlayer so the existing compositing layer keeps rendering
    // until the new player has finished loading. The swap happens in
    // didFinishLoading().
    bool routingToPending = !!m_modelPlayer;
    if (routingToPending)
        deletePendingModelPlayer();
#else
    RefPtr modelPlayer = m_modelPlayer;
    if (modelPlayer)
        deleteModelPlayer();
#endif

    ASSERT(document().page());

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)
    m_entityTransform = DOMMatrixReadOnly::create(TransformationMatrix::identity, DOMMatrixReadOnly::Is2D::No);
#endif

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)
    m_boundingBoxCenter = DOMPointReadOnly::create({ });
    m_boundingBoxExtents = DOMPointReadOnly::create({ });
#endif

    if (!m_modelPlayerProvider)
        m_modelPlayerProvider = document().page()->modelPlayerProvider();

#if ENABLE(GPU_PROCESS_MODEL)
    RefPtr<ModelPlayer> modelPlayer;
#endif
    if (RefPtr modelPlayerProvider = m_modelPlayerProvider) {
        modelPlayer = modelPlayerProvider->createModelPlayer(*this);
#if ENABLE(GPU_PROCESS_MODEL)
        if (routingToPending)
            m_pendingModelPlayer = modelPlayer.copyRef();
        else
            m_modelPlayer = modelPlayer.copyRef();
#else
        m_modelPlayer = modelPlayer.copyRef();
#endif
    }
    if (!modelPlayer) {
        if (!m_readyPromise->isFulfilled())
            m_readyPromise->reject(Exception { ExceptionCode::AbortError });
        triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "Model player creation failed"_s });
        return;
    }

    auto nodeID = nodeIdentifier();

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    applyInitialAnimationState(*modelPlayer);
#endif

#if ENABLE(MODEL_ELEMENT_PORTAL)
    modelPlayer->setHasPortal(hasPortal());
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    modelPlayer->setStageMode(stageMode());
#endif

#if ENABLE(GPU_PROCESS_MODEL) && HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    modelPlayer->setDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR);
#endif

    // FIXME: We need to tell the player if the size changes as well, so passing this
    // in with load probably doesn't make sense.
    bool isForImmersive = false;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    isForImmersive = m_presentationMode == ModelPresentationMode::Immersive;
#endif
    modelPlayer->load(nodeID, *model, contentSize(), isForImmersive);

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (m_environmentMapKind == EnvironmentMapKind::None)
        modelPlayer->disableEnvironmentMap();
    if (RefPtr environmentMapData = std::exchange(m_environmentMapData, nullptr))
        modelPlayer->setEnvironmentMap(environmentMapData.releaseNonNull(), m_environmentMapURL);
    else if (!m_environmentMapURL.isEmpty())
        environmentMapRequestResource();
#endif

#if ENABLE(GPU_PROCESS_MODEL)
    if (!routingToPending)
        triggerModelPlayerCreationCallbacksIfNeeded(WTF::move(modelPlayer));
#else
    triggerModelPlayerCreationCallbacksIfNeeded(WTF::move(modelPlayer));
#endif
}

void HTMLModelElement::deleteModelPlayer()
{
    auto deleteModelPlayerBlock = [weakThis = GCWeak { *this }, modelPlayerProvider = protect(m_modelPlayerProvider), modelPlayer = protect(m_modelPlayer)] {
        if (modelPlayerProvider && modelPlayer)
            modelPlayerProvider->deleteModelPlayer(*modelPlayer);

        auto* protectedThis = weakThis.get();
        if (protectedThis && protectedThis->m_modelPlayer == modelPlayer)
            protectedThis->m_modelPlayer = nullptr;
    };

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    // Let the document trigger the model player deletion after transitioning out the immersive element if needed
    RefPtr documentImmersive = document().immersiveIfExists();
    if (m_presentationMode == ModelPresentationMode::Immersive && documentImmersive)
        return documentImmersive->exitRemovedImmersiveElementIfNeeded(this, WTF::move(deleteModelPlayerBlock));
#endif
    deleteModelPlayerBlock();
}

void HTMLModelElement::deletePendingModelPlayer()
{
#if ENABLE(GPU_PROCESS_MODEL)
    RefPtr pendingPlayer = std::exchange(m_pendingModelPlayer, nullptr);
    if (!pendingPlayer)
        return;
    if (RefPtr provider = m_modelPlayerProvider)
        provider->deleteModelPlayer(*pendingPlayer);
#endif
}

void HTMLModelElement::unloadModelPlayer(bool onSuspend)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer || modelPlayer->isPlaceholder())
        return;

    auto nodeID = nodeIdentifier();
    auto animationState = modelPlayer->currentAnimationState(nodeID);
    auto transformState = modelPlayer->currentTransformState(nodeID);
    if (!animationState || !transformState) {
        RELEASE_LOG(ModelElement, "%p - HTMLModelElement: Model player cannot handle temporary unload", this);
        deleteModelPlayer();
        return;
    }

    RELEASE_LOG(ModelElement, "%p - HTMLModelElement: Temporarily unload model player: %p", this, modelPlayer.get());
    deleteModelPlayer();

    m_modelPlayer = PlaceholderModelPlayer::create(onSuspend, *animationState, WTF::move(*transformState));
}

void HTMLModelElement::reloadModelPlayer()
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement::reloadModelPlayer: no model player", this);
        createModelPlayer();
        return;
    }

    if (!modelPlayer->isPlaceholder()) {
        RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement::reloadModelPlayer: no placeholder to reload", this);
        return;
    }

    RefPtr model = m_model;
    if (!model) {
        RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement::reloadModelPlayer: no model to reload", this);
        return;
    }

    if (modelContainerSizeIsEmpty()) {
        RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement::reloadModelPlayer: model container size is empty", this);
        return;
    }

    ASSERT(document().page());

    auto nodeID = nodeIdentifier();
    auto animationState = modelPlayer->currentAnimationState(nodeID);
    auto transformState = modelPlayer->currentTransformState(nodeID);
    ASSERT(animationState && transformState);

#if ENABLE(MODEL_PROCESS) || ENABLE(GPU_PROCESS_MODEL)
    if (!m_modelPlayerProvider)
        m_modelPlayerProvider = document().page()->modelPlayerProvider();
#if ENABLE(GPU_PROCESS_MODEL)
    RefPtr<ModelPlayer> previousPlayer = modelPlayer;
#endif
    if (RefPtr modelPlayerProvider = m_modelPlayerProvider) {
        modelPlayer = modelPlayerProvider->createModelPlayer(*this);
#if ENABLE(GPU_PROCESS_MODEL)
        if (modelPlayer && previousPlayer)
            modelPlayer->adoptContentsDisplayDelegateFrom(*previousPlayer);
#endif
        m_modelPlayer = modelPlayer.copyRef();
    }
    if (!modelPlayer) {
        RELEASE_LOG_ERROR(ModelElement, "%p - HTMLModelElement: Failed to create model player to reload with", this);
        return;
    }
#endif

    RELEASE_LOG(ModelElement, "%p - HTMLModelElement: Reloading previous states to new model player: %p", this, modelPlayer.get());

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    modelPlayer->setDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR);
#endif

    modelPlayer->reload(nodeID, *model, contentSize(), *animationState, WTF::move(*transformState));

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (m_environmentMapKind == EnvironmentMapKind::None)
        modelPlayer->disableEnvironmentMap();
    if (RefPtr environmentMapData = std::exchange(m_environmentMapData, nullptr))
        modelPlayer->setEnvironmentMap(environmentMapData.releaseNonNull(), m_environmentMapURL);
    else if (!m_environmentMapURL.isEmpty())
        environmentMapRequestResource();
#endif
}

void HTMLModelElement::startLoadModelTimer()
{
    if (m_loadModelTimer)
        return;

    auto& document = this->document();
    Seconds delay = document.page() && document.page()->shouldDisableModelLoadDelaysForTesting() ? 0_s : reloadModelDelay;
    m_loadModelTimer = document.scheduleTask(delay, TaskSource::ModelElement, [weakThis = GCWeak { *this }] {
        if (auto* protectedThis = weakThis.get())
            protectedThis->loadModelTimerFired();
    });
}

void HTMLModelElement::loadModelTimerFired()
{
    m_loadModelTimer = nullptr;

    if (!isVisible())
        return;

    RELEASE_LOG(ModelElement, "%p - HTMLModelElement: Timer fired for loading model", this);

    if (isModelDeferred()) {
        sourceRequestResource();
        return;
    }

    reloadModelPlayer();
}

void HTMLModelElement::sizeMayHaveChanged()
{
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->sizeDidChange(contentSize());
    else
        createModelPlayer();
}

void HTMLModelElement::paintCurrentFrameInContext(GraphicsContext& context, const FloatRect& destinationRect)
{
    if (destinationRect.isEmpty() || context.paintingDisabled())
        return;

    RefPtr modelPlayer { m_modelPlayer };
    if (!modelPlayer)
        return;

    if (RefPtr imageBuffer { modelPlayer->snapshotCurrentFrame(destinationRect.size().scaled(document().deviceScaleFactor()), context.colorSpace()) })
        context.drawImageBuffer(*imageBuffer, destinationRect);
}

void HTMLModelElement::configureGraphicsLayer(GraphicsLayer& graphicsLayer, Color backgroundColor)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer)
        return;

    modelPlayer->configureGraphicsLayer(graphicsLayer, {
        .model = model(),
        .contentSize = contentSize(),
        .contentOrigin = { },
        .backgroundColor = backgroundColor,
        .isInteractive = isInteractive(),
#if ENABLE(MODEL_ELEMENT_PORTAL)
        .hasPortal = hasPortal(),
#endif
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        .presentationMode = m_presentationMode,
#endif
    });
}

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)

const DOMMatrixReadOnly& HTMLModelElement::entityTransform() const
{
    return m_entityTransform.get();
}

ExceptionOr<void> HTMLModelElement::setEntityTransform(const DOMMatrixReadOnly& transform)
{
#if ENABLE(SPATIAL_PORTAL)
    bool insidePortal = isInsidePortal();
#else
    constexpr bool insidePortal = false;
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    if (!insidePortal && canSetEntityTransform())
        return Exception { ExceptionCode::InvalidStateError, "Transform is read-only unless StageMode is set to 'none'"_s };
#endif

#if ENABLE(SPATIAL_PORTAL)
    if (insidePortal) {
        auto& document = this->document();
        document.updateStyleIfNeeded();

        CheckedPtr style = computedStyle();
        if (style && Style::TransformResolver::hasTransformRelatedProperty(*style))
            return Exception { ExceptionCode::InvalidStateError, "Transform is read-only while a CSS transform applies to a model inside a spatial portal"_s };
    }
#endif

    RefPtr player = effectiveModelPlayer();
    if (!player) {
#if ENABLE(SPATIAL_PORTAL)
        if (!insidePortal)
#endif
            ASSERT_NOT_REACHED();
        return Exception { ExceptionCode::UnknownError };
    }

    TransformationMatrix matrix = transform.transformationMatrix();

    if (!player->supportsTransform(matrix))
        return Exception { ExceptionCode::NotSupportedError };

    m_entityTransform = DOMMatrixReadOnly::create(matrix, DOMMatrixReadOnly::Is2D::No);
    player->setEntityTransform(nodeIdentifier(), matrix);

    return { };
}

#endif

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)

const DOMPointReadOnly& HTMLModelElement::boundingBoxCenter() const
{
    return m_boundingBoxCenter;
}

const DOMPointReadOnly& HTMLModelElement::boundingBoxExtents() const
{
    return m_boundingBoxExtents;
}

#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
bool HTMLModelElement::canSetEntityTransform() const
{
    return stageMode() != StageModeOperation::None;
}
#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)

bool HTMLModelElement::supportsStageModeInteraction() const
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (m_presentationMode == ModelPresentationMode::Immersive)
        return false;
#endif
    // Volumetric content is still interactive, in the volume. Callers exclude hit-tests over its blank inline box.
    return canSetEntityTransform();
}

void HTMLModelElement::beginStageModeTransform(const TransformationMatrix& transform)
{
    if (m_modelPlayer)
        m_modelPlayer->beginStageModeTransform(transform);

    logInteractionDiagnostic();
}

void HTMLModelElement::updateStageModeTransform(const TransformationMatrix& transform)
{
    if (m_modelPlayer)
        m_modelPlayer->updateStageModeTransform(transform);
}

void HTMLModelElement::endStageModeInteraction()
{
    if (m_modelPlayer)
        m_modelPlayer->endStageModeInteraction();
}

void HTMLModelElement::tryAnimateModelToFitPortal(bool handledDrag, CompletionHandler<void(bool)>&& completionHandler)
{
    if (hasPortal() && m_modelPlayer)
        return m_modelPlayer->animateModelToFitPortal(WTF::move(completionHandler));

    completionHandler(handledDrag);
}

void HTMLModelElement::resetModelTransformAfterDrag()
{
    if (hasPortal() && m_modelPlayer)
        m_modelPlayer->resetModelTransformAfterDrag();
}

#endif

// MARK: - Fullscreen support.

void HTMLModelElement::enterFullscreen()
{
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->enterFullscreen();
}

// MARK: - Interaction support.

bool HTMLModelElement::supportsDragging() const
{
    auto* modelPlayer = m_modelPlayer.get();
    if (!modelPlayer)
        return true;

    return modelPlayer->supportsDragging();
}

bool HTMLModelElement::isDraggableIgnoringAttributes() const
{
    return supportsDragging();
}

bool HTMLModelElement::isInteractive() const
{
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    return canSetEntityTransform();
#else
    return hasAttributeWithoutSynchronization(HTMLNames::interactiveAttr);
#endif
}

void HTMLModelElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == srcAttr || name == surfacecolorAttr)
        sourcesChanged();
    else if (name == interactiveAttr) {
        if (RefPtr modelPlayer = m_modelPlayer)
            modelPlayer->setInteractionEnabled(isInteractive());
    }
#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)
    else if (name == autoplayAttr)
        updateAutoplay();
    else if (name == loopAttr)
        updateLoop();
#endif
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    else if (name == environmentmapAttr)
        updateEnvironmentMap();
#endif
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    else if (name == stagemodeAttr)
        updateStageMode();
#endif
#if ENABLE(MODEL_ELEMENT_PORTAL)
    else if (document().settings().modelNoPortalAttributeEnabled() && name == noportalAttr)
        updateHasPortal();
#endif
    else
        HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void HTMLModelElement::defaultEventHandler(Event& event)
{
    HTMLElement::defaultEventHandler(event);

#if USE(SYSTEM_PREVIEW)
    // Swallow synthesized click events on the model body inside an <a rel="ar"> so they don't
    // bubble to the anchor and trigger AR Quick Look. Taps that land on the badge sub-rect ARE
    // allowed to reach the anchor (that's how AR is launched). We only intercept click here —
    // not touchstart/mousedown — so the visionOS gesture system still sees the initial touch
    // events and can drive stagemode="orbit" interaction. This must run BEFORE the
    // supportsMouseInteraction early-return below, because on visionOS ModelProcessModelPlayer
    // inherits supportsMouseInteraction() = false, which would otherwise skip all consumption.
    if (event.type() == eventNames().clickEvent) {
        if (auto* anchor = dynamicDowncast<HTMLAnchorElement>(parentElement()); anchor && anchor->isSystemPreviewLink()) {
            FloatPoint localPoint;
            if (auto* mouseEvent = dynamicDowncast<MouseEvent>(&event))
                localPoint = FloatPoint(mouseEvent->offsetX(), mouseEvent->offsetY());
            if (!isPointInSystemPreviewBadge(localPoint)) {
                event.preventDefault();
                event.setDefaultHandled();
                event.stopPropagation();
            }
        }
    }
#endif

    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer || !modelPlayer->supportsMouseInteraction())
        return;

    auto phase = m_interactionGesture.handleEvent(*this, *modelPlayer, event, [&](FloatPoint location) {
#if USE(SYSTEM_PREVIEW)
        if (isPointInSystemPreviewBadge(location))
            return false;
#else
        UNUSED_PARAM(location);
#endif
        return isInteractive();
    });

    if (phase == PortalInteractionGesture::Phase::Began)
        logInteractionDiagnostic();
}

#if USE(SYSTEM_PREVIEW)
bool HTMLModelElement::isPointInSystemPreviewBadge(const FloatPoint& localPoint) const
{
    if (!document().settings().systemPreviewEnabled())
        return false;

    auto* anchor = dynamicDowncast<HTMLAnchorElement>(parentElement());
    if (!anchor || !anchor->isSystemPreviewLink())
        return false;

    CheckedPtr renderModel = dynamicDowncast<RenderModel>(renderer());
    if (!renderModel)
        return false;

    using BadgeMetrics = ARKitBadgeSystemImage::BadgeMetrics;
    float width = renderModel->paddingBoxWidth();
    float height = renderModel->paddingBoxHeight();

    bool useSmallBadge = width < BadgeMetrics::minimumSizeForLarge || height < BadgeMetrics::minimumSizeForLarge;
    float badgeDimension = useSmallBadge ? BadgeMetrics::smallDimension : BadgeMetrics::largeDimension;
    float badgeOffset = useSmallBadge ? BadgeMetrics::smallOffset : BadgeMetrics::largeOffset;

    float minimumDimension = badgeDimension + 2 * badgeOffset;
    if (width < minimumDimension || height < minimumDimension)
        return false;

    FloatRect badgeRect { width - badgeDimension - badgeOffset, badgeOffset, badgeDimension, badgeDimension };
    return badgeRect.contains(localPoint);
}
#endif

void HTMLModelElement::logInteractionDiagnostic()
{
    RefPtr page = document().page();
    if (!page)
        return;

    // Models may be converted at runtime so we classify analytics based on the original resource MIME type
    // We log model type for analytics as:
    // Unknown = 0
    int64_t modelType = 0;
    // USD = 1
    if (MIMETypeRegistry::isUSDMIMEType(m_originalMIMEType))
        modelType = 1;
    // GLTF = 2
    else if (MIMETypeRegistry::isGLTFMIMEType(m_originalMIMEType))
        modelType = 2;

    DiagnosticLoggingClient::ValueDictionary dictionary;
    dictionary.set("type"_s, modelType);
    protect(page->diagnosticLoggingClient())->logDiagnosticMessageWithValueDictionary("ModelElementInteraction"_s, "Safari"_s, dictionary, ShouldSample::No);
}

std::optional<PlatformLayerIdentifier> HTMLModelElement::layerID() const
{
    auto graphicsLayer = this->graphicsLayer();
    if (!graphicsLayer)
        return std::nullopt;

    return graphicsLayer->primaryLayerID();
}

// MARK: - Camera support.

void HTMLModelElement::getCamera(CameraPromise&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject(Exception { ExceptionCode::AbortError });
        return;
    }

    modelPlayer->getCamera([promise = WTF::move(promise)](std::optional<HTMLModelElementCamera> camera) mutable {
        if (!camera)
            promise.reject();
        else
            promise.resolve(*camera);
    });
}

void HTMLModelElement::setCamera(HTMLModelElementCamera camera, DOMPromiseDeferred<void>&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject(Exception { ExceptionCode::AbortError });
        return;
    }

    modelPlayer->setCamera(camera, [promise = WTF::move(promise)](bool success) mutable {
        if (success)
            promise.resolve();
        else
            promise.reject();
    });
}

// MARK: - Animations support.

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)

void HTMLModelElement::applyInitialAnimationState(ModelPlayer& modelPlayer)
{
    auto nodeID = nodeIdentifier();
    modelPlayer.setAutoplay(nodeID, autoplay());
    modelPlayer.setLoop(nodeID, loop());
    modelPlayer.setPlaybackRate(nodeID, m_playbackRate, [](double) { });
}

void HTMLModelElement::setPlaybackRate(double playbackRate)
{
    if (m_playbackRate == playbackRate)
        return;

    m_playbackRate = playbackRate;

    if (RefPtr modelPlayer = effectiveModelPlayer())
        modelPlayer->setPlaybackRate(nodeIdentifier(), playbackRate, [](double) { });
}

double HTMLModelElement::duration() const
{
    RefPtr modelPlayer = effectiveModelPlayer();
    return modelPlayer ? modelPlayer->duration(nodeIdentifier()) : 0;
}

bool HTMLModelElement::paused() const
{
    RefPtr modelPlayer = effectiveModelPlayer();
    return modelPlayer ? modelPlayer->paused(nodeIdentifier()) : true;
}

void HTMLModelElement::play(DOMPromiseDeferred<void>&& promise)
{
    setPaused(false, WTF::move(promise));
}

void HTMLModelElement::pause(DOMPromiseDeferred<void>&& promise)
{
    setPaused(true, WTF::move(promise));
}

void HTMLModelElement::setPaused(bool paused, DOMPromiseDeferred<void>&& promise)
{
    RefPtr modelPlayer = effectiveModelPlayer();
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->setPaused(nodeIdentifier(), paused, [promise = WTF::move(promise)] (bool succeeded) mutable {
        if (succeeded)
            promise.resolve();
        else
            promise.reject();
    });
}

bool HTMLModelElement::autoplay() const
{
    return hasAttributeWithoutSynchronization(HTMLNames::autoplayAttr);
}

void HTMLModelElement::updateAutoplay()
{
    if (RefPtr modelPlayer = effectiveModelPlayer())
        modelPlayer->setAutoplay(nodeIdentifier(), autoplay());
}

bool HTMLModelElement::loop() const
{
    return hasAttributeWithoutSynchronization(HTMLNames::loopAttr);
}

void HTMLModelElement::updateLoop()
{
    if (RefPtr modelPlayer = effectiveModelPlayer())
        modelPlayer->setLoop(nodeIdentifier(), loop());
}

double HTMLModelElement::currentTime() const
{
    RefPtr modelPlayer = effectiveModelPlayer();
    return modelPlayer ? modelPlayer->currentTime(nodeIdentifier()).seconds() : 0;
}

void HTMLModelElement::setCurrentTime(double currentTime)
{
    if (RefPtr modelPlayer = effectiveModelPlayer())
        modelPlayer->setCurrentTime(nodeIdentifier(), Seconds(currentTime), [] { });
}

#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)

WebCore::StageModeOperation HTMLModelElement::stageMode() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal())
        return WebCore::StageModeOperation::None;
#endif

    String attr = attributeWithoutSynchronization(HTMLNames::stagemodeAttr);
    if (equalLettersIgnoringASCIICase(attr, "orbit"_s))
        return WebCore::StageModeOperation::Orbit;

    return WebCore::StageModeOperation::None;
}

void HTMLModelElement::updateStageMode()
{
    auto mode = stageMode();
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->setStageMode(mode);

#if ENABLE(TOUCH_EVENTS)
    if (!m_eventListener)
        lazyInitialize(m_eventListener, HTMLModelElementEventListener::create());

    if (mode == WebCore::StageModeOperation::Orbit) {
        addEventListener(eventNames().touchstartEvent, *m_eventListener, { });
        addEventListener(eventNames().touchmoveEvent, *m_eventListener, { });
        addEventListener(eventNames().touchendEvent, *m_eventListener, { });
    } else {
        removeEventListener(eventNames().touchstartEvent, *m_eventListener, { });
        removeEventListener(eventNames().touchmoveEvent, *m_eventListener, { });
        removeEventListener(eventNames().touchendEvent, *m_eventListener, { });
    }

#endif
}

#endif

#if ENABLE(MODEL_ELEMENT_PORTAL)

bool HTMLModelElement::hasPortal() const
{
    return !(document().settings().modelNoPortalAttributeEnabled() && hasAttributeWithoutSynchronization(HTMLNames::noportalAttr));
}

void HTMLModelElement::updateHasPortal()
{
    if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
        renderer->modelChanged();

    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->setHasPortal(hasPortal());
}

#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

const URL& HTMLModelElement::environmentMap() const
{
    return m_environmentMapURL;
}

void HTMLModelElement::setEffectiveEnvironmentMap(EnvironmentMapKind kind, const URL& url)
{
    if (kind == m_environmentMapKind && url == m_environmentMapURL)
        return;

    m_environmentMapKind = kind;
    m_environmentMapURL = url;
    m_environmentMapFailed = false;
    m_environmentMapDataMemoryCost.store(0, std::memory_order_relaxed);

    environmentMapResetAndReject(Exception { ExceptionCode::AbortError });
    m_environmentMapReadyPromise = makeUniqueRef<EnvironmentMapPromise>();

    RefPtr modelPlayer = m_modelPlayer;

    switch (m_environmentMapKind) {
    case EnvironmentMapKind::None:
        if (modelPlayer)
            modelPlayer->disableEnvironmentMap();
        reportExtraMemoryCost();
        return;

    case EnvironmentMapKind::Default:
        if (modelPlayer)
            modelPlayer->enableSystemEnvironmentMap();
        reportExtraMemoryCost();
        return;

    case EnvironmentMapKind::Custom:
        environmentMapRequestResource();
        return;
    }
}

static EnvironmentMapKind environmentMapKindForURL(const URL& url)
{
    return url.isEmpty() ? EnvironmentMapKind::Default : EnvironmentMapKind::Custom;
}

void HTMLModelElement::updateEnvironmentMap()
{
#if ENABLE(SPATIAL_PORTAL)
    if (isInsidePortal()) {
        setEffectiveEnvironmentMap(EnvironmentMapKind::Default, URL { });
        return;
    }

    if (document().settings().spatialPortalEnabled()) {
        if (CheckedPtr style = existingComputedStyle()) {
            auto& environmentMap = style->environmentMap();
            if (environmentMap.isNone()) {
                setEffectiveEnvironmentMap(EnvironmentMapKind::None, URL { });
                return;
            }
            if (!environmentMap.isAuto()) {
                auto resolvedURL = resolvedEnvironmentMapURL(*this, environmentMap).value_or(URL { });
                setEffectiveEnvironmentMap(environmentMapKindForURL(resolvedURL), resolvedURL);
                return;
            }
        }
    }
#endif

    auto attributeURL = selectEnvironmentMapURL();
    setEffectiveEnvironmentMap(environmentMapKindForURL(attributeURL), attributeURL);
}

#if ENABLE(SPATIAL_PORTAL)

void HTMLModelElement::environmentMapStyleDidChange()
{
    queueTaskKeepingObjectAlive(*this, TaskSource::ModelElement, [](auto& element) {
        element.updateEnvironmentMap();
    });
}

#endif

String HTMLModelElement::effectiveEnvironmentMapForTesting() const
{
    if (RefPtr modelPlayer = m_modelPlayer)
        return modelPlayer->environmentMapForTesting();

    return "no player"_s;
}

URL HTMLModelElement::selectEnvironmentMapURL() const
{
    if (!document().hasBrowsingContext())
        return { };

    if (hasAttributeWithoutSynchronization(environmentmapAttr)) {
        const auto& attr = attributeWithoutSynchronization(environmentmapAttr).string().trim(isASCIIWhitespace);
        if (StringView(attr).containsOnly<isASCIIWhitespace<char16_t>>())
            return { };
        return getURLAttribute(environmentmapAttr);
    }

    return { };
}

void HTMLModelElement::environmentMapRequestResource()
{
    if (!m_environmentMapLoader)
        lazyInitialize(m_environmentMapLoader, EnvironmentMapLoader::create());

    RefPtr loader = m_environmentMapLoader;
    loader->load(*this, m_environmentMapURL, [weakThis = GCWeak { *this }, url = m_environmentMapURL](RefPtr<SharedBuffer>&& data) {
        if (auto* element = weakThis.get())
            element->environmentMapDidLoad(url, WTF::move(data));
    });
}

void HTMLModelElement::environmentMapResetAndReject(Exception&& exception)
{
    m_environmentMapData = nullptr;

    if (RefPtr loader = m_environmentMapLoader)
        loader->cancel();

    if (!m_environmentMapReadyPromise->isFulfilled())
        m_environmentMapReadyPromise->reject(WTF::move(exception));
}

void HTMLModelElement::environmentMapDidLoad(const URL& url, RefPtr<SharedBuffer>&& data)
{
    if (m_environmentMapURL != url)
        return;

    if (!data) {
        environmentMapResetAndReject(Exception { ExceptionCode::NetworkError });
        m_environmentMapFailed = true;

        if (RefPtr modelPlayer = m_modelPlayer)
            modelPlayer->enableSystemEnvironmentMap();
        return;
    }

    if (RefPtr modelPlayer = m_modelPlayer) {
        m_environmentMapDataMemoryCost.store(data->size(), std::memory_order_relaxed);
        modelPlayer->setEnvironmentMap(data.releaseNonNull(), m_environmentMapURL);
        return;
    }

    m_environmentMapData = WTF::move(data);
}

#endif

bool HTMLModelElement::shouldDeferLoading() const
{
    RefPtr frame = document().frame();
    if (!frame)
        return false;

    if (!protect(frame->script())->canExecuteScripts(ReasonForCallingCanExecuteScripts::NotAboutToExecuteScript))
        return false;

    return !isVisible() && isModelDeferred() && !document().page()->shouldDisableModelLoadDelaysForTesting();
}

static String modelMIMEType(const SharedBuffer& data, const String& contentType)
{
    auto mimeType = MIMESniffer::getModelMIMETypeFromContent(data.span());
    return mimeType.isNull() ? contentType : mimeType;
}

std::optional<Color> HTMLModelElement::parsedSurfaceColor() const
{
    if (m_surfaceColor.isEmpty())
        return std::nullopt;

    auto& document = this->document();
    auto color = CSSPropertyParserHelpers::parseColorRaw(m_surfaceColor, document.cssParserContext(), document);
    if (!color.isValid()) {
        document.addConsoleMessage(MessageSource::Other, MessageLevel::Warning, makeString("Ignoring the surfacecolor \""_s, m_surfaceColor, "\" of the model because it is not a valid CSS color."_s));
        return std::nullopt;
    }
    return color;
}

void HTMLModelElement::modelResourceFinished()
{
    auto invalidateResourceHandleAndUpdateRenderer = [&] {
        protect(m_resource)->removeClient(*this);
        m_resource = nullptr;

        if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
            renderer->modelChanged();
    };

    RefPtr resource = m_resource;

    auto failLoading = [&](ExceptionCode code, ASCIILiteral message) {
        m_data.reset();

        ActiveDOMObject::queueTaskToDispatchEvent(*this, TaskSource::DOMManipulation, Event::create(eventNames().errorEvent, Event::CanBubble::No, Event::IsCancelable::No));
        invalidateResourceHandleAndUpdateRenderer();

        if (!m_readyPromise->isFulfilled())
            m_readyPromise->reject(Exception { code });

        triggerModelPlayerCreationCallbacksIfNeeded(Exception { code, message });
    };

    int status = resource->response().httpStatusCode();
    if (resource->loadFailedOrCanceled() || (status && !isHttpOkStatus(status))) {
        failLoading(ExceptionCode::NetworkError, "The model resource failed to load"_s);
        return;
    }

    Ref data = m_data.takeBufferAsContiguous();
    auto mimeType = modelMIMEType(data, resource->mimeType());
    if (MIMETypeRegistry::isSTLMIMEType(mimeType) && !document().settings().modelElementSTLEnabled()) {
        failLoading(ExceptionCode::NotSupportedError, "STL models are not supported"_s);
        return;
    }

    m_dataComplete = true;
    m_dataMemoryCost.store(data->size(), std::memory_order_relaxed);
    m_originalMIMEType = resource->mimeType();
    auto surfaceColor = MIMETypeRegistry::isSTLMIMEType(mimeType) ? parsedSurfaceColor() : std::nullopt;
    m_model = Model::create(WTF::move(data), WTF::move(mimeType), URL { resource->url() }, WTF::move(surfaceColor));

    ActiveDOMObject::queueTaskToDispatchEvent(*this, TaskSource::DOMManipulation, Event::create(eventNames().loadEvent, Event::CanBubble::No, Event::IsCancelable::No));

    invalidateResourceHandleAndUpdateRenderer();

    modelDidChange();
}

void HTMLModelElement::isPlayingAnimation(IsPlayingAnimationPromise&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->isPlayingAnimation(nodeIdentifier(), [promise = WTF::move(promise)](std::optional<bool> isPlaying) mutable {
        if (!isPlaying)
            promise.reject();
        else
            promise.resolve(*isPlaying);
    });
}

void HTMLModelElement::setAnimationIsPlaying(bool isPlaying, DOMPromiseDeferred<void>&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->setAnimationIsPlaying(nodeIdentifier(), isPlaying, [promise = WTF::move(promise)](bool success) mutable {
        if (success)
            promise.resolve();
        else
            promise.reject();
    });
}

void HTMLModelElement::playAnimation(DOMPromiseDeferred<void>&& promise)
{
    setAnimationIsPlaying(true, WTF::move(promise));
}

void HTMLModelElement::pauseAnimation(DOMPromiseDeferred<void>&& promise)
{
    setAnimationIsPlaying(false, WTF::move(promise));
}

void HTMLModelElement::isLoopingAnimation(IsLoopingAnimationPromise&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->isLoopingAnimation(nodeIdentifier(), [promise = WTF::move(promise)](std::optional<bool> isLooping) mutable {
        if (!isLooping)
            promise.reject();
        else
            promise.resolve(*isLooping);
    });
}

void HTMLModelElement::setIsLoopingAnimation(bool isLooping, DOMPromiseDeferred<void>&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->setIsLoopingAnimation(nodeIdentifier(), isLooping, [promise = WTF::move(promise)](bool success) mutable {
        if (success)
            promise.resolve();
        else
            promise.reject();
    });
}

void HTMLModelElement::animationDuration(DurationPromise&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->animationDuration(nodeIdentifier(), [promise = WTF::move(promise)] (std::optional<Seconds> duration) mutable {
        if (!duration)
            promise.reject();
        else
            promise.resolve(duration->seconds());
    });
}

void HTMLModelElement::animationCurrentTime(CurrentTimePromise&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->animationCurrentTime(nodeIdentifier(), [promise = WTF::move(promise)] (std::optional<Seconds> currentTime) mutable {
        if (!currentTime)
            promise.reject();
        else
            promise.resolve(currentTime->seconds());
    });
}

void HTMLModelElement::setAnimationCurrentTime(double currentTime, DOMPromiseDeferred<void>&& promise)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        promise.reject();
        return;
    }

    modelPlayer->setAnimationCurrentTime(nodeIdentifier(), Seconds(currentTime), [promise = WTF::move(promise)](bool success) mutable {
        if (success)
            promise.resolve();
        else
            promise.reject();
    });
}

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)

bool HTMLModelElement::isImmersiveEnabled() const
{
    return document().settings().modelElementImmersiveEnabled();
}

void HTMLModelElement::requestImmersive(DOMPromiseDeferred<void>&& promise)
{
    protect(document().immersive())->requestImmersive(this, [promise = WTF::move(promise)](ExceptionOr<void> result) mutable {
        if (result.hasException()) {
            promise.reject(result.releaseException());
            return;
        }
        promise.resolve();
    });
}

void HTMLModelElement::prepareImmersivePresentation(CompletionHandler<void(ExceptionOr<void>)>&& completion)
{
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (m_presentationMode == ModelPresentationMode::Volumetric) {
        completion(Exception { ExceptionCode::InvalidStateError, "Model is presented in a volumetric scene"_s });
        return;
    }
#endif

    setPresentationMode(ModelPresentationMode::Immersive);
    ensureModelPlayer([weakThis = WeakPtr { *this }, completion = WTF::move(completion)](auto result) mutable {
        RefPtr protectedThis { weakThis };
        if (!protectedThis)
            return completion(Exception { ExceptionCode::AbortError });

        if (result.hasException()) {
            protectedThis->setPresentationMode(ModelPresentationMode::Inline);
            completion(result.releaseException());
            return;
        }

        RefPtr modelPlayer = result.releaseReturnValue();
        if (!modelPlayer) {
            protectedThis->setPresentationMode(ModelPresentationMode::Inline);
            completion(Exception { ExceptionCode::AbortError });
            return;
        }

        modelPlayer->ensureImmersivePresentation([weakThis, completion = WTF::move(completion)](auto contextID) mutable {
            RefPtr protectedThis { weakThis };
            if (!protectedThis)
                return completion(Exception { ExceptionCode::AbortError });

            if (!contextID.has_value()) {
                protectedThis->setPresentationMode(ModelPresentationMode::Inline);
                completion(Exception { ExceptionCode::TypeError, "Failed to decode model"_s });
                return;
            }

            protectedThis->m_immersiveContextID = contextID.value();
            completion({ });
        });
    });
}

void HTMLModelElement::exitImmersivePresentation(CompletionHandler<void()>&& completion)
{
    m_immersiveContextID = std::nullopt;

    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer) {
        setPresentationMode(ModelPresentationMode::Inline);
        completion();
        return;
    }

    auto generation = m_immersiveDetachGeneration;
    modelPlayer->exitImmersivePresentation([weakThis = WeakPtr { *this }, generation, completion = WTF::move(completion)] mutable {
        RefPtr protectedThis { weakThis };
        if (!protectedThis)
            return completion();

        // Only reset if no new request has re-armed the flag since this exit started.
        if (protectedThis->m_immersiveDetachGeneration == generation)
            protectedThis->setPresentationMode(ModelPresentationMode::Inline);
        completion();
    });
}

void HTMLModelElement::ensureModelPlayer(CompletionHandler<void(ExceptionOr<RefPtr<ModelPlayer>>)>&& completion)
{
    RefPtr modelPlayer = m_modelPlayer;
    if (modelPlayer && modelPlayer->isPlaceholder()) {
        reloadModelPlayer();
        modelPlayer = m_modelPlayer;
    }

    if (modelPlayer && !modelPlayer->isPlaceholder())
        return completion(protect(modelPlayer));

    RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement: Model Player creation request: STARTED", this);
    m_modelPlayerCreationCallbacks.append(WTF::move(completion));
    sourceRequestResource();
}

#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void HTMLModelElement::setPresentationMode(ModelPresentationMode mode)
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    // Bumped before the early return below, and even when the mode is unchanged: exitImmersivePresentation()
    // leaves the mode Immersive until its completion runs, so a re-armed request has to invalidate an exit that
    // is already in flight.
    if (mode == ModelPresentationMode::Immersive)
        ++m_immersiveDetachGeneration;
#endif

    if (m_presentationMode == mode)
        return;

    m_presentationMode = mode;

    // Skips visibilityStateChanged() so that a mode change cannot itself start a volumetric scene exit.
    updatePlayerVisibility();

    // Re-running layer configuration is what moves the content between the page and its new host.
    invalidateStyleAndLayerComposition();
    if (CheckedPtr renderer = dynamicDowncast<RenderModel>(this->renderer()))
        renderer->modelChanged();
}

#endif // ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void HTMLModelElement::triggerModelPlayerCreationCallbacksIfNeeded(ExceptionOr<RefPtr<ModelPlayer>>&& result)
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (m_modelPlayerCreationCallbacks.isEmpty())
        return;

    if (result.hasException())
        RELEASE_LOG_ERROR(ModelElement, "%p - HTMLModelElement: Model Player creation request: FAILED with error: %s", this, result.exception().message());
    else
        RELEASE_LOG_INFO(ModelElement, "%p - HTMLModelElement: Model Player creation request: SUCCEEDED", this);

    for (auto& callback : std::exchange(m_modelPlayerCreationCallbacks, { }))
        callback(result);
#else
    UNUSED_PARAM(result);
#endif
}

bool HTMLModelElement::virtualHasPendingActivity() const
{
    // We need to ensure the JS wrapper is kept alive if a load is in progress and we may yet dispatch
    // "load" or "error" events, ie. as long as we have a resource, meaning we are in the process of loading.
#if ENABLE(GPU_PROCESS_MODEL)
    // Also keep alive while a pending model player is loading: the network resource may have completed
    // but the player can still resolve or reject the ready promise / fire its first frame.
    return m_resource || m_pendingModelPlayer;
#else
    return m_resource;
#endif
}

void HTMLModelElement::stop()
{
    RELEASE_LOG(ModelElement, "%p - HTMLModelElement::stop()", this);

    LazyLoadElementObserver::unobserve(*this, document());

    m_loadModelTimer = nullptr;

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get())
        controller->unregisterChildModel(*this);
    m_lastRegisteredPortalController = nullptr;
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    // Nothing else closes the volume once the element driving it is gone.
    ElementVolumetricScene::exitVolumetricScene(*this);
#endif

    // Once an active DOM object has been stopped it cannot be restarted,
    // so we can delete the model player now.
    deletePendingModelPlayer();
    deleteModelPlayer();
}

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)

ModelPlayerAccessibilityChildren HTMLModelElement::accessibilityChildren()
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer)
        return { };
    return modelPlayer->accessibilityChildren();
}

#endif

LayoutSize HTMLModelElement::contentSize() const
{
    if (CheckedPtr model = dynamicDowncast<RenderModel>(renderer()))
        return model->replacedContentRect().size();

    return LayoutSize();
}

bool HTMLModelElement::modelContainerSizeIsEmpty() const
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    return contentSize().isEmpty() && m_presentationMode == ModelPresentationMode::Inline;
#else
    return contentSize().isEmpty();
#endif
}

void HTMLModelElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == widthAttr) {
        addHTMLLengthToStyle(style, CSSPropertyID::Width, value);
        applyAspectRatioFromWidthAndHeightAttributesToStyle(value, attributeWithoutSynchronization(heightAttr), style);
    } else if (name == heightAttr) {
        addHTMLLengthToStyle(style, CSSPropertyID::Height, value);
        applyAspectRatioFromWidthAndHeightAttributesToStyle(attributeWithoutSynchronization(widthAttr), value, style);
    } else
        HTMLElement::collectPresentationalHintsForAttribute(name, value, style);
}

bool HTMLModelElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == widthAttr || name == heightAttr)
        return true;
    return HTMLElement::hasPresentationalHintsForAttribute(name);
}

bool HTMLModelElement::isURLAttribute(const Attribute& attribute) const
{
    return attribute.name() == srcAttr
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
        || attribute.name() == environmentmapAttr
#endif
        || HTMLElement::isURLAttribute(attribute);
}

Node::NeedsPostConnectionSteps HTMLModelElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    auto insertResult = HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);

    if (insertionType.connectedToDocument) {
        auto& document = this->document();
        document.registerForVisibilityStateChangedCallbacks(*this);
        if (RefPtr page = document.page()) {
            m_modelPlayerProvider = page->modelPlayerProvider();
            LazyLoadElementObserver::observe(*this);
        }
#if ENABLE(SPATIAL_PORTAL)
        updateSpatialPortalController();
        if (isInsidePortal())
            displayInsidePortalMayHaveChanged();
#endif
    }

    return insertResult;
}

void HTMLModelElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    HTMLElement::removingSteps(removalType, oldParentOfRemovedTree);

    if (removalType.disconnectedFromDocument) {
        auto& document = this->document();
        document.unregisterForVisibilityStateChangedCallbacks(*this);
        LazyLoadElementObserver::unobserve(*this, document);

        m_loadModelTimer = nullptr;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        ElementVolumetricScene::exitVolumetricScene(*this);
#endif

        deletePendingModelPlayer();
        deleteModelPlayer();

#if ENABLE(SPATIAL_PORTAL)
        if (CheckedPtr controller = m_lastRegisteredPortalController.get())
            controller->unregisterChildModel(*this);
        m_lastRegisteredPortalController = nullptr;
#endif
    }
}

void HTMLModelElement::reportExtraMemoryCost()
{
    const size_t currentCost = memoryCost();
    if (m_reportedDataMemoryCost < currentCost) {
        RefPtr context = Node::scriptExecutionContext();
        if (!context)
            return;
        JSC::VM& vm = context->vm();
        JSC::JSLockHolder lock(vm);
        ASSERT_WITH_MESSAGE(vm.currentThreadIsHoldingAPILock(), "Extra memory reporting expects to happen from one thread");
        vm.heap.reportExtraMemoryAllocated(nullptr, currentCost - m_reportedDataMemoryCost);
        m_reportedDataMemoryCost = currentCost;
    }
}

size_t HTMLModelElement::memoryCost() const
{
    // May be called from GC threads.
    auto cost = m_dataMemoryCost.load(std::memory_order_relaxed);
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    cost += m_environmentMapDataMemoryCost.load(std::memory_order_relaxed);
#endif
    return cost;
}

#if ENABLE(RESOURCE_USAGE)

size_t HTMLModelElement::externalMemoryCost() const
{
    // For the purposes of Web Inspector, external memory means memory reported as
    // 1) being traceable from JS objects, i.e. GC owned memory
    // 2) not allocated from "Page" category, e.g. from bmalloc.
    return memoryCost();
}

#endif

void HTMLModelElement::sourceRequestResource()
{
    if (m_sourceURL.isEmpty())
        return triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::AbortError, "The source URL is empty"_s });

    auto request = createResourceRequest(m_sourceURL, FetchOptions::Destination::Model);
    auto resource = protect(document().cachedResourceLoader())->requestModelResource(WTF::move(request));
    if (!resource.has_value()) {
        ActiveDOMObject::queueTaskToDispatchEvent(*this, TaskSource::DOMManipulation, Event::create(eventNames().errorEvent, Event::CanBubble::No, Event::IsCancelable::No));
        if (!m_readyPromise->isFulfilled())
            m_readyPromise->reject(Exception { ExceptionCode::NetworkError });

        triggerModelPlayerCreationCallbacksIfNeeded(Exception { ExceptionCode::NetworkError, "The model resource cannot be created"_s });
        return;
    }

    m_data.empty();

    m_resource = resource.value();
    protect(m_resource)->addClient(*this);
}

void HTMLModelElement::lazyLoadIntersectionCallbackInvoked(bool isIntersecting)
{
    if (isIntersecting == m_isIntersectingViewport)
        return;

    m_isIntersectingViewport = isIntersecting;

    visibilityStateChanged();
}

bool HTMLModelElement::isModelDeferred() const
{
    return !m_model && !m_resource;
}

bool HTMLModelElement::hasLiveModelPlayer() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr controller = m_lastRegisteredPortalController.get())
        return controller->childIsLoaded(nodeIdentifier());
#endif
    RefPtr modelPlayer = m_modelPlayer;
    return modelPlayer && !modelPlayer->isPlaceholder();
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
RefPtr<ModelPlayer> HTMLModelElement::liveModelPlayer() const
{
    RefPtr modelPlayer = m_modelPlayer;
    if (!modelPlayer || modelPlayer->isPlaceholder())
        return nullptr;
    return modelPlayer;
}

void HTMLModelElement::exitVolumetricPresentation()
{
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->exitVolumetricPresentation();
}
#endif

bool HTMLModelElement::isModelLoading() const
{
    if (!isVisible())
        return false;

    if (!m_model)
        return !!m_resource;

    return !hasLiveModelPlayer();
}

bool HTMLModelElement::isModelLoaded() const
{
    return isVisible() && hasLiveModelPlayer();
}

bool HTMLModelElement::isModelUnloading() const
{
    return !isVisible() && hasLiveModelPlayer();
}

bool HTMLModelElement::isModelUnloaded() const
{
    return !isVisible() && m_model && !hasLiveModelPlayer();
}

String HTMLModelElement::modelElementStateForTesting() const
{
    if (isModelDeferred())
        return "Deferred"_s;
    if (isModelLoading())
        return "Loading"_s;
    if (isModelLoaded())
        return "Loaded"_s;
    if (isModelUnloading())
        return "Unloading"_s;
    if (isModelUnloaded())
        return "Unloaded"_s;

    ASSERT_NOT_REACHED();
    return "Unknown"_s;
}

#if ENABLE(MODEL_PROCESS)
void HTMLModelElement::sceneGraphAsTextForTesting(const ModelSceneGraphAsTextOptions& options, CompletionHandler<void(String&&)>&& completionHandler) const
{
    RefPtr modelPlayer = m_modelPlayer;
    if (modelPlayer) {
        modelPlayer->sceneGraphAsTextForTesting(std::nullopt, { { nodeIdentifier(), dumpLabelForTesting(1) } }, options, WTF::move(completionHandler));
        return;
    }

#if ENABLE(SPATIAL_PORTAL)
    CheckedPtr controller = m_lastRegisteredPortalController.get();
    if (controller) {
        controller->sceneGraphAsTextForTesting(nodeIdentifier(), options, WTF::move(completionHandler));
        return;
    }
#endif

    completionHandler({ });
}

String HTMLModelElement::dumpLabelForTesting(unsigned treeOrderPosition) const
{
    auto& id = getIdAttribute();
    if (!id.isEmpty())
        return makeString('#', id);
    return makeString(localName(), '[', treeOrderPosition, ']');
}
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
void HTMLModelElement::dynamicRangeLimitDidChange(PlatformDynamicRangeLimit dynamicRangeLimit)
{
    if (m_dynamicRangeLimit == dynamicRangeLimit)
        return;

    m_dynamicRangeLimit = dynamicRangeLimit;
    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->setDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR);
}

void HTMLModelElement::updateScreenHeadroom(float currentEDRHeadroom, bool suppressEDR)
{
    if (m_suppressEDR == suppressEDR && m_currentEDRHeadroom == currentEDRHeadroom)
        return;

    m_currentEDRHeadroom = currentEDRHeadroom;
    m_suppressEDR = suppressEDR;

    if (RefPtr modelPlayer = m_modelPlayer)
        modelPlayer->setDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR);
}

std::optional<double> HTMLModelElement::getEffectiveDynamicRangeLimitValue() const
{
    if (RefPtr modelPlayer = m_modelPlayer)
        return modelPlayer->getEffectiveDynamicRangeLimitValue();

    return std::nullopt;
}
#endif // HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)

} // namespace WebCore

#endif // ENABLE(MODEL_ELEMENT)
