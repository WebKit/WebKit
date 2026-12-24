/*
 * Copyright (C) 2011-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2011 Nokia Corporation and/or its subsidiary(-ies).
 * Copyright (C) 2012 Company 100, Inc.
 * Copyright (C) 2014-2019 Igalia S.L.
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
#include "LayerTreeHost.h"

#if USE(COORDINATED_GRAPHICS)
#include "CoordinatedSceneState.h"
#include "DrawingArea.h"
#include "RenderProcessInfo.h"
#include "WebPageInlines.h"
#include "WebPageProxyMessages.h"
#include "WebProcess.h"
#include <WebCore/AsyncScrollingCoordinator.h>
#include <WebCore/Chrome.h>
#include <WebCore/CoordinatedTileManager.h>
#include <WebCore/Damage.h>
#include <WebCore/GraphicsLayerCoordinated.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/NativeImage.h>
#include <WebCore/PageOverlayController.h>
#include <WebCore/PlatformDisplay.h>
#include <WebCore/RenderLayerBacking.h>
#include <WebCore/RenderView.h>
#include <WebCore/ScrollingThread.h>
#include <WebCore/Settings.h>
#include <WebCore/ThreadedScrollingTree.h>
#include <WebCore/WindowEventLoop.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/UTF8CStringView.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(LayerTreeHost);

static bool damageOverlayForcesPropagation()
{
    // WEBKIT_SHOW_DAMAGE draws the damage the layers report, so it needs propagation on even when the
    // propagateDamagingInformation setting that normally turns it on is off.
    const auto* showDamageEnvvar = getenv("WEBKIT_SHOW_DAMAGE");
    if (!showDamageEnvvar)
        return false;

    auto value = parseInteger<unsigned>(StringView::fromLatin1(showDamageEnvvar));
    return value && *value;
}

std::unique_ptr<LayerTreeHost> LayerTreeHost::create(WebPage& webPage)
{
    return makeUnique<LayerTreeHost>(webPage);
}

LayerTreeHost::LayerTreeHost(WebPage& webPage)
    : m_webPage(webPage)
    , m_sceneState(CoordinatedSceneState::create())
    , m_pipelinedRenderingUpdateTimer(RunLoop::mainSingleton(), "LayerTreeHost::PipelinedRenderingUpdateTimer"_s, this, &LayerTreeHost::pipelinedRenderingUpdateTimerFired)
{
    // Lower priority than WebCore timers and IPC messages, so that it only fires when the main thread has nothing else to do.
    m_pipelinedRenderingUpdateTimer.setPriority(std::max<int>(RunLoopSourcePriority::MainThreadSharedTimer, RunLoopSourcePriority::RunLoopDispatcher) + 1);

    {
        auto& rootLayer = m_sceneState->rootLayer();
        const auto& settings = webPage.corePage()->settings();
        const bool propagateDamage = settings.propagateDamagingInformation() || damageOverlayForcesPropagation();
        rootLayer.setDamagePropagationEnabled(propagateDamage);
        if (propagateDamage) {
            m_damageInGlobalCoordinateSpace = std::make_shared<Damage>(m_webPage->size());
            rootLayer.setDamageInGlobalCoordinateSpace(m_damageInGlobalCoordinateSpace);
        }

        Locker locker { rootLayer.lock() };
        rootLayer.setAnchorPoint(FloatPoint3D(0, 0, 0));
        rootLayer.setSize(m_webPage->size());
    }

    lazyInitialize(m_compositor, ThreadedCompositor::create(webPage, *this, m_sceneState.get()));
    m_tileManager = CoordinatedTileManager::create(m_compositor->threadSafeGrContext());

    std::optional<OptionSet<ThreadedCompositor::DamagePropagationFlags>> damagePropagationFlags;
    const auto& settings = webPage.corePage()->settings();
    if (settings.propagateDamagingInformation()) {
        damagePropagationFlags = OptionSet<ThreadedCompositor::DamagePropagationFlags> { };
        if (settings.unifyDamagedRegions())
            damagePropagationFlags->add(ThreadedCompositor::DamagePropagationFlags::Unified);
        if (settings.useDamagingInformationForCompositing())
            damagePropagationFlags->add(ThreadedCompositor::DamagePropagationFlags::UseForCompositing);
    }
    m_compositor->setDamagePropagationSettings(damagePropagationFlags, settings.damageRectangleThreshold());
}

LayerTreeHost::~LayerTreeHost()
{
    // Purging the backing stores cancels their tile buffers, which needs the tile manager.
    m_sceneState->purgeBackingStores();
    m_tileManager = nullptr;

    // ThreadedCompositor must be invalidated before invalidating CoordinatedSceneState
    // to invalidate pending layers in the compositor thread.
    m_compositor->invalidate();
    m_sceneState->invalidate();

    dispatchPresentationCallbacks(m_renderingUpdateID);
}

uint64_t LayerTreeHost::surfaceID() const
{
    return m_compositor->surfaceID();
}

void LayerTreeHost::scheduleRenderingUpdate()
{
    WTFEmitSignpost(this, LayerTreeHostScheduleRenderingUpdate, "canUpdateRendering %s", canUpdateRendering() ? "yes" : "no");

    if (m_layerTreeStateIsFrozen || m_isSuspended || m_webPage->size().isEmpty())
        return;

    if (!canUpdateRendering()) {
        m_pendingRenderingUpdateSchedule = true;
        return;
    }

    if (m_pendingRenderingUpdates.isEmpty())
        scheduleRenderingUpdateRunLoopObserver();
    else if (!m_pipelinedRenderingUpdateTimer.isActive())
        m_pipelinedRenderingUpdateTimer.startOneShot(0_s);
}

void LayerTreeHost::scheduleRenderingUpdateRunLoopObserver()
{
    m_pipelinedRenderingUpdateTimer.stop();

    FrameRenderer::scheduleRenderingUpdateRunLoopObserver();

    // Avoid running any more tasks before the runloop observer fires.
    WindowEventLoop::breakToAllowRenderingUpdate();
}

void LayerTreeHost::pipelinedRenderingUpdateTimerFired()
{
    WTFEmitSignpost(this, PipelinedRenderingUpdateTimerFired, "canUpdateRendering %s", canUpdateRendering() ? "yes" : "no");

    if (m_layerTreeStateIsFrozen || m_isSuspended)
        return;

    if (canUpdateRendering())
        updateRendering();
}

static unsigned maximumPendingRenderingUpdates()
{
    static std::once_flag onceFlag;
    // By default, we allow starting a new rendering update while the previous one is being composited.
    static unsigned maxRenderingUpdates = 2;

    std::call_once(onceFlag, [] {
        auto disablePipelinedUpdates = UTF8CStringView::unsafeFromUTF8(getenv("WEBKIT_DISABLE_PIPELINED_RENDERING_UPDATES"));
        if (disablePipelinedUpdates && disablePipelinedUpdates != "0"_s)
            maxRenderingUpdates = 1;
    });

    return maxRenderingUpdates;
}

bool LayerTreeHost::canUpdateRendering() const
{
    return m_pendingRenderingUpdates.size() < maximumPendingRenderingUpdates();
}

void LayerTreeHost::updateRendering()
{
    invalidateRenderingUpdateRunLoopObserver();
    m_pipelinedRenderingUpdateTimer.stop();

    RELEASE_ASSERT(!m_isUpdatingRendering);
    if (m_layerTreeStateIsFrozen)
        return;

    SetForScope<bool> reentrancyProtector(m_isUpdatingRendering, true);

    TraceScope traceScope(LayerTreeHostRenderingUpdateStart, LayerTreeHostRenderingUpdateEnd);

    m_renderingUpdateID++;

    m_tileManager->didStartRenderingUpdate(m_renderingUpdateID);

    Ref page = m_webPage;
    page->updateRendering();
    page->flushPendingEditorStateUpdate();
    page->flushPendingThemeColorChange();

    if (m_overlayCompositingLayer)
        m_overlayCompositingLayer->flushCompositingState(visibleContentsRect());

    OptionSet<FinalizeRenderingUpdateFlags> flags;
#if PLATFORM(GTK)
    if (!m_transientZoom)
        flags.add(FinalizeRenderingUpdateFlags::ApplyScrollingTreeLayerPositions);
#else
    flags.add(FinalizeRenderingUpdateFlags::ApplyScrollingTreeLayerPositions);
#endif
    page->finalizeRenderingUpdate(flags);

    if (m_pendingResize)
        m_sceneState->setViewportSize(page->size(), page->deviceScaleFactor());

#if PLATFORM(GTK)
    // If we have an active transient zoom, we want the zoom to win over any changes
    // that WebCore makes to the relevant layers, so re-apply our changes after flushing.
    if (m_transientZoom)
        applyTransientZoomToLayers(m_transientZoomScale, m_transientZoomOrigin);
#endif

    bool sceneNeedsComposition = m_sceneState->flush(m_renderingUpdateID);
    m_tileManager->didFinishRenderingUpdate();
    if (m_compositionRequired || m_pendingResize || m_forceFrameSync || sceneNeedsComposition)
        requestCompositionForRenderingUpdate();

    m_compositionRequired = false;
    m_pendingResize = false;
    m_forceFrameSync = false;

    page->didUpdateRendering();

    // Eject any backing stores whose only reference is held in the HashMap cache.
    m_imageBackingStores.removeIf([](auto& it) {
        return it.value->hasOneRef();
    });

    if (m_waitUntilPaintingFinished) {
        m_sceneState->waitUntilPaintingFinished();
        m_waitUntilPaintingFinished = false;
        if (m_forcedRepaintAsyncCallback)
            m_forcedRepaintRenderingUpdateID = m_renderingUpdateID;
    }
}

void LayerTreeHost::updateRootLayer()
{
    Vector<Ref<CoordinatedPlatformLayer>> children;
    if (m_rootCompositingLayer) {
        children.append(downcast<GraphicsLayerCoordinated>(m_rootCompositingLayer)->coordinatedPlatformLayer());
        if (m_overlayCompositingLayer)
            children.append(downcast<GraphicsLayerCoordinated>(m_overlayCompositingLayer)->coordinatedPlatformLayer());
    }

    m_sceneState->setRootLayerChildren(WTF::move(children));
}

void LayerTreeHost::setRootCompositingLayer(GraphicsLayer* graphicsLayer)
{
    if (m_rootCompositingLayer == graphicsLayer)
        return;

    m_rootCompositingLayer = graphicsLayer;
    updateRootLayer();
}

void LayerTreeHost::setViewOverlayRootLayer(GraphicsLayer* graphicsLayer)
{
    if (m_overlayCompositingLayer == graphicsLayer)
        return;

    m_overlayCompositingLayer = graphicsLayer;
    updateRootLayer();
}

void LayerTreeHost::updateRenderingWithForcedRepaint()
{
    if (m_webPage->size().isEmpty()) {
        m_pendingForceRepaint = false;
        if (m_forcedRepaintAsyncCallback)
            m_forcedRepaintAsyncCallback();
        return;
    }

    if (!canUpdateRendering()) {
        if (m_forcedRepaintAsyncCallback)
            m_pendingForceRepaint = true;
        return;
    }

    m_pendingForceRepaint = false;
    protect(m_webPage)->corePage()->forceRepaintAllFrames();
    m_forceFrameSync = true;

    // Make sure `m_sceneState->waitUntilPaintingFinished()` is invoked at the
    // end of the currently running layer flush, or after the next one if there
    // is none ongoing at present.
    m_waitUntilPaintingFinished = true;

    // If updateRenderingWithForcedRepaint() is invoked via JS through e.g. a rAF() callback, a call
    // to `page->updateRendering()` _during_ a layer flush is responsible for that.
    // If m_isUpdatingRendering is true, that layer flush is still ongoing, so we do
    // not need to cancel pending ones and immediately flush again (re-entrancy!).
    if (m_isUpdatingRendering)
        return;
    updateRendering();
}

bool LayerTreeHost::ensureDrawing()
{
    if (m_isSuspended)
        return false;

    if (m_webPage->size().isEmpty()) {
        if (m_pendingRenderingUpdates.isEmpty() || m_pendingRenderingUpdates.last() <= m_presentedRenderingUpdateID)
            return false;

        takePresentationCallbacksForLastRenderingUpdate();
        return true;
    }

    m_forceFrameSync = true;
    scheduleRenderingUpdate();
    return true;
}

void LayerTreeHost::sizeDidChange()
{
    m_pendingResize = true;
    if (canUpdateRendering())
        updateRendering();
    else
        scheduleRenderingUpdate();
}

void LayerTreeHost::suspend()
{
    FrameRenderer::suspend();
    m_compositor->suspend();
}

void LayerTreeHost::resume()
{
    m_compositor->resume();
    FrameRenderer::resume();
}

GraphicsLayerFactory* LayerTreeHost::graphicsLayerFactory()
{
    return this;
}

FloatRect LayerTreeHost::visibleContentsRect() const
{
    Ref webPage = m_webPage;
    if (auto* localMainFrameView = webPage->localMainFrameView())
        return FloatRect({ }, localMainFrameView->sizeForVisibleContent(ScrollableArea::VisibleContentRectIncludesScrollbars::Yes));
    return webPage->bounds();
}

void LayerTreeHost::backgroundColorDidChange()
{
    m_compositor->backgroundColorDidChange();
}

void LayerTreeHost::attachLayer(CoordinatedPlatformLayer& layer)
{
    layer.setDamagePropagationEnabled(!!m_damageInGlobalCoordinateSpace);
    if (m_damageInGlobalCoordinateSpace)
        layer.setDamageInGlobalCoordinateSpace(m_damageInGlobalCoordinateSpace);

    m_sceneState->addLayer(layer);
}

void LayerTreeHost::detachLayer(CoordinatedPlatformLayer& layer)
{
    m_sceneState->removeLayer(layer);
}

void LayerTreeHost::notifyCompositionRequired()
{
#if ENABLE(SCROLLING_THREAD)
    if (ScrollingThread::isCurrentThread()) {
        m_compositionRequiredInScrollingThread = true;
        return;
    }
#endif
    m_compositionRequired = true;
}

bool LayerTreeHost::isCompositionRequiredOrOngoing() const
{
    return m_compositionRequired || m_forceFrameSync || m_compositor->isActive();
}

void LayerTreeHost::requestComposition(CompositionReason reason)
{
    m_compositor->requestComposition(reason);
}

void LayerTreeHost::didChangeLayerPendingScrollingPosition(CoordinatedPlatformLayer& layer)
{
    m_sceneState->didChangeLayerPendingScrollingPosition(layer);
}

void LayerTreeHost::didApplyLayerScrollingPositions()
{
    m_sceneState->commitPendingScrollingPositions();

#if ENABLE(SCROLLING_THREAD)
    if (ScrollingThread::isCurrentThread() && std::exchange(m_compositionRequiredInScrollingThread, false))
        requestComposition(CompositionReason::AsyncScrolling);
#endif
}

void LayerTreeHost::notifyBackingStoreUpdateRequired(CoordinatedPlatformLayer& layer)
{
    m_sceneState->layerNeedsBackingStoreUpdate(layer);
}

void LayerTreeHost::didFlushLayers()
{
    if (m_isUpdatingRendering)
        m_sceneState->updatePendingBackingStores();
}

RunLoop* LayerTreeHost::compositingRunLoop() const
{
    return m_compositor->runLoop();
}

int LayerTreeHost::maxTextureSize() const
{
    return m_compositor->maxTextureSize();
}

void LayerTreeHost::willPaintTile(uint64_t renderingUpdateID)
{
    m_sceneState->willPaintTile(renderingUpdateID);
}

void LayerTreeHost::didPaintTile(uint64_t renderingUpdateID)
{
    if (m_sceneState->didPaintTile(renderingUpdateID))
        m_compositor->pendingTilesDidChange();
}

#if USE(SKIA)
void LayerTreeHost::didPaintPreRenderedTile(CoordinatedPlatformLayer& layer)
{
    if (m_sceneState->didPaintPreRenderedTile(layer) == CoordinatedSceneState::ChangedPreRenderedTiles::Yes)
        m_compositor->preRenderedTilesDidChange();
}
#endif

Ref<CoordinatedImageBackingStore> LayerTreeHost::imageBackingStore(Ref<NativeImage>&& nativeImage)
{
    auto nativeImageID = nativeImage->uniqueID();
    auto addResult = m_imageBackingStores.ensure(nativeImageID, [&] {
        return CoordinatedImageBackingStore::create(WTF::move(nativeImage), m_compositor->threadSafeGrContext());
    });
    return addResult.iterator->value;
}

Ref<GraphicsLayer> LayerTreeHost::createGraphicsLayer(GraphicsLayer::Type layerType, GraphicsLayerClient& client)
{
    return adoptRef(*new GraphicsLayerCoordinated(layerType, client, CoordinatedPlatformLayer::create(*this)));
}

void LayerTreeHost::willRenderFrame()
{
    if (RefPtr drawingArea = protect(m_webPage)->drawingArea())
        drawingArea->willStartRenderingUpdateDisplay();
}

void LayerTreeHost::didRenderFrame(std::optional<uint64_t> renderingUpdateID)
{
    Ref webPage = m_webPage;
    if (RefPtr drawingArea = webPage->drawingArea())
        drawingArea->didCompleteRenderingUpdateDisplay();
    if (renderingUpdateID)
        dispatchPresentationCallbacks(*renderingUpdateID);
    if (auto fps = m_compositor->fps()) {
        if (RefPtr document = webPage->corePage()->localTopDocument())
            document->addConsoleMessage(MessageSource::Rendering, MessageLevel::Info, makeString("FPS: "_s, *fps));
    }
}

void LayerTreeHost::takePresentationCallbacksForLastRenderingUpdate()
{
    RefPtr drawingArea = m_webPage->drawingArea();
    if (!drawingArea)
        return;

    if (auto callbackIDs = drawingArea->takePendingPresentationCallbacks(); !callbackIDs.isEmpty())
        m_presentationCallbacks.append({ m_pendingRenderingUpdates.last(), WTF::move(callbackIDs) });
}

void LayerTreeHost::dispatchPresentationCallbacks(uint64_t renderingUpdateID)
{
    m_presentedRenderingUpdateID = renderingUpdateID;

    RefPtr drawingArea = m_webPage->drawingArea();
    if (!drawingArea)
        return;

    m_presentationCallbacks.removeAllMatching([&](auto& callbacks) {
        if (callbacks.renderingUpdateID > renderingUpdateID)
            return false;
        drawingArea->dispatchPresentationCallbacks(WTF::move(callbacks.callbackIDs));
        return true;
    });
}

void LayerTreeHost::requestCompositionForRenderingUpdate()
{
    ASSERT(canUpdateRendering());
    m_pendingRenderingUpdates.append(m_renderingUpdateID);
    takePresentationCallbacksForLastRenderingUpdate();
    m_compositor->requestCompositionForRenderingUpdate(m_renderingUpdateID);
    WTFEmitSignpost(this, RequestCompositionForRenderingUpdate, "renderingUpdateID %" PRIu64, m_renderingUpdateID);
}

void LayerTreeHost::didCompositeRenderingUpdate(uint64_t renderingUpdateID)
{
    WTFBeginSignpost(this, DidComposite, "renderingUpdateID %" PRIu64, renderingUpdateID);

    ASSERT(!m_pendingRenderingUpdates.isEmpty() && m_pendingRenderingUpdates.first() <= renderingUpdateID);
    m_pendingRenderingUpdates.removeAllMatching([renderingUpdateID](uint64_t id) {
        return id <= renderingUpdateID;
    });

    if (m_forcedRepaintRenderingUpdateID && *m_forcedRepaintRenderingUpdateID <= renderingUpdateID) {
        m_forcedRepaintRenderingUpdateID = std::nullopt;
        if (m_forcedRepaintAsyncCallback)
            m_forcedRepaintAsyncCallback();
    }

    bool pendingRenderingUpdateSchedule = std::exchange(m_pendingRenderingUpdateSchedule, false);
    pendingRenderingUpdateSchedule |= m_pipelinedRenderingUpdateTimer.isActive();
    m_pipelinedRenderingUpdateTimer.stop();

    if (m_pendingForceRepaint) {
        if (!m_layerTreeStateIsFrozen)
            updateRenderingWithForcedRepaint();
        else if (m_forcedRepaintAsyncCallback)
            m_forcedRepaintAsyncCallback();
    } else if (!m_isSuspended && !m_layerTreeStateIsFrozen && pendingRenderingUpdateSchedule)
        scheduleRenderingUpdateRunLoopObserver();

    WTFEndSignpost(this, DidComposite);
}

#if PLATFORM(GTK)
FloatPoint LayerTreeHost::constrainTransientZoomOrigin(double scale, FloatPoint origin) const
{
    Ref webPage = m_webPage;
    auto* frameView = webPage->localMainFrameView();
    if (!frameView)
        return origin;

    FloatRect visibleContentRect = frameView->visibleContentRectIncludingScrollbars();

    FloatPoint constrainedOrigin = visibleContentRect.location();
    constrainedOrigin.moveBy(-origin);

    IntSize scaledTotalContentsSize = frameView->totalContentsSize();
    scaledTotalContentsSize.scale(scale * webPage->viewScaleFactor() / webPage->totalScaleFactor());

    // Scaling may have exposed the overhang area, so we need to constrain the final
    // layer position exactly like scrolling will once it's committed, to ensure that
    // scrolling doesn't make the view jump.
    constrainedOrigin = ScrollableArea::constrainScrollPositionForOverhang(roundedIntRect(visibleContentRect),
        scaledTotalContentsSize, roundedIntPoint(constrainedOrigin), frameView->scrollOrigin(),
        frameView->headerHeight(), frameView->footerHeight());
    constrainedOrigin.moveBy(-visibleContentRect.location());
    constrainedOrigin = -constrainedOrigin;

    return constrainedOrigin;
}

CoordinatedPlatformLayer* LayerTreeHost::layerForTransientZoom() const
{
    auto* frameView = protect(m_webPage)->localMainFrameView();
    if (!frameView)
        return nullptr;

    RenderLayerBacking* renderViewBacking = frameView->renderView()->layer()->backing();
    if (!renderViewBacking)
        return nullptr;

    auto* scaledLayer = renderViewBacking->contentsContainmentLayer();
    if (!scaledLayer)
        scaledLayer = renderViewBacking->graphicsLayer();
    ASSERT(scaledLayer);
    return &downcast<GraphicsLayerCoordinated>(*scaledLayer).coordinatedPlatformLayer();
}

void LayerTreeHost::applyTransientZoomToLayers(double scale, FloatPoint origin)
{
    // FIXME: Scrollbars should stay in-place and change height while zooming.
    FloatPoint constrainedOrigin = constrainTransientZoomOrigin(scale, origin);
    auto* zoomLayer = layerForTransientZoom();

    TransformationMatrix transform;
    transform.translate(constrainedOrigin.x(), constrainedOrigin.y());
    transform.scale(scale);

    Locker locker { zoomLayer->lock() };
    zoomLayer->setTransform(transform);
    zoomLayer->setAnchorPoint(FloatPoint3D());
    zoomLayer->setPosition(FloatPoint());
}

void LayerTreeHost::adjustTransientZoom(double scale, FloatPoint origin, FloatPoint)
{
    m_transientZoom = true;
    m_transientZoomScale = scale;
    m_transientZoomOrigin = origin;

    applyTransientZoomToLayers(m_transientZoomScale, m_transientZoomOrigin);

    if (canUpdateRendering())
        updateRendering();
    else
        scheduleRenderingUpdate();
}

void LayerTreeHost::commitTransientZoom(double scale, FloatPoint origin, FloatPoint unscrolledOrigin)
{
    if (m_transientZoomScale == scale) {
        // If the page scale is already the target scale, setPageScaleFactor() will short-circuit
        // and not apply the transform, so we can't depend on it to do so.
        TransformationMatrix finalTransform;
        finalTransform.scale(scale);

        auto* zoomLayer = layerForTransientZoom();
        Locker locker { zoomLayer->lock() };
        zoomLayer->setTransform(finalTransform);
    }

    m_transientZoom = false;
    m_transientZoomScale = 1;
    m_transientZoomOrigin = FloatPoint();

    Ref webPage = m_webPage;
    webPage->scalePage(scale / webPage->viewScaleFactor(), roundedIntPoint(-unscrolledOrigin));
}
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM) && (USE(GBM) || OS(ANDROID))
void LayerTreeHost::preferredBufferFormatsDidChange()
{
    m_compositor->preferredBufferFormatsDidChange();
}
#endif

#if ENABLE(DAMAGE_TESTING)
void LayerTreeHost::notifyFrameDamageForTesting(Region&& damageRegion)
{
    Locker locker { m_frameDamageHistoryForTestingLock };
    m_frameDamageHistoryForTesting.append(WTF::move(damageRegion));
}

void LayerTreeHost::resetDamageHistoryForTesting()
{
    {
        Locker locker { m_frameDamageHistoryForTestingLock };
        m_frameDamageHistoryForTesting.clear();
    }
    m_compositor->enableFrameDamageNotificationForTesting();
}

void LayerTreeHost::foreachRegionInDamageHistoryForTesting(NOESCAPE const Function<void(const Region&)>& callback) const
{
    Locker locker { m_frameDamageHistoryForTestingLock };
    for (const auto& region : m_frameDamageHistoryForTesting)
        callback(region);
}

bool LayerTreeHost::hasPendingRenderingUpdatesForTesting() const
{
    return !m_pendingRenderingUpdates.isEmpty();
}
#endif

void LayerTreeHost::fillGLInformation(RenderProcessInfo&& info, CompletionHandler<void(RenderProcessInfo&&)>&& completionHandler)
{
    info.paintingThreadsCount = CoordinatedTileManager::numberOfPaintingThreads();
    m_compositor->fillGLInformation(WTF::move(info), WTF::move(completionHandler));
}

void LayerTreeHost::releaseMemory(WTF::Critical critical)
{
    PlatformDisplay::sharedDisplay().skiaReleaseUnusedResources(critical);
    m_compositor->releaseMemory(critical);
}

} // namespace WebKit

#endif // USE(COORDINATED_GRAPHICS)
