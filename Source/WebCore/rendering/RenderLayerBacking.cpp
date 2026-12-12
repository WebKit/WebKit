/*
 * Copyright (C) 2009-2026 Apple Inc. All rights reserved.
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

#include "RenderLayerBacking.h"

#include "BackgroundPainter.h"
#include "BitmapImage.h"
#include "BlendingKeyframes.h"
#include "BorderShapePainter.h"
#include "CSSPropertyNames.h"
#include "CachedImage.h"
#include "CanvasRenderingContext2DBase.h"
#include "Chrome.h"
#include "ColorBlending.h"
#include "ContainerNodeInlines.h"
#include "CornerRadii.h"
#include "DebugOverlayRegions.h"
#include "DebugPageOverlays.h"
#include "Document.h"
#include "DocumentPage.h"
#include "EventRegion.h"
#include "FontCascade.h"
#include "FontSelector.h"
#include "GraphicsContext.h"
#include "GraphicsLayer.h"
#include "GraphicsLayerFactory.h"
#include "GraphicsLayerFilterAnimationValue.h"
#include "GraphicsLayerFloatAnimationValue.h"
#include "GraphicsLayerKeyframeValueList.h"
#include "GraphicsLayerTransformAnimationValue.h"
#include "HTMLAnchorElement.h"
#include "HTMLBodyElement.h"
#include "HTMLCanvasElement.h"
#include "HTMLModelElement.h"
#include "HTMLNames.h"
#include "HTMLPlugInElement.h"
#include "HTMLVideoElement.h"
#include "ImageBuffer.h"
#include "ImageObserver.h"
#include "InspectorInstrumentation.h"
#include "LayerAncestorClippingStack.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Model.h"
#include "NativeImage.h"
#include "NullGraphicsContext.h"
#include "Page.h"
#include "PaintClipPathScope.h"
#include "PaintInfo.h"
#include "PaintSelectionFillTracker.h"
#include "PathOperation.h"
#include "PerformanceLoggingClient.h"
#include "PluginViewBase.h"
#include "ProgressTracker.h"
#include "RemoteFrame.h"
#include "RemoteFrameClient.h"
#include "RenderAncestorIterator.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderFragmentContainer.h"
#include "RenderFragmentedFlow.h"
#include "RenderHTMLCanvas.h"
#include "RenderImage.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerInlines.h"
#include "RenderLayerSVGAdditions.h"
#include "RenderLayerScrollableArea.h"
#include "RenderMedia.h"
#include "RenderModel.h"
#include "RenderSVGHiddenContainer.h"
#include "RenderSVGModelObject.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "RenderVideo.h"
#include "RenderView.h"
#include "RenderViewTransitionCapture.h"
#include "RotateTransformOperation.h"
#include "SVGGraphicsElement.h"
#include "ScaleTransformOperation.h"
#include "ScrollingCoordinator.h"
#include "Settings.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleResolver.h"
#include "StyleTransformResolver.h"
#include "Styleable.h"
#include "TiledBacking.h"
#include "ViewTransition.h"
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(FULLSCREEN_API)
#include "DocumentFullscreen.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if PLATFORM(MAC)
#include "LocalDefaultSystemAppearance.h"
#endif

#if ENABLE(THREADED_ANIMATIONS)
#include "AcceleratedEffect.h"
#include "AcceleratedEffectStack.h"
#include "AcceleratedEffectValues.h"
#include "KeyframeEffect.h"
#include "KeyframeEffectStack.h"
#include <wtf/WeakListHashSet.h>
#endif

#if ENABLE(MODEL_CONTEXT)
#include "ModelContext.h"
#endif

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS) && ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
#include "ARKitBadgeSystemImage.h"
#endif

#if ENABLE(SPATIAL_PORTAL)
#if ENABLE(VIDEO)
#include "HostingContext.h"
#endif
#include "SpatialPortalController.h"
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderLayerBacking);

using namespace HTMLNames;

CanvasCompositingStrategy canvasCompositingStrategy(const RenderObject& renderer)
{
    ASSERT(renderer.isRenderHTMLCanvas());
    CheckedRef canvasRenderer = downcast<RenderHTMLCanvas>(renderer);
    RefPtr context = protect(canvasRenderer->canvasElement())->renderingContext();
    if (canvasRenderer->hasDrawableContent() && !(context && context->delegatesDisplay()))
        return CanvasPaintedToLayer;
    if (!context)
        return CanvasPaintedToEnclosingLayer;
    if (context->delegatesDisplay())
        return CanvasAsLayerContents;
    if (RefPtr context2D = dynamicDowncast<CanvasRenderingContext2DBase>(context)) {
        // If the canvas is accelerated but drawing is not, ensure we get a
        // standalone layer for the canvas. RenderLayerBacking::createPrimaryGraphicsLayer()
        // will enable acceleration for that layer, so that we don't incur readback.
        if (context2D->isAccelerated()) {
            CheckedRef compositor = protect(renderer.view().layer())->compositor();
            if (!compositor->acceleratedDrawingEnabled() || compositor->useDynamicContentScalingDisplayListsForDOMRendering())
                return CanvasPaintedToLayer;
        }
    }

    return CanvasPaintedToEnclosingLayer;
}

// This acts as a cache of what we know about what is painting into this RenderLayerBacking.
class PaintedContentsInfo {
public:
    enum class ContentsType {
        Unknown,
        SimpleContainer,
        DirectlyCompositedImage,
        UnscaledBitmapOnly,
        Painted,
    };

    PaintedContentsInfo(RenderLayerBacking& inBacking)
        : m_backing(inBacking)
    {
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    NODELETE void setDetectsHDRContent()
    {
        m_hdrContent = RequestState::Unknown;
        m_rendererHDRContent = RequestState::Unknown;
    }
#endif

    void determinePaintsBoxDecorations();
    bool paintsBoxDecorations()
    {
        determinePaintsBoxDecorations();
        return m_boxDecorations == RequestState::True || m_boxDecorations == RequestState::Undetermined;
    }


    NODELETE bool isPaintsContentSatisfied() const
    {
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (m_hdrContent == RequestState::Unknown)
            return false;
#endif
        return m_content != RequestState::Unknown;
    }

    void determinePaintsContent();
    bool paintsContent()
    {
        determinePaintsContent();
        return m_content == RequestState::True || m_content == RequestState::Undetermined;
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    bool paintsHDRContent()
    {
        determinePaintsContent();
        return m_hdrContent == RequestState::True;
    }
#endif

    NODELETE bool isContentsTypeSatisfied() const
    {
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (m_rendererHDRContent == RequestState::Unknown)
            return false;
#endif
        return m_contentsType != ContentsType::Unknown;
    }

    void determineContentsType();
    bool isSimpleContainer()
    {
        determineContentsType();
        return m_contentsType == ContentsType::SimpleContainer;
    }

    bool isDirectlyCompositedImage()
    {
        determineContentsType();
        return m_contentsType == ContentsType::DirectlyCompositedImage;
    }

    bool isUnscaledBitmapOnly()
    {
        determineContentsType();
        return m_contentsType == ContentsType::UnscaledBitmapOnly;
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    bool rendererHasHDRContent() // FIXME: Why do we need this?
    {
        determineContentsType();
        return m_rendererHDRContent == RequestState::True;
    }
#endif

    RenderLayerBacking& m_backing;
    RequestState m_boxDecorations { RequestState::Unknown };
    RequestState m_content { RequestState::Unknown };
#if HAVE(SUPPORT_HDR_DISPLAY)
    RequestState m_hdrContent { RequestState::DontCare };
    RequestState m_rendererHDRContent { RequestState::DontCare };
#endif

    ContentsType m_contentsType { ContentsType::Unknown };
};

void PaintedContentsInfo::determinePaintsBoxDecorations()
{
    if (m_boxDecorations != RequestState::Unknown)
        return;

    m_boxDecorations = m_backing.paintsBoxDecorations() ? RequestState::True : RequestState::False;
}

void PaintedContentsInfo::determinePaintsContent()
{
    if (isPaintsContentSatisfied())
        return;

    auto contentRequest = RenderLayer::PaintedContentRequest { };
#if HAVE(SUPPORT_HDR_DISPLAY)
    contentRequest.setHDRRequestState(m_hdrContent);
#endif

    m_backing.determinePaintsContent(contentRequest);
    m_content = contentRequest.hasPaintedContent;
#if HAVE(SUPPORT_HDR_DISPLAY)
    m_hdrContent = contentRequest.hasHDRContent;
#endif
}

void PaintedContentsInfo::determineContentsType()
{
    if (isContentsTypeSatisfied())
        return;

    if (m_backing.renderer().style().backdropFilter().hasReferenceFilter())
        m_contentsType = ContentsType::Painted;
    else if (m_backing.isSimpleContainerCompositingLayer(*this))
        m_contentsType = ContentsType::SimpleContainer;
    else if (m_backing.isDirectlyCompositedImage())
        m_contentsType = ContentsType::DirectlyCompositedImage;
    else if (m_backing.isUnscaledBitmapOnly())
        m_contentsType = ContentsType::UnscaledBitmapOnly;
    else
        m_contentsType = ContentsType::Painted;

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (m_rendererHDRContent == RequestState::Unknown)
        m_rendererHDRContent = m_backing.rendererHasHDRContent() ? RequestState::True : RequestState::False;
#endif
}


RenderLayerBacking::RenderLayerBacking(RenderLayer& layer)
    : m_owningLayer(layer)
{
    if (layer.isRenderViewLayer()) {
        m_isMainFrameRenderViewLayer = renderer().frame().isMainFrame();
        m_isRootFrameRenderViewLayer = protect(renderer().frame())->isRootFrame();
        m_isFrameLayerWithTiledBacking = renderer().page().chrome().client().shouldUseTiledBackingForFrameView(protect(renderer().view().frameView()));
    }

    createPrimaryGraphicsLayer();
#if ENABLE(FULLSCREEN_API)
    auto isFullsizeBackdrop = [](const RenderElement& renderer) -> bool {
        CheckedRef style = renderer.style();
        if (style->pseudoElementType() != PseudoElementType::Backdrop || style->position() != Style::PositionType::Fixed)
            return false;

        if (!style->transform().isNone() || !style->offsetPath().isNone() || !style->clip().isAuto() || Style::hasImageInAnyLayer(style->maskLayers()) || !style->maskBorderSource().isNone())
            return false;

        auto* box = dynamicDowncast<RenderBox>(renderer);
        if (!box)
            return false;

        // Only use background layers on the fullscreen element's backdrop.
        RefPtr documentFullscreen = box->document().fullscreenIfExists();
        if (!documentFullscreen)
            return false;
        RefPtr fullscreenElement = documentFullscreen->fullscreenElement();
        if (!fullscreenElement || !fullscreenElement->renderer() || protect(fullscreenElement->renderer())->pseudoElementRenderer(PseudoElementType::Backdrop) != &renderer)
            return false;

        auto rendererRect = box->borderBoxRectInContainer();
        return rendererRect == protect(box->view())->borderBoxRectInContainer();
    };
    setRequiresBackgroundLayer(isFullsizeBackdrop(layer.renderer()));
#endif

    if (CheckedPtr tiledBacking = this->tiledBacking()) {
        tiledBacking->setIsInWindow(renderer().page().isInWindow());

        if (m_isFrameLayerWithTiledBacking) {
            tiledBacking->setScrollingPerformanceTestingEnabled(renderer().settings().scrollingPerformanceTestingEnabled());
            adjustTiledBackingCoverage();
        }
    }

    m_owningLayer->setAncestorsHaveDescendantNeedingEventRegionUpdate();
}

RenderLayerBacking::~RenderLayerBacking()
{
    // Note that m_owningLayer->backing() is null here.
    clearAncestorClippingStack();
    updateDescendantClippingLayer(false);
    clearOverflowControlsLayers();
    updateForegroundLayer(false);
#if ENABLE(SPATIAL_PORTAL)
    updatePortalSelectionLayers(false);
#endif
    clearSVGSegmentLayers();
    updateBackgroundLayer(false);
    updateMaskingLayer(false, false);
    updateScrollingLayers(false);
    
    ASSERT(!m_viewportConstrainedNodeID);
    ASSERT(!m_scrollingNodeID);
    ASSERT(!m_frameHostingNodeID);
    ASSERT(!m_pluginHostingNodeID);
    ASSERT(!m_positioningNodeID);

    destroyGraphicsLayers();
}

void RenderLayerBacking::willBeDestroyed(OptionSet<UpdateBackingSharingFlags> flags)
{
    ASSERT(m_owningLayer->backing() == this);
    // The owning layer may be getting destroyed, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG SUPPRESS_UNCOUNTED_ARG protect(compositor())->removeFromScrollCoordinatedLayers(*m_owningLayer);
    SUPPRESS_UNCHECKED_ARG SUPPRESS_UNCOUNTED_ARG protect(compositor())->setHasReferenceBackdropFilter(*m_owningLayer, false);

    clearBackingSharingLayers(flags);
}

void RenderLayerBacking::willDestroyLayer(const GraphicsLayer* layer)
{
    if (layer && layer->type() == GraphicsLayer::Type::Normal && layer->tiledBacking())
        protect(compositor())->layerTiledBackingUsageChanged(layer, false);
}

static void clearBackingSharingLayerProviders(InlineWeakKeyListHashSet<RenderLayer>& sharingLayers, const RenderLayer& providerLayer, OptionSet<UpdateBackingSharingFlags> flags)
{
    for (CheckedRef layer : sharingLayers | dereferenceView) {
        if (layer->backingProviderLayer() == &providerLayer)
            layer->setBackingProviderLayer(nullptr, flags);
    }
}

void RenderLayerBacking::setBackingSharingLayers(InlineWeakKeyListHashSet<RenderLayer>&& sharingLayers)
{
    CheckedRef owningLayer = *m_owningLayer;
    bool sharingLayersChanged = m_backingSharingLayers.computeSize() != sharingLayers.computeSize();
    clearBackingSharingLayerProviders(m_backingSharingLayers, owningLayer, { UpdateBackingSharingFlags::DuringCompositingUpdate });

    for (CheckedRef oldSharingLayer : m_backingSharingLayers | dereferenceView) {
        if (!sharingLayers.contains(oldSharingLayer))
            sharingLayersChanged = true;
    }

    if (sharingLayersChanged) {
        if (!sharingLayers.computeIsEmpty())
            setRequiresOwnBackingStore(true);
    }

    auto oldSharingLayers = std::exchange(m_backingSharingLayers, WTF::move(sharingLayers));

    for (CheckedRef layer : m_backingSharingLayers | dereferenceView)
        layer->setBackingProviderLayer(owningLayer.ptr(), { UpdateBackingSharingFlags::DuringCompositingUpdate });
}

void RenderLayerBacking::removeBackingSharingLayer(RenderLayer& layer, OptionSet<UpdateBackingSharingFlags> flags)
{
    layer.setBackingProviderLayer(nullptr, flags);
    m_backingSharingLayers.remove(layer);
}

void RenderLayerBacking::clearBackingSharingLayers(OptionSet<UpdateBackingSharingFlags> flags)
{
    // The owning layer may be getting destroyed, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG SUPPRESS_UNCOUNTED_ARG clearBackingSharingLayerProviders(m_backingSharingLayers, *m_owningLayer, flags);
    m_backingSharingLayers.clear();
}

Ref<GraphicsLayer> RenderLayerBacking::createGraphicsLayer(const String& name, GraphicsLayer::Type layerType)
{
    auto* graphicsLayerFactory = renderer().page().chrome().client().graphicsLayerFactory();

    auto graphicsLayer = GraphicsLayer::create(graphicsLayerFactory, *this, layerType);

    graphicsLayer->setName(name);

#if USE(CA)
    graphicsLayer->setAcceleratesDrawing(compositor().acceleratedDrawingEnabled());
#endif

    if (renderer().isSVGLayerAwareRenderer() && renderer().pageSettings().layerBasedSVGEngineEnabled)
        graphicsLayer->setShouldUpdateRootRelativeScaleFactor(true);
    
    return graphicsLayer;
}

void RenderLayerBacking::setUsesDisplayListDrawing(bool usesDisplayListDrawing)
{
    // Note that this only affects the primary layer.
    Ref graphicsLayer = *m_graphicsLayer;
    if (usesDisplayListDrawing == graphicsLayer->usesDisplayListDrawing())
        return;

    graphicsLayer->setUsesDisplayListDrawing(usesDisplayListDrawing);
    if (graphicsLayer->drawsContent())
        graphicsLayer->setNeedsDisplay();
}

String RenderLayerBacking::displayListAsText(OptionSet<DisplayList::AsTextFlag> flags) const
{
    return protect(m_graphicsLayer)->displayListAsText(flags);
}

void RenderLayerBacking::setIsTrackingDisplayListReplay(bool isTrackingReplay)
{
    protect(m_graphicsLayer)->setIsTrackingDisplayListReplay(isTrackingReplay);
}

String RenderLayerBacking::replayDisplayListAsText(OptionSet<DisplayList::AsTextFlag> flags) const
{
    return protect(m_graphicsLayer)->replayDisplayListAsText(flags);
}

void RenderLayerBacking::tiledBackingUsageChanged(const GraphicsLayer* layer, bool usingTiledBacking)
{
    protect(compositor())->layerTiledBackingUsageChanged(layer, usingTiledBacking);
}

TiledBacking* RenderLayerBacking::tiledBacking() const
{
    return m_graphicsLayer->tiledBacking();
}

static TiledBacking::TileCoverage computePageTiledBackingCoverage(const RenderLayer& layer)
{
    // If the page is non-visible, don't incur the cost of keeping extra tiles for scrolling.
    if (!layer.page().isVisible())
        return TiledBacking::CoverageForVisibleArea;

    CheckedRef frameView = layer.renderer().view().frameView();

    TiledBacking::TileCoverage tileCoverage = TiledBacking::CoverageForVisibleArea;
    bool useMinimalTilesDuringLiveResize = frameView->inLiveResize();
    if (frameView->speculativeTilingEnabled() && !useMinimalTilesDuringLiveResize) {
        bool clipsToExposedRect = static_cast<bool>(frameView->viewExposedRect());
        if (frameView->horizontalScrollbarMode() != ScrollbarMode::AlwaysOff || clipsToExposedRect)
            tileCoverage |= TiledBacking::CoverageForHorizontalScrolling;

        if (frameView->verticalScrollbarMode() != ScrollbarMode::AlwaysOff || clipsToExposedRect)
            tileCoverage |= TiledBacking::CoverageForVerticalScrolling;
    }
    return tileCoverage;
}

static TiledBacking::TileCoverage computeOverflowTiledBackingCoverage(const RenderLayer& layer)
{
    // If the page is non-visible, don't incur the cost of keeping extra tiles for scrolling.
    if (!layer.page().isVisible())
        return TiledBacking::CoverageForVisibleArea;
    
    CheckedRef frameView = layer.renderer().view().frameView();

    TiledBacking::TileCoverage tileCoverage = TiledBacking::CoverageForVisibleArea;
    bool useMinimalTilesDuringLiveResize = frameView->inLiveResize();
    if (!useMinimalTilesDuringLiveResize) {
        if (CheckedPtr scrollableArea = layer.scrollableArea()) {
            if (scrollableArea->hasScrollableHorizontalOverflow())
                tileCoverage |= TiledBacking::CoverageForHorizontalScrolling;

            if (scrollableArea->hasScrollableVerticalOverflow())
                tileCoverage |= TiledBacking::CoverageForVerticalScrolling;
        }
    }
    return tileCoverage;
}

void RenderLayerBacking::adjustTiledBackingCoverage()
{
    CheckedRef owningLayer = *m_owningLayer;
    if (m_isFrameLayerWithTiledBacking)
        protect(m_graphicsLayer)->setTileCoverage(computePageTiledBackingCoverage(owningLayer));

    if (owningLayer->hasCompositedScrollableOverflow() && m_scrolledContentsLayer) {
        auto tileCoverage = computeOverflowTiledBackingCoverage(owningLayer);
        protect(m_scrolledContentsLayer)->setTileCoverage(tileCoverage);
    }
}

void RenderLayerBacking::setTiledBackingHasMargins(BoxSideSet margins)
{
    if (!m_isFrameLayerWithTiledBacking)
        return;

    protect(tiledBacking())->setHasMargins(margins.contains(BoxSide::Top), margins.contains(BoxSide::Bottom), margins.contains(BoxSide::Left), margins.contains(BoxSide::Right));
}

void RenderLayerBacking::updateDebugIndicators(bool showBorder, bool showRepaintCounter)
{
    // The remote frame's process draws its own repaint counter at the same corner.
    auto hostsRemoteFrame = [&] {
        CheckedPtr renderWidget = dynamicDowncast<RenderWidget>(renderer());
        return renderWidget && renderWidget->remoteFrame();
    };

    Ref graphicsLayer = *m_graphicsLayer;
    graphicsLayer->setShowDebugBorder(showBorder);
    graphicsLayer->setShowRepaintCounter(showRepaintCounter && !hostsRemoteFrame());

    // m_viewportAnchorLayer can't show layer borders because it's a structural layer.

    if (RefPtr viewportClippingLayer = m_viewportClippingLayer)
        viewportClippingLayer->setShowDebugBorder(showBorder);

    if (m_ancestorClippingStack) {
        for (auto& entry : m_ancestorClippingStack->stack())
            protect(entry.clippingLayer)->setShowDebugBorder(showBorder);
    }

    if (RefPtr foregroundLayer = m_foregroundLayer) {
        foregroundLayer->setShowDebugBorder(showBorder);
        foregroundLayer->setShowRepaintCounter(showRepaintCounter);
    }

    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        segmentLayer.setShowDebugBorder(showBorder);
        segmentLayer.setShowRepaintCounter(showRepaintCounter);
    });

    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer)
        contentsContainmentLayer->setShowDebugBorder(showBorder);

    if (RefPtr childContainmentLayer = m_childContainmentLayer) {
        childContainmentLayer->setShowDebugBorder(showBorder);
        bool showFrameProcessBorders = renderer().settings().showFrameProcessBorders() && m_owningLayer->isRenderViewLayer();
        // depth() is 1-based and counts through cross-process ancestor frames, so subtract 1 to keep the
        // mainframe's indicator unstaggered while nested frames offset further with each level of nesting.
        unsigned frameNestingDepth = showFrameProcessBorders ? renderer().frame().tree().depth() - 1 : 0;
        childContainmentLayer->setShowFrameProcessBorders(showFrameProcessBorders, frameNestingDepth, renderer().frame().frameID());
    }

    if (RefPtr backgroundLayer = m_backgroundLayer) {
        backgroundLayer->setShowDebugBorder(showBorder);
        backgroundLayer->setShowRepaintCounter(showRepaintCounter);
    }

    if (RefPtr maskLayer = m_maskLayer) {
        maskLayer->setShowDebugBorder(showBorder);
        maskLayer->setShowRepaintCounter(showRepaintCounter);
    }

    if (RefPtr layerForHorizontalScrollbar = m_layerForHorizontalScrollbar)
        layerForHorizontalScrollbar->setShowDebugBorder(showBorder);

    if (RefPtr layerForVerticalScrollbar = m_layerForVerticalScrollbar)
        layerForVerticalScrollbar->setShowDebugBorder(showBorder);

    if (RefPtr layerForScrollCorner = m_layerForScrollCorner)
        layerForScrollCorner->setShowDebugBorder(showBorder);

    if (RefPtr scrollContainerLayer = m_scrollContainerLayer)
        scrollContainerLayer->setShowDebugBorder(showBorder);

    if (RefPtr scrolledContentsLayer = m_scrolledContentsLayer) {
        scrolledContentsLayer->setShowDebugBorder(showBorder);
        scrolledContentsLayer->setShowRepaintCounter(showRepaintCounter);
    }

    if (RefPtr overflowControlsContainer = m_overflowControlsContainer)
        overflowControlsContainer->setShowDebugBorder(showBorder);
}

void RenderLayerBacking::updateAppliesPageScale()
{
    // Only the root frame's RenderView layer applies page scale to its own geometry, and only when scaling
    // isn't delegated. The compositor's root contents layer does it otherwise, see ensureRootLayer().
    if (!m_isRootFrameRenderViewLayer)
        return;

#if PLATFORM(IOS_FAMILY)
    // iOS always delegates scaling. Page::delegatesScaling() isn't set until didCommitLoad, so it would read
    // false for layers created before then.
    bool appliesPageScale = false;
#else
    // updateConfiguration() calls this again, since delegatesScaling is set at didCommitLoad, which can
    // happen after this layer is created.
    bool appliesPageScale = !renderer().page().delegatesScaling();
#endif

    // A fixed root background splits the RenderView's layers, and the contents containment layer carries the
    // flag for the pair. Only one of the two may apply the scale, and neither may when the root contents layer
    // above already does, or we scale twice.
    Ref graphicsLayer = *m_graphicsLayer;
    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer) {
        contentsContainmentLayer->setAppliesPageScale(appliesPageScale);
        graphicsLayer->setAppliesPageScale(false);
        return;
    }

    graphicsLayer->setAppliesPageScale(appliesPageScale);
}

void RenderLayerBacking::createPrimaryGraphicsLayer()
{
    String layerName = protect(*m_owningLayer)->name();
    const unsigned maxLayerNameLength = 100;
    if (layerName.length() > maxLayerNameLength)
        layerName = makeString(StringView(layerName).left(maxLayerNameLength), "..."_s);
    m_graphicsLayer = createGraphicsLayer(layerName, m_isFrameLayerWithTiledBacking ? GraphicsLayer::Type::PageTiledBacking : GraphicsLayer::Type::Normal);
    Ref graphicsLayer = *m_graphicsLayer;

    if (m_isFrameLayerWithTiledBacking) {
        m_childContainmentLayer = createGraphicsLayer("Page TiledBacking containment"_s);
        graphicsLayer->addChild(*m_childContainmentLayer);
    }

#if !PLATFORM(IOS_FAMILY)
    if (m_isMainFrameRenderViewLayer)
        graphicsLayer->setContentsOpaque(!protect(compositor())->viewHasTransparentBackground());
#endif
    updateAppliesPageScale();

#if USE(CA)
    if (!compositor().acceleratedDrawingEnabled() && renderer().isRenderHTMLCanvas()) {
        const RefPtr canvas = downcast<HTMLCanvasElement>(renderer().element());
        if (canvas->shouldAccelerate())
            graphicsLayer->setAcceleratesDrawing(true);
    }
#endif    
    CheckedRef style = renderer().style();
    updateOpacity(style);
    updateTransform(style);
    updateFilters(style);
    updateBackdropFilters(style);
#if HAVE(CORE_MATERIAL)
    updateAppleVisualEffect(style);
#endif
    updateBackdropRoot();
    updateScreenCaptureProtection();
#if ENABLE(SPATIAL_PORTAL)
    updateIsHostedInSpatialPortalScene();
#endif
    updateBlendMode(style);
#if ENABLE(VIDEO)
    updateVideoGravity(style);
#endif
    updateContentsScalingFilters(style);
}

bool RenderLayerBacking::shouldSetContentsDisplayDelegate() const
{
    if (!renderer().isRenderHTMLCanvas())
        return false;

    return canvasCompositingStrategy(protect(renderer())) == CanvasAsLayerContents;
}

bool RenderLayerBacking::hasContentsDisplayDelegate() const
{
    return m_graphicsLayer && protect(m_graphicsLayer)->hasContentsDisplayDelegate();
}

#if PLATFORM(IOS_FAMILY)
bool RenderLayerBacking::needsIOSDumpRenderTreeMainFrameRenderViewLayerIsAlwaysOpaqueHack(const GraphicsLayer& layer) const
{
    if (m_isMainFrameRenderViewLayer && WTF::CocoaApplication::isDumpRenderTree()) {
        // In iOS WebKit1 the main frame's RenderView layer is always transparent. We lie that it is opaque so that
        // internals.layerTreeAsText() tests succeed.
        ASSERT_UNUSED(layer, !layer.contentsOpaque());
        return true;
    }
    return false;
}
#endif

void RenderLayerBacking::destroyGraphicsLayers()
{
    if (RefPtr graphicsLayer = m_graphicsLayer) {
        if (graphicsLayer->hasContentsDisplayDelegate()) {
            if (RefPtr canvas = dynamicDowncast<HTMLCanvasElement>(renderer().element())) {
                if (RefPtr context = canvas->renderingContext())
                    context->clearContentsFromLayer();
            }
        }
        graphicsLayer->setMaskLayer(nullptr);
        graphicsLayer->setReplicatedByLayer(nullptr);
        willDestroyLayer(graphicsLayer);
    }

    GraphicsLayer::clear(m_maskLayer);

    if (m_ancestorClippingStack)
        removeClippingStackLayers(*m_ancestorClippingStack);

    if (m_overflowControlsHostLayerAncestorClippingStack)
        removeClippingStackLayers(*m_overflowControlsHostLayerAncestorClippingStack);

    GraphicsLayer::unparentAndClear(m_transformFlatteningLayer);
    GraphicsLayer::unparentAndClear(m_viewportAnchorLayer);
    GraphicsLayer::unparentAndClear(m_viewportClippingLayer);
    GraphicsLayer::unparentAndClear(m_contentsContainmentLayer);
    GraphicsLayer::unparentAndClear(m_foregroundLayer);
#if ENABLE(SPATIAL_PORTAL)
    if (m_portalSelectionLayer)
        m_portalSelectionLayer->setMaskLayer(nullptr);
    GraphicsLayer::clear(m_portalSelectionMaskLayer);
    GraphicsLayer::unparentAndClear(m_portalSelectionLayer);
#endif
    clearSVGSegmentLayers();
    GraphicsLayer::unparentAndClear(m_backgroundLayer);
    GraphicsLayer::unparentAndClear(m_childContainmentLayer);
    GraphicsLayer::unparentAndClear(m_scrollContainerLayer);
    GraphicsLayer::unparentAndClear(m_clipEscapeLayer);
    GraphicsLayer::unparentAndClear(m_clipEscapeLayersContainer);
    GraphicsLayer::unparentAndClear(m_scrolledContentsLayer);
#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    GraphicsLayer::unparentAndClear(m_systemPreviewBadgeLayer);
    GraphicsLayer::unparentAndClear(m_systemPreviewWrapperLayer);
#endif
    GraphicsLayer::unparentAndClear(m_graphicsLayer);
}

static LayoutRect scrollContainerLayerBox(const RenderBox& renderBox)
{
    return renderBox.paddingBoxRect();
}

static LayoutRect clippingLayerBox(const RenderLayerModelObject& renderer)
{
    LayoutRect result = LayoutRect::infiniteRect();
    if (renderer.hasNonVisibleOverflow()) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer))
            result = box->overflowClipRect({ });
        else if (CheckedPtr modelObject = dynamicDowncast<RenderSVGModelObject>(renderer))
            result = modelObject->overflowClipRect({ });
        // overflow: clip on one axis only leaves the other axis infinite.
        result.makeRenderable();
    }

    if (renderer.hasClip()) {
        if (auto* box = dynamicDowncast<RenderBox>(renderer))
            result.intersect(box->clipRect({ }));
    }

    return result;
}

static LayoutRect overflowControlsHostLayerRect(const RenderBox& renderBox)
{
    return renderBox.paddingBoxRectIncludingScrollbar();
}

void RenderLayerBacking::updateOpacity(const Style::ComputedStyle& style)
{
    protect(m_graphicsLayer)->setOpacity(compositingOpacity(Style::evaluate<float>(style.opacity())));
}

void RenderLayerBacking::updateTransform(const Style::ComputedStyle& style)
{
    TransformationMatrix t;
    CheckedRef renderer = this->renderer();
    if (renderer->effectiveCapturedInViewTransition()) {
        if (RefPtr activeViewTransition = renderer->document().activeViewTransition()) {
            if (CheckedPtr viewTransitionCapture = activeViewTransition->viewTransitionNewPseudoForCapturedElement(renderer)) {
                t.scaleNonUniform(viewTransitionCapture->scale().width(), viewTransitionCapture->scale().height());
                t.translateRight(viewTransitionCapture->captureContentInset().x(), viewTransitionCapture->captureContentInset().y());
            }
            if (m_owningLayer->isRenderViewLayer()) {
                auto scrollPosition = protect(renderer->view().frameView())->scrollPosition();
                t.translate(-scrollPosition.x(), -scrollPosition.y());
            }
        }
    } else if (m_owningLayer->isTransformed())
        protect(*m_owningLayer)->updateTransformFromStyle(t, style, Style::TransformResolver::individualTransformOperations);
    
    Ref graphicsLayer = *m_graphicsLayer;
    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer) {
        contentsContainmentLayer->setTransform(t);
        graphicsLayer->setTransform({ });
    } else
        graphicsLayer->setTransform(t);
}

void RenderLayerBacking::updateChildrenTransformAndAnchorPoint(const LayoutRect& primaryGraphicsLayerRect, LayoutSize offsetFromParentGraphicsLayer)
{
    auto defaultAnchorPoint = FloatPoint3D { 0.5, 0.5, 0 };

    CheckedRef renderer = this->renderer();
    if (m_owningLayer->isRenderViewLayer() || renderer->effectiveCapturedInViewTransition())
        defaultAnchorPoint = { };

    Ref graphicsLayer = *m_graphicsLayer;
    RefPtr scrollContainerLayer = m_scrollContainerLayer;
    RefPtr scrolledContentsLayer = m_scrolledContentsLayer;
    if (!renderer->hasTransformRelatedProperty() || renderer->effectiveCapturedInViewTransition()) {
        graphicsLayer->setAnchorPoint(defaultAnchorPoint);
        if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer)
            contentsContainmentLayer->setAnchorPoint(defaultAnchorPoint);

        if (RefPtr childContainmentLayer = m_childContainmentLayer)
            childContainmentLayer->setAnchorPoint(defaultAnchorPoint);

        if (scrollContainerLayer)
            scrollContainerLayer->setAnchorPoint(defaultAnchorPoint);

        if (scrolledContentsLayer)
            scrolledContentsLayer->setPreserves3D(false);
        return;
    }

    const auto pixelSnappingScaleFactor = this->pixelSnappingScaleFactor();
    CheckedRef owningLayer = *m_owningLayer;
    auto transformOrigin = owningLayer->transformOriginPixelSnappedIfNeeded();
    auto layerOffset = roundPointToDevicePixels(toLayoutPoint(offsetFromParentGraphicsLayer), pixelSnappingScaleFactor);
    auto anchor = FloatPoint3D {
        primaryGraphicsLayerRect.width() ? ((layerOffset.x() - primaryGraphicsLayerRect.x()) + transformOrigin.x()) / primaryGraphicsLayerRect.width() : 0.5f,
        primaryGraphicsLayerRect.height() ? ((layerOffset.y() - primaryGraphicsLayerRect.y())+ transformOrigin.y()) / primaryGraphicsLayerRect.height() : 0.5f,
        transformOrigin.z()
    };

    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer)
        contentsContainmentLayer->setAnchorPoint(anchor);
    else
        graphicsLayer->setAnchorPoint(anchor);

    auto removeChildrenTransformFromLayers = [&](GraphicsLayer* layerToIgnore = nullptr) {
        RefPtr clippingLayer = this->clippingLayer();
        if (clippingLayer && clippingLayer != layerToIgnore) {
            clippingLayer->setChildrenTransform({ });
            clippingLayer->setAnchorPoint(defaultAnchorPoint);
        }

        if (scrollContainerLayer && scrollContainerLayer != layerToIgnore) {
            scrollContainerLayer->setChildrenTransform({ });
            scrollContainerLayer->setAnchorPoint(defaultAnchorPoint);
            scrolledContentsLayer->setPreserves3D(false);
        }

        if (graphicsLayer.ptr() != layerToIgnore)
            graphicsLayer->setChildrenTransform({ });
    };

    if (renderer->style().perspective().isNone()) {
        removeChildrenTransformFromLayers();
        return;
    }

    auto layerForChildrenTransform = [&]() -> std::tuple<RefPtr<GraphicsLayer>, FloatRect> {
        if (scrollContainerLayer) {
            // Scroll container layers are only created for RenderBox derived renderers.
            return std::make_tuple(scrollContainerLayer, scrollContainerLayerBox(downcast<RenderBox>(renderer)));
        }
        if (RefPtr layer = clippingLayer())
            return std::make_tuple(layer, clippingLayerBox(renderer));

        return std::make_tuple(graphicsLayer.ptr(), renderer->transformReferenceBoxRect());
    };

    auto [layerForPerspective, layerForPerspectiveRect] = layerForChildrenTransform();
    if (layerForPerspective != graphicsLayer.ptr()) {
        // If we have scrolling layers, we need the children transform on m_scrollContainerLayer to
        // affect children of m_scrolledContentsLayer, so set setPreserves3D(true).
        if (layerForPerspective == scrollContainerLayer)
            scrolledContentsLayer->setPreserves3D(true);

        auto perspectiveAnchorPoint = FloatPoint3D {
            layerForPerspectiveRect.width() ? (transformOrigin.x() - layerForPerspectiveRect.x()) / layerForPerspectiveRect.width() : 0.5f,
            layerForPerspectiveRect.height() ? (transformOrigin.y() - layerForPerspectiveRect.y()) / layerForPerspectiveRect.height() : 0.5f,
            transformOrigin.z()
        };

        layerForPerspective->setAnchorPoint(perspectiveAnchorPoint);
    }

    layerForPerspective->setChildrenTransform(owningLayer->perspectiveTransform());
    removeChildrenTransformFromLayers(layerForPerspective);
}

static IntOutsets clampedFilterSamplingOutsets(const IntOutsets& outsets)
{
    // Cap like LayoutRect::infiniteRect(), to leave room for expanding clip rects.
    static constexpr int maximumFilterSamplingOutset = (LayoutUnit::nearlyMax() / 2).toInt();

    auto clampSide = [](int side) {
        return std::clamp(side, 0, maximumFilterSamplingOutset);
    };
    return { clampSide(outsets.top()), clampSide(outsets.right()), clampSide(outsets.bottom()), clampSide(outsets.left()) };
}

static IntOutsets filterSamplingOutsets(const RenderLayer& layer)
{
    auto& renderer = layer.renderer();
    auto& filter = renderer.style().filter();
    if (filter.hasReferenceFilter())
        return { };

    if (auto* backing = layer.backing(); backing && !filter.isNone() && !backing->canCompositeFilters())
        return { };

    IntOutsets outsets;
    if (auto* backing = layer.backing())
        outsets = backing->filterAnimationOutsets();
    if (filter.hasFilterThatMovesPixels())
        outsets = max(outsets, renderer.computeFilterOutsets());
    return clampedFilterSamplingOutsets(outsets).xyFlippedCopy();
}

static void expandClipRectByFilterSamplingOutsets(LayoutRect& clipRect, const IntOutsets& outsets)
{
    // Preserve empty / infinite rects.
    if (outsets.isZero() || clipRect.isEmpty() || clipRect.isInfinite())
        return;
    clipRect.expand(toLayoutBoxExtent(outsets));
}

IntOutsets RenderLayerBacking::intersectClipsSampledByFilters(const RenderLayer& layer, const RenderLayer& rootLayer, LayoutRect& clipRect)
{
    auto accumulatedOutsets = filterSamplingOutsets(layer);
    CheckedPtr<const RenderLayer> pendingClipRoot;

    traverseAncestorLayers(layer, [&](const RenderLayer& ancestorLayer, bool isContainingBlockChain, bool /* isPaintOrderAncestor */) {
        if (ancestorLayerMayClip(layer, ancestorLayer, isContainingBlockChain))
            pendingClipRoot = &ancestorLayer;

        auto outsets = filterSamplingOutsets(ancestorLayer);
        if (outsets.isZero())
            return AncestorTraversal::Continue;

        if (pendingClipRoot) {
            // The clips from this layer up to and including 'pendingClipRoot' apply before the filter of ancestorLayer.
            auto clipsBeforeFilter = layer.backgroundClipRect(RenderLayer::ClipRectsContext(pendingClipRoot.get(), AbsoluteClipRects, RenderLayer::clipRectTemporaryOptions));
            if (!clipsBeforeFilter.isInfinite()) {
                auto rect = clipsBeforeFilter.rect();
                rect.moveBy(pendingClipRoot->convertToLayerCoords(&rootLayer, { }, RenderLayer::AdjustForColumns));
                expandClipRectByFilterSamplingOutsets(rect, accumulatedOutsets);
                clipRect.intersect(rect);
            }
            pendingClipRoot = nullptr;
        }

        accumulatedOutsets = clampedFilterSamplingOutsets(accumulatedOutsets + outsets);
        return AncestorTraversal::Continue;
    });

    return accumulatedOutsets;
}

void RenderLayerBacking::updateFilters(const Style::ComputedStyle& style)
{
    bool hasReferenceFilter = style.filter().hasReferenceFilter();
    Ref graphicsLayer = *m_graphicsLayer;
    m_canCompositeFilters = graphicsLayer->setFilters(hasReferenceFilter ? FilterOperations { } : Style::toPlatform(style.filter(), style)) && !hasReferenceFilter;
    graphicsLayer->setFilterSamplingOutsets(filterSamplingOutsets(protect(*m_owningLayer)));
}

void RenderLayerBacking::updateFilterAnimationOutsets()
{
    IntOutsets outsets;
    for (auto& animationOutsets : m_filterAnimationOutsetsByName.values())
        outsets = max(outsets, animationOutsets);
#if ENABLE(THREADED_ANIMATIONS)
    outsets = max(outsets, m_filterAnimationOutsetsFromAcceleratedEffects);
#endif
    if (outsets == m_filterAnimationOutsets)
        return;

    m_filterAnimationOutsets = outsets;
    protect(m_graphicsLayer)->setFilterSamplingOutsets(filterSamplingOutsets(protect(*m_owningLayer)));
    m_owningLayer->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
    m_owningLayer->setSubsequentLayersNeedCompositingRequirementsTraversal();
    protect(compositor())->scheduleCompositingLayerUpdate();
}

void RenderLayerBacking::updateBackdropFilters(const Style::ComputedStyle& style)
{
    bool hasReferenceFilter = style.backdropFilter().hasReferenceFilter();
    protect(compositor())->setHasReferenceBackdropFilter(protect(*m_owningLayer), hasReferenceFilter);
    m_canCompositeBackdropFilters = protect(m_graphicsLayer)->setBackdropFilters(hasReferenceFilter ? FilterOperations { } : Style::toPlatform(style.backdropFilter(), style)) && !hasReferenceFilter;
}

void RenderLayerBacking::updateBackdropFiltersGeometry()
{
    bool shouldUpdateBackdropFiltersGeometry = m_canCompositeBackdropFilters;
#if HAVE(CORE_MATERIAL)
    shouldUpdateBackdropFiltersGeometry |= renderer().hasAppleVisualEffectRequiringBackdropFilter();
#endif
    if (!shouldUpdateBackdropFiltersGeometry)
        return;

    CheckedPtr renderBox = dynamicDowncast<RenderBox>(this->renderer());
    if (!renderBox)
        return;

    Ref graphicsLayer = *m_graphicsLayer;
    FloatRoundedRect backdropFiltersRect;
    if (renderBox->style().border().hasBorderRadius() && !renderBox->hasClip()) {
        auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderBox->usedStyle(), renderBox->borderBoxRect());
        auto roundedBoxRect = borderShape.deprecatedRoundedRect();
        roundedBoxRect.move(contentOffsetInCompositingLayer());
        backdropFiltersRect = roundedBoxRect.pixelSnappedRoundedRectForPainting(pixelSnappingScaleFactor());

        if (renderBox->style().border().hasNonRoundCornerShape()) {
            auto shapePath = borderShape.pathForOuterShape(pixelSnappingScaleFactor());
            shapePath.translate(FloatSize { contentOffsetInCompositingLayer() });
            graphicsLayer->setBackdropFiltersShapePath(shapePath);
        } else
            graphicsLayer->setBackdropFiltersShapePath({ });
    } else {
        auto boxRect = renderBox->borderBoxRect();
        if (renderBox->hasClip())
            boxRect.intersect(renderBox->clipRect({ }));
        boxRect.move(contentOffsetInCompositingLayer());
        backdropFiltersRect = FloatRoundedRect(snapRectToDevicePixels(boxRect, pixelSnappingScaleFactor()));
        graphicsLayer->setBackdropFiltersShapePath({ });
    }

    graphicsLayer->setBackdropFiltersRect(backdropFiltersRect);
}

bool RenderLayerBacking::updateBackdropRoot()
{
    // Don't try to make the RenderView's layer a backdrop root if it's going to
    // paint into the window since it won't work (WebKitLegacy only).
    bool willBeBackdropRoot = m_owningLayer->isBackdropRoot() && !paintsIntoWindow();

    // If the RenderView is opaque, then that will occlude any pixels behind it and we don't need
    // to isolate it as a backdrop root.
    //
    // Always allow for the main frame so that clients can intentionally allow backdrop blending outside of the webview by setting it to transparent.
    if (m_owningLayer->isRenderViewLayer() && (m_isMainFrameRenderViewLayer || !protect(compositor())->viewHasTransparentBackground()))
        willBeBackdropRoot = false;

    if (m_graphicsLayer->isBackdropRoot() == willBeBackdropRoot)
        return false;

    protect(m_graphicsLayer)->setIsBackdropRoot(willBeBackdropRoot);
    return true;
}

void RenderLayerBacking::updateScreenCaptureProtection()
{
    CheckedPtr innerBlock = dynamicDowncast<RenderTextControlInnerBlock>(renderer());
    protect(m_graphicsLayer)->setHidesFromScreenCapture(innerBlock && innerBlock->shouldHideFromScreenCapture());
}

void RenderLayerBacking::updateBlendMode(const Style::ComputedStyle& style)
{
    // FIXME: where is the blend mode updated when m_ancestorClippingStacks come and go?
    Ref graphicsLayer = *m_graphicsLayer;
    if (m_ancestorClippingStack) {
        protect(m_ancestorClippingStack->stack().first().clippingLayer)->setBlendMode(style.usedBlendMode());
        graphicsLayer->setBlendMode(BlendMode::Normal);
    } else
        graphicsLayer->setBlendMode(style.usedBlendMode());
}

#if ENABLE(VIDEO)
void RenderLayerBacking::updateVideoGravity(const Style::ComputedStyle& style)
{
    if (!renderer().isRenderVideo())
        return;

    MediaPlayerVideoGravity videoGravity;
    if (!style.objectViewBox().isNone()) {
        // The cropped-frame geometry computed for object-view-box already bakes in
        // object-fit/object-position, so let it fill its (precomputed) contents rect as-is.
        videoGravity = MediaPlayerVideoGravity::Resize;
    } else {
        switch (style.objectFit()) {
        case ObjectFit::None:
        case ObjectFit::ScaleDown:
            // FIXME: Add support for "None" and "ScaleDown" with video gravity modes
            [[fallthrough]];
        case ObjectFit::Fill:
            videoGravity = MediaPlayerVideoGravity::Resize;
            break;
        case ObjectFit::Contain:
            videoGravity = MediaPlayerVideoGravity::ResizeAspect;
            break;
        case ObjectFit::Cover:
            videoGravity = MediaPlayerVideoGravity::ResizeAspectFill;
            break;
        }
    }
    protect(m_graphicsLayer)->setVideoGravity(videoGravity);
}
#endif

void RenderLayerBacking::updateContentsScalingFilters(const Style::ComputedStyle& style)
{
    if (!renderer().isRenderHTMLCanvas() || canvasCompositingStrategy(protect(renderer())) != CanvasAsLayerContents)
        return;
    auto minificationFilter = GraphicsLayer::ScalingFilter::Linear;
    auto magnificationFilter = GraphicsLayer::ScalingFilter::Linear;
    switch (style.imageRendering()) {
    case ImageRendering::CrispEdges:
    case ImageRendering::Pixelated:
        // FIXME: In order to match other code-paths, we treat these the same.
        minificationFilter = GraphicsLayer::ScalingFilter::Nearest;
        magnificationFilter = GraphicsLayer::ScalingFilter::Nearest;
        break;
    default:
        break;
    }
    Ref graphicsLayer = *m_graphicsLayer;
    graphicsLayer->setContentsMinificationFilter(minificationFilter);
    graphicsLayer->setContentsMagnificationFilter(magnificationFilter);
}

#if HAVE(CORE_MATERIAL)
void RenderLayerBacking::updateAppleVisualEffect(const Style::ComputedStyle& style)
{
    AppleVisualEffectData visualEffectData;

    visualEffectData.effect = style.appleVisualEffect();
    visualEffectData.contextEffect = style.usedAppleVisualEffectForSubtree();
    visualEffectData.colorScheme = protect(renderer().document())->useDarkAppearance(&style) ? AppleVisualEffectData::ColorScheme::Dark : AppleVisualEffectData::ColorScheme::Light;

#if HAVE(MATERIAL_HOSTING)
    if (appleVisualEffectIsHostedMaterial(style.appleVisualEffect())) {
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer())) {
            if (renderBox->style().border().hasBorderRadius()) {
                auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderBox->usedStyle(), renderBox->borderBoxRect());
                auto roundedBoxRect = borderShape.deprecatedRoundedRect();
                roundedBoxRect.move(contentOffsetInCompositingLayer());
                visualEffectData.borderRect = roundedBoxRect.pixelSnappedRoundedRectForPainting(pixelSnappingScaleFactor());
            }
        }
    }
#endif

    protect(m_graphicsLayer)->setAppleVisualEffectData(visualEffectData);
}
#endif

NODELETE static bool layerOrAncestorIsTransformedOrUsingCompositedScrolling(RenderLayer& layer)
{
    for (auto* curr = &layer; curr; curr = curr->parent()) {
        if (curr->isTransformed() || curr->hasCompositedScrollableOverflow())
            return true;
    }

    return false;
}

bool RenderLayerBacking::shouldClipCompositedBounds() const
{
#if !PLATFORM(IOS_FAMILY)
    // Scrollbar layers use this layer for relative positioning, so don't clip.
    if (layerForHorizontalScrollbar() || layerForVerticalScrollbar())
        return false;
#endif

    if (protect(renderer())->effectiveCapturedInViewTransition())
        return false;
    if (renderer().style().pseudoElementType() == PseudoElementType::ViewTransitionNew)
        return false;

    if (m_isFrameLayerWithTiledBacking)
        return false;

    if (layerOrAncestorIsTransformedOrUsingCompositedScrolling(*m_owningLayer))
        return false;

    return true;
}

NODELETE static bool hasNonZeroTransformOrigin(const RenderLayerModelObject& renderer)
{
    auto& style = renderer.style();
    auto fixedTransformOriginX = style.transformOriginX().tryFixed();
    auto fixedTransformOriginY = style.transformOriginY().tryFixed();
    return (fixedTransformOriginX && !fixedTransformOriginX->isZero())
        || (fixedTransformOriginY && !fixedTransformOriginY->isZero());
}

bool RenderLayerBacking::updateCompositedBounds()
{
    CheckedRef owningLayer = *m_owningLayer;
    CheckedRef renderer = this->renderer();
    auto boundsFlags = RenderLayer::defaultCalculateLayerBoundsFlags() | RenderLayer::ExcludeHiddenDescendants | RenderLayer::DontConstrainForMask;
    // The mask layer gets these bounds and also masks composited descendants, so include those for a no-clip mask.
    if (renderer->maskHasNoClipLayer())
        boundsFlags.add(RenderLayer::IncludeCompositedDescendants);
    LayoutRect layerBounds = owningLayer->calculateLayerBounds(owningLayer.ptr(), { }, boundsFlags);
    // Clip to the size of the document or enclosing overflow-scroll layer.
    // If this or an ancestor is transformed, we can't currently compute the correct rect to intersect with.
    // We'd need RenderObject::convertContainerToLocalQuad(), which doesn't yet exist.
    if (shouldClipCompositedBounds()) {
        CheckedRef view = renderer->view();
        CheckedPtr rootLayer = view->layer();

        LayoutRect clippingBounds;
        if (renderer->isFixedPositioned() && renderer->container() == view.ptr())
            clippingBounds = view->frameView().rectForFixedPositionLayout();
        else
            clippingBounds = view->unscaledDocumentRect();

        if (owningLayer.ptr() != rootLayer) {
            IntOutsets outsetsForFilters;
            if (view->hasRenderersWithPixelMovingFilter()) {
                auto clipsSampledByFilters = LayoutRect::infiniteRect();
                outsetsForFilters = intersectClipsSampledByFilters(owningLayer, *rootLayer, clipsSampledByFilters);
                expandClipRectByFilterSamplingOutsets(clippingBounds, outsetsForFilters);
                clippingBounds.intersect(clipsSampledByFilters);
            }

            auto backgroundClipRect = owningLayer->backgroundClipRect(RenderLayer::ClipRectsContext(rootLayer, AbsoluteClipRects)).rect();
            expandClipRectByFilterSamplingOutsets(backgroundClipRect, outsetsForFilters);
            clippingBounds.intersect(backgroundClipRect);
        }

        LayoutPoint delta = owningLayer->convertToLayerCoords(rootLayer, LayoutPoint(), RenderLayer::AdjustForColumns);
        clippingBounds.move(-delta.x(), -delta.y());

        layerBounds.intersect(clippingBounds);
    }

    // If the backing provider has overflow:clip, we know all sharing layers are affected by the clip because they are containing-block descendants.
    if (!renderer->hasNonVisibleOverflow()) {
        for (CheckedRef layer : m_backingSharingLayers | dereferenceView) {
            CheckedPtr boundsRootLayer = owningLayer.ptr();
            ASSERT(layer->isDescendantOf(owningLayer));
            auto offset = layer->offsetFromAncestor(owningLayer.ptr());
            auto bounds = layer->calculateLayerBounds(boundsRootLayer, offset, RenderLayer::defaultCalculateLayerBoundsFlags() | RenderLayer::ExcludeHiddenDescendants | RenderLayer::DontConstrainForMask);
            layerBounds.unite(bounds);
        }
    }

    // If the element has a transform-origin that has fixed lengths, and the renderer has zero size,
    // then we need to ensure that the compositing layer has non-zero size so that we can apply
    // the transform-origin via the GraphicsLayer anchorPoint (which is expressed as a fractional value).
    if (layerBounds.isEmpty() && (hasNonZeroTransformOrigin(renderer) || !renderer->style().perspective().isNone())) {
        layerBounds.setWidth(1);
        layerBounds.setHeight(1);
        m_artificiallyInflatedBounds = true;
    } else
        m_artificiallyInflatedBounds = false;

    return setCompositedBounds(layerBounds);
}

void RenderLayerBacking::updateAllowsBackingStoreDetaching(bool allowDetachingForFixed)
{
    auto setAllowsBackingStoreDetaching = [&](bool allowDetaching) {
        Ref graphicsLayer = *m_graphicsLayer;
        if (graphicsLayer->allowsBackingStoreDetaching() == allowDetaching)
            return;

        // isDirectlyCompositedImage depends on this value
        m_owningLayer->setNeedsCompositingConfigurationUpdate();

        graphicsLayer->setAllowsBackingStoreDetaching(allowDetaching);
        if (RefPtr foregroundLayer = m_foregroundLayer)
            foregroundLayer->setAllowsBackingStoreDetaching(allowDetaching);
        forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
            segmentLayer.setAllowsBackingStoreDetaching(allowDetaching);
        });
        if (RefPtr backgroundLayer = m_backgroundLayer)
            backgroundLayer->setAllowsBackingStoreDetaching(allowDetaching);
        if (RefPtr scrolledContentsLayer = m_scrolledContentsLayer)
            scrolledContentsLayer->setAllowsBackingStoreDetaching(allowDetaching);
    };

    if (!m_owningLayer->behavesAsFixed()) {
#if ENABLE(SPATIAL_PORTAL)
        setAllowsBackingStoreDetaching(!RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer));
#else
        setAllowsBackingStoreDetaching(true);
#endif
        return;
    }

    setAllowsBackingStoreDetaching(allowDetachingForFixed);
}

void RenderLayerBacking::updateAfterWidgetResize()
{
    CheckedPtr renderWidget = dynamicDowncast<RenderWidget>(renderer());
    if (!renderWidget)
        return;

    if (CheckedPtr innerCompositor = RenderLayerCompositor::frameContentsCompositor(*renderWidget)) {
        innerCompositor->frameViewDidChangeSize();
        auto snappedContentOrigin = roundPointToDevicePixels(contentsBox().location(), pixelSnappingScaleFactor());
        innerCompositor->frameViewDidChangeLocation(snappedContentOrigin);
    }

    if (RefPtr contentsLayer = layerForContents())
        contentsLayer->setPosition(flooredIntPoint(contentsBox().location()));
}

void RenderLayerBacking::updateAfterLayout(bool needsClippingUpdate, bool needsFullRepaint)
{
    LOG_WITH_STREAM(Compositing, stream << "RenderLayerBacking::updateAfterLayout (layer " << m_owningLayer.get() << " needsClippingUpdate " << needsClippingUpdate << " needsFullRepaint " << needsFullRepaint);

    // This is the main trigger for layout changing layer geometry, but we have to do the work again in updateBackingAndHierarchy()
    // when we know the final compositing hierarchy. We can't just set dirty bits from RenderLayer::setSize() because that doesn't
    // take overflow into account.
    if (updateCompositedBounds()) {
        m_owningLayer->setNeedsCompositingGeometryUpdate();
        // This layer's geometry affects those of its children.
        m_owningLayer->setChildrenNeedCompositingGeometryUpdate();
        m_owningLayer->setSubsequentLayersNeedCompositingRequirementsTraversal();
    } else if (needsClippingUpdate) {
        m_owningLayer->setNeedsCompositingConfigurationUpdate();
        m_owningLayer->setNeedsCompositingGeometryUpdate();
    }
    
    if (needsFullRepaint && canIssueSetNeedsDisplay())
        setContentsNeedDisplay();
}

void RenderLayerBacking::updateReflectionLayer()
{
    Ref graphicsLayer = *m_graphicsLayer;
    if (m_owningLayer->hasReflection()) {
        if (m_owningLayer->reflectionLayer()->backing()) {
            RefPtr reflectionLayer = m_owningLayer->reflectionLayer()->backing()->graphicsLayer();
            graphicsLayer->setReplicatedByLayer(WTF::move(reflectionLayer));
        }
    } else
        graphicsLayer->setReplicatedByLayer(nullptr);
}

// This can only update things that don't require up-to-date layout.
void RenderLayerBacking::updateConfigurationAfterStyleChange()
{
    CheckedRef renderer = this->renderer();
    updateMaskingLayer(renderer->hasMask(), renderer->hasClipPath());

    updateReflectionLayer();

    // FIXME: do we care if opacity is animating?
    CheckedRef style = renderer->style();
    updateOpacity(style);
    updateFilters(style);

    updateBackdropFilters(style);
#if HAVE(CORE_MATERIAL)
    updateAppleVisualEffect(style);
#endif
    updateBackdropRoot();
    updateScreenCaptureProtection();
    updateBlendMode(style);
    updateContentsScalingFilters(style);

#if ENABLE(VIDEO)
    updateVideoGravity(style);
#endif
}

bool RenderLayerBacking::updateConfiguration(const RenderLayer* compositingAncestor)
{
    ASSERT(!m_owningLayer->normalFlowListDirty());
    ASSERT(!m_owningLayer->zOrderListsDirty());
    ASSERT(!renderer().view().needsLayout());

    bool layerConfigChanged = false;
    CheckedRef compositor = this->compositor();
    CheckedRef owningLayer = *m_owningLayer;
    CheckedRef renderer = this->renderer();
    Ref graphicsLayer = *m_graphicsLayer;

    if (updateTransformFlatteningLayer(compositingAncestor))
        layerConfigChanged = true;

    if (updateViewportConstrainedSublayers(compositor->viewportConstrainedSublayers(owningLayer, compositingAncestor)))
        layerConfigChanged = true;

    setBackgroundLayerPaintsFixedRootBackground(compositor->needsFixedRootBackgroundLayer(owningLayer));

    if (updateBackgroundLayer(m_backgroundLayerPaintsFixedRootBackground || m_requiresBackgroundLayer))
        layerConfigChanged = true;

    // Page::delegatesScaling() is set at didCommitLoad, which can be after this backing was created. Has to
    // come after updateBackgroundLayer(), which decides whether there's a contents containment layer.
    updateAppliesPageScale();

    if (updateForegroundLayer(compositor->needsContentsCompositingLayer(owningLayer)))
        layerConfigChanged = true;

#if ENABLE(SPATIAL_PORTAL)
#if PLATFORM(IOS_FAMILY)
    bool needsPortalSelectionLayers = RenderLayerCompositor::isSpatialPortal(renderer);
#else
    bool needsPortalSelectionLayers = false;
#endif
    if (updatePortalSelectionLayers(needsPortalSelectionLayers))
        layerConfigChanged = true;
#endif

    // SVG overlay segment layers depend on which children composited this pass, so recompute after
    // foreground (the two are mutually exclusive for SVG, see updatePaintingPhases).
    if (updateSVGSegmentLayers())
        layerConfigChanged = true;

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    if (updateSystemPreviewBadgeLayer(needsSystemPreviewBadgeLayer())) {
        // Badge layer needs the contents containment layer to live as its parent so it sits next to m_graphicsLayer.
        updateContentsContainmentLayer();
        layerConfigChanged = true;
    }
#endif

    bool needsDescendantsClippingLayer = false;
    bool usesCompositedScrolling = owningLayer->hasCompositedScrollableOverflow();

    if (usesCompositedScrolling) {
        // If it's scrollable, it has to be a box.
        CheckedRef renderBox = downcast<RenderBox>(renderer);
        auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderBox->usedStyle(), renderBox->borderBoxRect());
        FloatRoundedRect contentsClippingRect = borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor());
        needsDescendantsClippingLayer = contentsClippingRect.hasNonZeroRadii() || renderBox->style().hasBorderShape();
    } else
        needsDescendantsClippingLayer = RenderLayerCompositor::clipsCompositingDescendants(owningLayer);

    if (updateScrollingLayers(usesCompositedScrolling))
        layerConfigChanged = true;

    if (updateDescendantClippingLayer(needsDescendantsClippingLayer))
        layerConfigChanged = true;

    ASSERT(compositingAncestor == owningLayer->ancestorCompositingLayer());
    if (updateAncestorClipping(compositor->clippedByAncestor(owningLayer, compositingAncestor), compositingAncestor))
        layerConfigChanged = true;

    if (updateOverflowControlsLayers(requiresHorizontalScrollbarLayer(), requiresVerticalScrollbarLayer(), requiresScrollCornerLayer()))
        layerConfigChanged = true;

    if (layerConfigChanged)
        updateInternalHierarchy();

    // RenderLayerCompositor::adjustOverflowScrollbarContainerLayers() may have reparented the overflowControlsContainer
    // in an earlier update, so always put it back here. We don't yet know if it will get reparented again.
    if (m_overflowControlsContainer && m_overflowControlsContainer->parent() != m_graphicsLayer.get()) {
        graphicsLayer->addChild(*m_overflowControlsContainer);
        // Ensure that we fix up the position of m_overflowControlsContainer.
        owningLayer->setNeedsCompositingGeometryUpdate();
    }

    // After the overflow controls, so the clip escape layers draw over the scrollbars.
    if (RefPtr container = m_clipEscapeLayersContainer; container && (graphicsLayer->children().isEmpty() || graphicsLayer->children().last().ptr() != container.get()))
        graphicsLayer->addChild(*container);

    // FIXME: Overlow controls need to be above the flattening layer?
    if (RefPtr flatteningLayer = tileCacheFlatteningLayer()) {
        if (layerConfigChanged || flatteningLayer->parent() != m_graphicsLayer.get()) {
            // FIXME: m_graphicsLayer children are clobbered in RenderLayerCompositor::updateBackingAndHierarchy(); this probably doesn't work.
            graphicsLayer->addChild(*flatteningLayer);
        }
    }

    if (updateMaskingLayer(renderer->hasMask(), renderer->hasClipPath()))
        layerConfigChanged = true;

    updateReflectionLayer();

    PaintedContentsInfo contentsInfo(*this);

    // Requires layout.
    if (!owningLayer->isRenderViewLayer()) {
        bool didUpdateContentsRect = false;
        updateDirectlyCompositedBoxDecorations(contentsInfo, didUpdateContentsRect);
    } else
        updateRootLayerConfiguration();

    // Requires layout.
    if (contentsInfo.isDirectlyCompositedImage())
        updateImageContents(contentsInfo);

    bool unscaledBitmap = contentsInfo.isUnscaledBitmapOnly();
    if (unscaledBitmap == graphicsLayer->appliesDeviceScale()) {
        graphicsLayer->setAppliesDeviceScale(!unscaledBitmap);
        layerConfigChanged = true;
    }

    bool shouldPaintUsingCompositeCopy = unscaledBitmap && is<RenderHTMLCanvas>(renderer) && owningLayer->hasVisibleContent();
    if (shouldPaintUsingCompositeCopy != m_shouldPaintUsingCompositeCopy) {
        m_shouldPaintUsingCompositeCopy = shouldPaintUsingCompositeCopy;
        graphicsLayer->setShouldPaintUsingCompositeCopy(shouldPaintUsingCompositeCopy);
        layerConfigChanged = true;
    }

    auto attachPluginLayer = [&](RenderEmbeddedObject& rendererEmbeddedObject) {
        RefPtr pluginViewBase = dynamicDowncast<PluginViewBase>(rendererEmbeddedObject.widget());
        if (!pluginViewBase)
            return;

        switch (pluginViewBase->layerHostingStrategy()) {
        case PluginLayerHostingStrategy::None:
            break;
        case PluginLayerHostingStrategy::PlatformLayer:
            SUPPRESS_FORWARD_DECL_ARG graphicsLayer->setContentsToPlatformLayer(pluginViewBase->platformLayer(), GraphicsLayer::ContentsLayerPurpose::Plugin);
            break;
        case PluginLayerHostingStrategy::GraphicsLayer:
            // layer is parented in RenderLayerCompositor::updateBackingAndHierarchy().
            break;
        }
    };

    if (RenderLayerCompositor::isCompositedPlugin(renderer))
        attachPluginLayer(downcast<RenderEmbeddedObject>(renderer));

#if ENABLE(VIDEO)
    else if (CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(renderer); renderVideo && renderVideo->shouldDisplayVideo()) {
        Ref videoElement = downcast<HTMLVideoElement>(*renderer->element());
        if (graphicsLayer->layerMode() == GraphicsLayer::LayerMode::LayerHostingContextId
#if ENABLE(GPU_PROCESS)
            && videoElement->document().settings().blockMediaLayerRehostingInWebContentProcess()
            && videoElement->document().page()
            && videoElement->document().page()->chrome().client().isUsingUISideCompositing()
#endif
            )
            graphicsLayer->setContentsToVideoElement(videoElement, GraphicsLayer::ContentsLayerPurpose::Media);
        else
            graphicsLayer->setContentsToMediaPlayer(protect(videoElement->player()), GraphicsLayer::ContentsLayerPurpose::Media);
        updateContentsRects();
    }
#endif
    else if (RefPtr remoteFrame = is<RenderWidget>(renderer) ? downcast<RenderWidget>(renderer).remoteFrame() : nullptr; remoteFrame && remoteFrame->layerHostingContextIdentifier())
        graphicsLayer->setContentsToPlatformLayerHost(*remoteFrame->layerHostingContextIdentifier());
    else if (shouldSetContentsDisplayDelegate()) {
        RefPtr canvas = downcast<HTMLCanvasElement>(renderer->element());
        if (RefPtr context = canvas->renderingContext())
            context->setContentsToLayer(graphicsLayer);

        layerConfigChanged = true;
    }
#if ENABLE(MODEL_ELEMENT)
    else if (is<RenderModel>(renderer)) {
        RefPtr element = downcast<HTMLModelElement>(renderer->element());

        auto modelBackgroundColor = blendSourceOver(renderer->theme().systemColor(CSSValueID::Canvas, renderer->styleColorOptions(StyleColorOptionsPurpose::Rendering)), rendererBackgroundColor());
        element->configureGraphicsLayer(graphicsLayer, modelBackgroundColor);
        element->sizeMayHaveChanged();

        layerConfigChanged = true;
    }
#endif // ENABLE(MODEL_ELEMENT)

#if ENABLE(SPATIAL_PORTAL)
    if (RefPtr element = renderer->element()) {
        if (CheckedPtr controller = element->spatialPortalController()) {
            configureSpatialPortalLayer(*controller);
            layerConfigChanged = true;
        }
    }
#endif // ENABLE(SPATIAL_PORTAL)

    // FIXME: Why do we do this twice?
    if (CheckedPtr widget = dynamicDowncast<RenderWidget>(renderer)) {
        if (compositor->attachWidgetContentLayersIfNecessary(*widget).layerHierarchyChanged) {
            owningLayer->setNeedsCompositingGeometryUpdate();
            layerConfigChanged = true;
        }
    }

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    bool clipsDescendants = RenderLayerCompositor::hasCompositedWidgetContents(renderer)
        || RenderLayerCompositor::isSeparated(renderer);
    updateSeparatedProperties();
#else
    bool clipsDescendants = RenderLayerCompositor::hasCompositedWidgetContents(renderer);
#endif
    if (clipsDescendants) {
        graphicsLayer->setContentsRectClipsDescendants(true);
        updateContentsRects();
    }

    if (updateBackdropRoot())
        layerConfigChanged = true;

    updateScreenCaptureProtection();

    if (layerConfigChanged)
        updatePaintingPhases();

    return layerConfigChanged;
}

static bool subpixelOffsetFromRendererChanged(const LayoutSize& oldSubpixelOffsetFromRenderer, const LayoutSize& newSubpixelOffsetFromRenderer, float pixelSnappingScaleFactor)
{
    FloatSize previous = snapSizeToDevicePixel(oldSubpixelOffsetFromRenderer, LayoutPoint(), pixelSnappingScaleFactor);
    FloatSize current = snapSizeToDevicePixel(newSubpixelOffsetFromRenderer, LayoutPoint(), pixelSnappingScaleFactor);
    return previous != current;
}

static FloatSize subpixelForLayerPainting(const LayoutPoint& point, float pixelSnappingFactor)
{
    LayoutUnit x = point.x();
    LayoutUnit y = point.y();
    x = x >= 0 ? floorToDevicePixel(x, pixelSnappingFactor) : ceilToDevicePixel(x, pixelSnappingFactor);
    y = y >= 0 ? floorToDevicePixel(y, pixelSnappingFactor) : ceilToDevicePixel(y, pixelSnappingFactor);
    return point - LayoutPoint(x, y);
}

struct OffsetFromRenderer {
    // 1.2px - > { m_devicePixelOffset = 1px m_subpixelOffset = 0.2px }
    LayoutSize m_devicePixelOffset;
    LayoutSize m_subpixelOffset;
};

static OffsetFromRenderer computeOffsetFromRenderer(const LayoutSize& offset, float pixelSnappingScaleFactor)
{
    OffsetFromRenderer offsetFromRenderer;
    offsetFromRenderer.m_subpixelOffset = LayoutSize(subpixelForLayerPainting(toLayoutPoint(offset), pixelSnappingScaleFactor));
    offsetFromRenderer.m_devicePixelOffset = offset - offsetFromRenderer.m_subpixelOffset;
    return offsetFromRenderer;
}

struct SnappedRectInfo {
    LayoutRect m_snappedRect;
    LayoutSize m_snapDelta;
};

static SnappedRectInfo snappedGraphicsLayer(const LayoutSize& offset, const LayoutSize& size, const RenderLayerModelObject& renderer)
{
    SnappedRectInfo snappedGraphicsLayer;
    LayoutRect graphicsLayerRect = LayoutRect(toLayoutPoint(offset), size);
    snappedGraphicsLayer.m_snappedRect = LayoutRect(snapRectToDevicePixelsIfNeeded(graphicsLayerRect, renderer));
    snappedGraphicsLayer.m_snapDelta = snappedGraphicsLayer.m_snappedRect.location() - toLayoutPoint(offset);
    return snappedGraphicsLayer;
}

static LayoutSize computeOffsetFromAncestorGraphicsLayer(const RenderLayer* compositedAncestor, const LayoutPoint& location, float pixelSnappingScaleFactor)
{
    if (!compositedAncestor)
        return toLayoutSize(location);

    // FIXME: This is a workaround until after webkit.org/b/162634 gets fixed. ancestorSubpixelOffsetFromRenderer
    // could be stale when a dynamic composited state change triggers a pre-order updateGeometry() traversal.
    LayoutSize ancestorSubpixelOffsetFromRenderer = compositedAncestor->backing()->subpixelOffsetFromRenderer();
    LayoutRect ancestorCompositedBounds = compositedAncestor->backing()->compositedBounds();
    LayoutSize floored = toLayoutSize(LayoutPoint(floorPointToDevicePixels(ancestorCompositedBounds.location() - ancestorSubpixelOffsetFromRenderer, pixelSnappingScaleFactor)));
    LayoutSize ancestorRendererOffsetFromAncestorGraphicsLayer = -(floored + ancestorSubpixelOffsetFromRenderer);
    return ancestorRendererOffsetFromAncestorGraphicsLayer + toLayoutSize(location);
}

class ComputedOffsets {
public:
    ComputedOffsets(const RenderLayer& renderLayer, const RenderLayer* compositingAncestor, const LayoutRect& localRect, const LayoutRect& parentGraphicsLayerRect, const LayoutRect& primaryGraphicsLayerRect)
        : m_renderLayer(renderLayer)
        , m_compositingAncestor(compositingAncestor)
        , m_location(localRect.location())
        , m_parentGraphicsLayerOffset(toLayoutSize(parentGraphicsLayerRect.location()))
        , m_primaryGraphicsLayerOffset(toLayoutSize(primaryGraphicsLayerRect.location()))
        , m_pixelSnappingScaleFactor(renderLayer.renderer().documentState().pixelSnappingScaleFactor)
    {
    }

    LayoutSize fromParentGraphicsLayer()
    {
        if (!m_fromParentGraphicsLayer)
            m_fromParentGraphicsLayer = fromAncestorGraphicsLayer() - m_parentGraphicsLayerOffset;
        return m_fromParentGraphicsLayer.value();
    }
    
    LayoutSize fromPrimaryGraphicsLayer()
    {
        if (!m_fromPrimaryGraphicsLayer)
            m_fromPrimaryGraphicsLayer = fromAncestorGraphicsLayer() - m_parentGraphicsLayerOffset - m_primaryGraphicsLayerOffset;
        return m_fromPrimaryGraphicsLayer.value();
    }
    
private:
    LayoutSize fromAncestorGraphicsLayer()
    {
        if (!m_fromAncestorGraphicsLayer) {
            LayoutPoint localPointInAncestorRenderLayerCoords = protect(m_renderLayer)->convertToLayerCoords(protect(m_compositingAncestor).get(), m_location, RenderLayer::AdjustForColumns);
            m_fromAncestorGraphicsLayer = computeOffsetFromAncestorGraphicsLayer(m_compositingAncestor, localPointInAncestorRenderLayerCoords, m_pixelSnappingScaleFactor);
        }
        return m_fromAncestorGraphicsLayer.value();
    }

    std::optional<LayoutSize> m_fromAncestorGraphicsLayer;
    std::optional<LayoutSize> m_fromParentGraphicsLayer;
    std::optional<LayoutSize> m_fromPrimaryGraphicsLayer;
    
    const RenderLayer& m_renderLayer;
    const RenderLayer* m_compositingAncestor;
    // Location is relative to the renderer.
    const LayoutPoint m_location;
    const LayoutSize m_parentGraphicsLayerOffset;
    const LayoutSize m_primaryGraphicsLayerOffset;
    float m_pixelSnappingScaleFactor;
};

LayoutRect RenderLayerBacking::computePrimaryGraphicsLayerRect(const RenderLayer* compositedAncestor, const LayoutRect& parentGraphicsLayerRect) const
{
    ComputedOffsets compositedBoundsOffset(*m_owningLayer, compositedAncestor, compositedBounds(), parentGraphicsLayerRect, { });
    return LayoutRect(encloseRectToDevicePixels(LayoutRect(toLayoutPoint(compositedBoundsOffset.fromParentGraphicsLayer()), compositedBounds().size()),
        pixelSnappingScaleFactor()));
}

// FIXME: See if we need this now that updateGeometry() is always called in post-order traversal.
LayoutRect RenderLayerBacking::computeParentGraphicsLayerRect(const RenderLayer* compositedAncestor) const
{
    if (!compositedAncestor || !compositedAncestor->backing())
        return protect(renderer().view())->documentRect();

    auto* ancestorBacking = compositedAncestor->backing();
    LayoutRect parentGraphicsLayerRect;
    if (m_owningLayer->isInsideFragmentedFlow()) {
        // FIXME: flows/columns need work.
        LayoutRect ancestorCompositedBounds = ancestorBacking->compositedBounds();
        ancestorCompositedBounds.setLocation(LayoutPoint());
        parentGraphicsLayerRect = ancestorCompositedBounds;
    }

    CheckedPtr ancestorRenderBox = dynamicDowncast<RenderBox>(compositedAncestor->renderer());
    if (!ancestorRenderBox)
        return parentGraphicsLayerRect;

    if (ancestorBacking->hasClippingLayer()) {
        // If the compositing ancestor has a layer to clip children, we parent in that, and therefore position relative to it.
        LayoutRect clippingBox = clippingLayerBox(*ancestorRenderBox);
        LayoutSize clippingBoxOffset = computeOffsetFromAncestorGraphicsLayer(compositedAncestor, clippingBox.location(), pixelSnappingScaleFactor());
        parentGraphicsLayerRect = snappedGraphicsLayer(clippingBoxOffset, clippingBox.size(), protect(renderer())).m_snappedRect;
    }

    if (compositedAncestor->hasCompositedScrollableOverflow()) {
        CheckedPtr scrollableArea = compositedAncestor->scrollableArea();
        ASSERT(scrollableArea);

        LayoutRect ancestorCompositedBounds = ancestorBacking->compositedBounds();
        LayoutRect scrollContainerBox = scrollContainerLayerBox(*ancestorRenderBox);
        ScrollOffset scrollOffset = scrollableArea->scrollOffset();
        auto scrolledContentsLocation = scrollContainerBox.location() - toLayoutSize(ancestorCompositedBounds.location());
        if (!ancestorBacking->hasClippingLayer()) {
            // Match the pixel-snapped position of the ancestor's scroll container layer (see updateGeometry()).
            auto scrollContainerOffset = computeOffsetFromAncestorGraphicsLayer(compositedAncestor, scrollContainerBox.location(), pixelSnappingScaleFactor());
            scrolledContentsLocation = snappedGraphicsLayer(scrollContainerOffset, scrollContainerBox.size(), protect(renderer())).m_snappedRect.location();
        }
        parentGraphicsLayerRect = LayoutRect(scrolledContentsLocation - toLayoutSize(scrollOffset), scrollContainerBox.size());
    }

    return parentGraphicsLayerRect;
}

static FloatRoundedRect contentsClippingRectForCornerShape(const FloatRoundedRect& clippingRect, const Style::ComputedStyle& style)
{
    if (style.border().hasNonRoundCornerShape())
        return FloatRoundedRect { clippingRect.rect() };
    return clippingRect;
}

static void setContentsClipShapePath(GraphicsLayer& graphicsLayer, const Style::ComputedStyle& style, const Paint::BorderShapePainter& borderShape, float pixelSnappingScaleFactor, const FloatSize& offset)
{
    if (!style.border().hasCornerShapeOutsideRoundedRect() && !style.hasBorderShape()) {
        if (!graphicsLayer.contentsClipShapePath().isEmpty())
            graphicsLayer.setContentsClipShapePath({ });
        return;
    }

    auto shapePath = borderShape.pathForInnerShape(pixelSnappingScaleFactor);
    shapePath.translate(offset);
    graphicsLayer.setContentsClipShapePath(shapePath);
}

void RenderLayerBacking::updateAnimationExtent()
{
    auto computeAnimationExtent = [&] () -> std::optional<FloatRect> {
        auto styleable = Styleable::fromRenderer(protect(renderer()));
        if (!styleable || !styleable->isRunningOrAboutToRunAcceleratedTransformRelatedAnimation())
            return { };
        LayoutRect animatedBounds;
        if (protect(*m_owningLayer)->getOverlapBoundsIncludingChildrenAccountingForTransformAnimations(animatedBounds, RenderLayer::IncludeCompositedDescendants))
            return FloatRect(animatedBounds);
        return { };
    };
    protect(m_graphicsLayer)->setAnimationExtent(computeAnimationExtent());
}

void RenderLayerBacking::updateGeometry(const RenderLayer* compositedAncestor)
{
    ASSERT(!m_owningLayer->normalFlowListDirty());
    ASSERT(!m_owningLayer->zOrderListsDirty());
    ASSERT(!m_owningLayer->descendantDependentFlagsAreDirty());
    ASSERT(!renderer().view().needsLayout());

    CheckedRef renderer = this->renderer();
    CheckedRef owningLayer = *m_owningLayer;
    Ref graphicsLayer = *m_graphicsLayer;
    CheckedRef style = renderer->style();
    const auto pixelSnappingScaleFactor = this->pixelSnappingScaleFactor();

    updateTransform(style);
    updateOpacity(style);
    updateFilters(style);
    updateBackdropFilters(style);
#if HAVE(CORE_MATERIAL)
    updateAppleVisualEffect(style);
#endif
    updateBackdropRoot();
    updateScreenCaptureProtection();
#if ENABLE(SPATIAL_PORTAL)
    updateIsHostedInSpatialPortalScene();
#endif
    updateBlendMode(style);
    updateContentsScalingFilters(style);

#if ENABLE(VIDEO)
    updateVideoGravity(style);
#endif

    ASSERT(compositedAncestor == owningLayer->ancestorCompositingLayer());
    LayoutRect parentGraphicsLayerRect = computeParentGraphicsLayerRect(compositedAncestor);

    // If our content is being used in a view-transition, then all positioning is handled using a synthesized 'transform' property on the wrapping
    // ::view-transition-new element. Set the parent graphics layer rect to that of the pseudo, adjusted into coordinates of the parent layer.
    if (renderer->effectiveCapturedInViewTransition() && renderer->element()) {
        if (RefPtr activeViewTransition = renderer->document().activeViewTransition()) {
            if (CheckedPtr viewTransitionCapture = activeViewTransition->viewTransitionNewPseudoForCapturedElement(renderer)) {
                ComputedOffsets computedOffsets(owningLayer, compositedAncestor, viewTransitionCapture->captureOverflowRect(), { }, { });
                parentGraphicsLayerRect = LayoutRect(snapRectToDevicePixelsIfNeeded(LayoutRect(toLayoutPoint(computedOffsets.fromParentGraphicsLayer()), viewTransitionCapture->captureOverflowRect().size()), renderer));
            }
        }
    }

    if (m_ancestorClippingStack)
        updateClippingStackLayerGeometry(*m_ancestorClippingStack, compositedAncestor, parentGraphicsLayerRect);

    LayoutRect primaryGraphicsLayerRect = computePrimaryGraphicsLayerRect(compositedAncestor, parentGraphicsLayerRect);

    ComputedOffsets compositedBoundsOffset(owningLayer, compositedAncestor, compositedBounds(), parentGraphicsLayerRect, primaryGraphicsLayerRect);
    ComputedOffsets rendererOffset(owningLayer, compositedAncestor, { }, parentGraphicsLayerRect, primaryGraphicsLayerRect);

    m_compositedBoundsOffsetFromGraphicsLayer = compositedBoundsOffset.fromPrimaryGraphicsLayer();

    auto primaryLayerPosition = primaryGraphicsLayerRect.location();

    // FIXME: reflections should force transform-style to be flat in the style: https://bugs.webkit.org/show_bug.cgi?id=106959
    bool preserves3D = style->usedTransformStyle3D() == TransformStyle3D::Preserve3D && !renderer->hasReflection();

    if (RefPtr viewportAnchorLayer = m_viewportAnchorLayer) {
        if (RefPtr viewportClippingLayer = m_viewportClippingLayer) {
            ASSERT(compositedAncestor == renderer->view().layer());
            auto fixedPositionRect = protect(renderer->view().frameView())->rectForFixedPositionLayout();
            if (m_ancestorClippingStack) {
                for (auto& entry : m_ancestorClippingStack->stack()) {
                    if (entry.clippingLayer)
                        fixedPositionRect.moveBy(-LayoutPoint { entry.clippingLayer->position() });
                }
            }

            // RenderView's layer has a non-zero offsetFromGraphicsLayer in RTL content; we have to account
            // for that to map rectForFixedPositionLayout from content to GraphicsLayer coordinates.
            CheckedPtr renderViewLayer = renderer->view().layer();
            ASSERT(renderViewLayer->isComposited());
            fixedPositionRect.move(renderViewLayer->backing()->contentOffsetInCompositingLayer());

            viewportClippingLayer->setPosition(fixedPositionRect.location());
            viewportClippingLayer->setSize(fixedPositionRect.size());
            primaryLayerPosition.moveBy(-fixedPositionRect.location());
        }
        viewportAnchorLayer->setPosition(primaryLayerPosition);
        primaryLayerPosition = { };
    }

    setNeedsFixedContainerEdgesUpdateIfNeeded();

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    if (m_systemPreviewWrapperLayer) {
        m_systemPreviewWrapperLayer->setPreserves3D(preserves3D);
        m_systemPreviewWrapperLayer->setPosition(primaryLayerPosition);
        primaryLayerPosition = { };
        m_systemPreviewWrapperLayer->setSize(primaryGraphicsLayerRect.size());
    }
#endif

    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer) {
        contentsContainmentLayer->setPreserves3D(preserves3D);
        contentsContainmentLayer->setPosition(primaryLayerPosition);
        primaryLayerPosition = { };
        // Use the same size as m_graphicsLayer so transforms behave correctly.
        contentsContainmentLayer->setSize(primaryGraphicsLayerRect.size());
    }

    updateAnimationExtent();
    graphicsLayer->setPreserves3D(preserves3D);
    graphicsLayer->setBackfaceVisibility(style->backfaceVisibility() == BackfaceVisibility::Visible);

    graphicsLayer->setPosition(primaryLayerPosition);
    graphicsLayer->setSize(primaryGraphicsLayerRect.size());
    if (hasTiledBackingFlatteningLayer())
        protect(m_childContainmentLayer)->setSize(primaryGraphicsLayerRect.size());

    // Compute renderer offset from primary graphics layer. Note that primaryGraphicsLayerRect is in parentGraphicsLayer's coordinate system which is not necessarily
    // the same as the ancestor graphics layer.
    OffsetFromRenderer primaryGraphicsLayerOffsetFromRenderer;
    LayoutSize oldSubpixelOffsetFromRenderer = m_subpixelOffsetFromRenderer;
    primaryGraphicsLayerOffsetFromRenderer = computeOffsetFromRenderer(-rendererOffset.fromPrimaryGraphicsLayer(), pixelSnappingScaleFactor);
    m_subpixelOffsetFromRenderer = primaryGraphicsLayerOffsetFromRenderer.m_subpixelOffset;
    m_hasSubpixelRounding = !m_subpixelOffsetFromRenderer.isZero() || compositedBounds().size() != primaryGraphicsLayerRect.size();

    if (primaryGraphicsLayerOffsetFromRenderer.m_devicePixelOffset != graphicsLayer->offsetFromRenderer())
        graphicsLayer->setOffsetFromRenderer(primaryGraphicsLayerOffsetFromRenderer.m_devicePixelOffset);

    // If we have a layer that clips children, position it.
    LayoutRect clippingBox;
    if (RefPtr clipLayer = clippingLayer()) {
        // clipLayer is the m_childContainmentLayer.
        clippingBox = clippingLayerBox(renderer);
        // Clipping layer is parented in the primary graphics layer.
        LayoutSize clipBoxOffsetFromGraphicsLayer = toLayoutSize(clippingBox.location()) + rendererOffset.fromPrimaryGraphicsLayer();
        SnappedRectInfo snappedClippingGraphicsLayer = snappedGraphicsLayer(clipBoxOffsetFromGraphicsLayer, clippingBox.size(), renderer);
        clipLayer->setPosition(snappedClippingGraphicsLayer.m_snappedRect.location());
        clipLayer->setSize(snappedClippingGraphicsLayer.m_snappedRect.size());
        clipLayer->setOffsetFromRenderer(toLayoutSize(clippingBox.location() - snappedClippingGraphicsLayer.m_snapDelta));

        auto computeMasksToBoundsRect = [&] {
            if ((renderer->hasClipPath() || renderer->usedStyle().hasBorderRadius())) {
                auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderer->usedStyle(), owningLayer->rendererBorderBoxRect());
                auto contentsClippingRect = contentsClippingRectForCornerShape(borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor), style);
                contentsClippingRect.move(LayoutSize(-clipLayer->offsetFromRenderer()));
                return contentsClippingRect;
            }

            return FloatRoundedRect { FloatRect { { }, snappedClippingGraphicsLayer.m_snappedRect.size() } };
        };

        clipLayer->setContentsClippingRect(computeMasksToBoundsRect());

        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer)) {
            auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(box->usedStyle(), owningLayer->rendererBorderBoxRect());
            setContentsClipShapePath(*clipLayer, style, borderShape, pixelSnappingScaleFactor, -clipLayer->offsetFromRenderer());
        }
    }

    if (m_maskLayer)
        updateMaskingLayerGeometry();

    updateChildrenTransformAndAnchorPoint(primaryGraphicsLayerRect, rendererOffset.fromParentGraphicsLayer());

    if (owningLayer->reflectionLayer() && owningLayer->reflectionLayer()->isComposited()) {
        auto* reflectionBacking = owningLayer->reflectionLayer()->backing();
        reflectionBacking->updateGeometry(owningLayer.ptr());
        
        // The reflection layer has the bounds of m_owningLayer.reflectionLayer(),
        // but the reflected layer is the bounds of this layer, so we need to position it appropriately.
        FloatRect layerBounds = this->compositedBounds();
        FloatRect reflectionLayerBounds = reflectionBacking->compositedBounds();
        reflectionBacking->graphicsLayer()->setReplicatedLayerPosition(FloatPoint(layerBounds.location() - reflectionLayerBounds.location()));
    }

    if (RefPtr scrollContainerLayer = m_scrollContainerLayer) {
        ASSERT(m_scrolledContentsLayer);
        Ref scrolledContentsLayer = *m_scrolledContentsLayer;
        LayoutRect scrollContainerBox = scrollContainerLayerBox(downcast<RenderBox>(renderer));
        LayoutRect parentLayerBounds = clippingLayer() ? scrollContainerBox : compositedBounds();

        auto unsnappedScrollContainerPosition = scrollContainerBox.location() - parentLayerBounds.location();
        LayoutSize scrollContainerSnapOffset;
        if (!clippingLayer()) {
            // Snap the same way the clipping layers of descendants are snapped (see updateClippingStackLayerGeometry()),
            // so that content clipped by this layer and content clipped by those layers agree on the first device pixel row.
            // The scrolled contents must not move along with the clip, so the offset from the renderer absorbs the snap.
            auto scrollContainerOffsetFromGraphicsLayer = toLayoutSize(scrollContainerBox.location()) + rendererOffset.fromPrimaryGraphicsLayer();
            auto snappedScrollContainerPosition = snappedGraphicsLayer(scrollContainerOffsetFromGraphicsLayer, scrollContainerBox.size(), renderer).m_snappedRect.location();
            scrollContainerSnapOffset = snappedScrollContainerPosition - toLayoutPoint(unsnappedScrollContainerPosition);
        }
        scrollContainerLayer->setPosition(FloatPoint(toLayoutPoint(unsnappedScrollContainerPosition + scrollContainerSnapOffset)));
        scrollContainerLayer->setSize(roundedIntSize(LayoutSize(scrollContainerBox.width(), scrollContainerBox.height())));

        CheckedPtr scrollableArea = owningLayer->scrollableArea();
        ASSERT(scrollableArea);

        ScrollOffset scrollOffset = scrollableArea->scrollOffset();
        updateScrollOffset(scrollOffset);

        FloatSize oldScrollingLayerOffset = scrollContainerLayer->offsetFromRenderer();
        scrollContainerLayer->setOffsetFromRenderer(toLayoutSize(scrollContainerBox.location()) + scrollContainerSnapOffset);

        bool paddingBoxOffsetChanged = oldScrollingLayerOffset != scrollContainerLayer->offsetFromRenderer();

        IntSize scrollSize;
        if (scrollableArea)
            scrollSize = IntSize(scrollableArea->scrollWidth(), scrollableArea->scrollHeight());
        if (scrollSize != scrolledContentsLayer->size() || paddingBoxOffsetChanged)
            scrolledContentsLayer->setNeedsDisplay();

        scrolledContentsLayer->setSize(scrollSize);
        scrolledContentsLayer->setScrollOffset(scrollOffset, GraphicsLayer::ShouldSetNeedsDisplay::DoNotSet);
        scrolledContentsLayer->setOffsetFromRenderer(toLayoutSize(scrollContainerBox.location()) + scrollContainerSnapOffset, GraphicsLayer::ShouldSetNeedsDisplay::DoNotSet);
        
        adjustTiledBackingCoverage();
    }

    if (RefPtr overflowControlsContainer = m_overflowControlsContainer) {
        LayoutRect overflowControlsBox = overflowControlsHostLayerRect(downcast<RenderBox>(renderer));
        LayoutSize boxOffsetFromGraphicsLayer = toLayoutSize(overflowControlsBox.location()) + rendererOffset.fromPrimaryGraphicsLayer();
        SnappedRectInfo snappedBoxInfo = snappedGraphicsLayer(boxOffsetFromGraphicsLayer, overflowControlsBox.size(), renderer);

        overflowControlsContainer->setPosition(snappedBoxInfo.m_snappedRect.location());
        overflowControlsContainer->setSize(snappedBoxInfo.m_snappedRect.size());
        overflowControlsContainer->setMasksToBounds(true);
    }

    // Computes the base size and offset shared by the foreground layer and the SVG segment overlay
    // layers. All of them start from the primary graphics layer's geometry. A segment paints only part
    // of the content, but which part is decided by its range in the flat item list, not by geometry, so
    // every overlay starts at this full size and gets cropped down to its slice below.
    // FIXME: an overlay crops only the far (bottom-right) edge of its backing, never the near
    // (top-left) edge, so it keeps the primary layer's origin and stays larger than its slice.
    // Cropping the near edge too would move that origin and shift the paint coordinate system. Making
    // that work reliably needs a follow-up investigation.
    auto computeForegroundLikeGeometry = [&](FloatSize& outSize, FloatSize& outOffset, GraphicsLayer::ShouldSetNeedsDisplay& outNeedsDisplay) {
        outNeedsDisplay = GraphicsLayer::ShouldSetNeedsDisplay::Set;
        if (m_scrolledContentsLayer) {
            outSize = m_scrolledContentsLayer->size();
            outOffset = m_scrolledContentsLayer->offsetFromRenderer() - toLayoutSize(m_scrolledContentsLayer->scrollOffset());
            outNeedsDisplay = GraphicsLayer::ShouldSetNeedsDisplay::DoNotSet;
        } else if (hasClippingLayer()) {
            // If we have a clipping layer (which clips descendants), then the foreground layer is a child of it,
            // so that it gets correctly sorted with children. In that case, position relative to the clipping layer.
            outSize = FloatSize(clippingBox.size());
            outOffset = toFloatSize(clippingBox.location());
        } else {
            outSize = primaryGraphicsLayerRect.size();
            outOffset = graphicsLayer->offsetFromRenderer();
        }
    };

    if (RefPtr foregroundLayer = m_foregroundLayer) {
        FloatSize foregroundSize;
        FloatSize foregroundOffset;
        auto needsDisplayOnOffsetChange = GraphicsLayer::ShouldSetNeedsDisplay::Set;
        computeForegroundLikeGeometry(foregroundSize, foregroundOffset, needsDisplayOnOffsetChange);

        foregroundLayer->setPosition({ });
        foregroundLayer->setSize(foregroundSize);
        foregroundLayer->setOffsetFromRenderer(foregroundOffset, needsDisplayOnOffsetChange);
    }

#if ENABLE(SPATIAL_PORTAL)
    if (RefPtr portalSelectionLayer = m_portalSelectionLayer) {
        FloatSize selectionSize;
        FloatSize selectionOffset;
        auto needsDisplayOnOffsetChange = GraphicsLayer::ShouldSetNeedsDisplay::DoNotSet;
        computeForegroundLikeGeometry(selectionSize, selectionOffset, needsDisplayOnOffsetChange);

        portalSelectionLayer->setPosition({ });
        portalSelectionLayer->setSize(selectionSize);
        portalSelectionLayer->setOffsetFromRenderer(selectionOffset, GraphicsLayer::ShouldSetNeedsDisplay::DoNotSet);

        if (RefPtr portalSelectionMaskLayer = m_portalSelectionMaskLayer) {
            portalSelectionMaskLayer->setPosition({ });
            portalSelectionMaskLayer->setSize(selectionSize);
            FloatRect maskContentsRect { { }, selectionSize };
            if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer)) {
                maskContentsRect = snapRectToDevicePixelsIfNeeded(renderBox->paddingBoxRect(), renderer);
                maskContentsRect.move(-selectionOffset);
            }
            portalSelectionMaskLayer->setContentsRect(maskContentsRect);
            portalSelectionMaskLayer->setContentsClippingRect(FloatRoundedRect(maskContentsRect));
        }
    }
#endif

    if (!m_svgPaintOrderSegments.isEmpty()) {
        FloatSize foregroundLikeSize;
        FloatSize foregroundLikeOffset;
        auto needsDisplayOnOffsetChange = GraphicsLayer::ShouldSetNeedsDisplay::Set;
        computeForegroundLikeGeometry(foregroundLikeSize, foregroundLikeOffset, needsDisplayOnOffsetChange);
        updateSVGSegmentLayerGeometry(foregroundLikeSize, foregroundLikeOffset, needsDisplayOnOffsetChange);
    }

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    updateSystemPreviewBadgeLayerGeometry();
#endif

    if (RefPtr backgroundLayer = m_backgroundLayer) {
        FloatPoint backgroundPosition;
        FloatSize backgroundSize = primaryGraphicsLayerRect.size();
        if (backgroundLayerPaintsFixedRootBackground()) {
            CheckedRef frameView = renderer->view().frameView();
            backgroundPosition = frameView->scrollPositionForFixedPosition();
            backgroundSize = frameView->layoutSize();
        } else {
            auto boundingBox = renderer->objectBoundingBox();
            backgroundPosition = boundingBox.location();
            backgroundSize = boundingBox.size();
        }
        backgroundLayer->setPosition(backgroundPosition);
        backgroundLayer->setSize(backgroundSize);
        backgroundLayer->setOffsetFromRenderer(graphicsLayer->offsetFromRenderer());
    }

    // If this layer was created just for clipping or to apply perspective, it doesn't need its own backing store.
    LayoutRect ancestorCompositedBounds = compositedAncestor ? compositedAncestor->backing()->compositedBounds() : LayoutRect();
    setRequiresOwnBackingStore(protect(owningLayer->compositor())->requiresOwnBackingStore(owningLayer, compositedAncestor,
        LayoutRect(toLayoutPoint(compositedBoundsOffset.fromParentGraphicsLayer()), compositedBounds().size()), ancestorCompositedBounds));
    updateBackdropFiltersGeometry();
    updateAfterWidgetResize();

    positionOverflowControlsLayers();

    if (subpixelOffsetFromRendererChanged(oldSubpixelOffsetFromRenderer, m_subpixelOffsetFromRenderer, pixelSnappingScaleFactor) && canIssueSetNeedsDisplay())
        setContentsNeedDisplay();

#if ENABLE(MODEL_ELEMENT)
    if (is<RenderModel>(renderer))
        protect(downcast<HTMLModelElement>(renderer->element()))->sizeMayHaveChanged();
#endif

#if ENABLE(SPATIAL_PORTAL)
    if (RefPtr element = renderer->element()) {
        if (CheckedPtr controller = element->spatialPortalController())
            controller->sizeMayHaveChanged();
    }
#endif
}

void RenderLayerBacking::adjustOverflowControlsPositionRelativeToAncestor(const RenderLayer& ancestorLayer)
{
    ASSERT(m_overflowControlsContainer);
    ASSERT(ancestorLayer.isComposited());
    auto ancestorBacking = ancestorLayer.backing();
    if (!ancestorBacking)
        return;

    LayoutRect parentGraphicsLayerRect = computeParentGraphicsLayerRect(&ancestorLayer);
    LayoutRect primaryGraphicsLayerRect = computePrimaryGraphicsLayerRect(&ancestorLayer, parentGraphicsLayerRect);

    CheckedRef renderer = this->renderer();
    auto overflowControlsRect = overflowControlsHostLayerRect(downcast<RenderBox>(renderer));

    if (overflowControlsHostLayerAncestorClippingStack())
        updateClippingStackLayerGeometry(*m_overflowControlsHostLayerAncestorClippingStack, &ancestorLayer, parentGraphicsLayerRect);

    ComputedOffsets rendererOffset(*m_owningLayer, &ancestorLayer, { }, parentGraphicsLayerRect, primaryGraphicsLayerRect);

    LayoutSize boxOffsetFromGraphicsLayer = toLayoutSize(overflowControlsRect.location()) + rendererOffset.fromParentGraphicsLayer();
    SnappedRectInfo snappedBoxInfo = snappedGraphicsLayer(boxOffsetFromGraphicsLayer, overflowControlsRect.size(), renderer);

    Ref overflowControlsContainer = *m_overflowControlsContainer;
    overflowControlsContainer->setPosition(snappedBoxInfo.m_snappedRect.location());
    overflowControlsContainer->setSize(snappedBoxInfo.m_snappedRect.size());
}

void RenderLayerBacking::setLocationOfScrolledContents(ScrollOffset scrollOffset, ScrollingLayerPositionAction setOrSync)
{
    Ref scrollContainerLayer = *m_scrollContainerLayer;
    if (setOrSync == ScrollingLayerPositionAction::Sync)
        scrollContainerLayer->syncBoundsOrigin(scrollOffset);
    else
        scrollContainerLayer->setBoundsOrigin(scrollOffset);
}

void RenderLayerBacking::updateScrollOffset(ScrollOffset scrollOffset)
{
    CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
    ASSERT(scrollableArea);

    if (scrollableArea->currentScrollType() == ScrollType::User) {
        // If scrolling is happening externally, we don't want to touch the layer bounds origin here because that will cause jitter.
        setLocationOfScrolledContents(scrollOffset, ScrollingLayerPositionAction::Sync);
        scrollableArea->setRequiresScrollPositionReconciliation(true);
    } else {
        // Note that we implement the contents offset via the bounds origin on this layer, rather than a position on the sublayer.
        setLocationOfScrolledContents(scrollOffset, ScrollingLayerPositionAction::Set);
        scrollableArea->setRequiresScrollPositionReconciliation(false);
    }

    ASSERT(m_scrolledContentsLayer->position().isZero());
}

void RenderLayerBacking::updateAfterDescendants()
{
    updateAnimationExtent();

    // FIXME: this potentially duplicates work we did in updateConfiguration().
    PaintedContentsInfo contentsInfo(*this);
    Ref graphicsLayer = *m_graphicsLayer;

    if (!m_owningLayer->isRenderViewLayer()) {
        bool didUpdateContentsRect = false;
        updateDirectlyCompositedBoxDecorations(contentsInfo, didUpdateContentsRect);
        if (!didUpdateContentsRect && graphicsLayer->usesContentsLayer())
            resetContentsRect();
    }

    updateDrawsContent(contentsInfo);

    if (!m_isMainFrameRenderViewLayer && !m_isFrameLayerWithTiledBacking && !m_requiresBackgroundLayer) {
        // For non-root layers, background is always painted by the primary graphics layer.
        ASSERT(!m_backgroundLayer);
        graphicsLayer->setContentsOpaque(!m_hasSubpixelRounding && protect(*m_owningLayer)->backgroundIsKnownToBeOpaqueInRect(compositedBounds()));
    }

    graphicsLayer->setContentsVisible(m_owningLayer->hasVisibleContent() || hasVisibleNonCompositedDescendants());
    if (RefPtr scrollContainerLayer = m_scrollContainerLayer) {
        scrollContainerLayer->setContentsVisible(renderer().usedStyle().visibility() == UsedVisibility::Visible);

        bool userInteractive = protect(renderer())->visibleToHitTesting();
        scrollContainerLayer->setUserInteractionEnabled(userInteractive);
        if (RefPtr layerForHorizontalScrollbar = m_layerForHorizontalScrollbar)
            layerForHorizontalScrollbar->setUserInteractionEnabled(userInteractive);
        if (RefPtr layerForVerticalScrollbar = m_layerForVerticalScrollbar)
            layerForVerticalScrollbar->setUserInteractionEnabled(userInteractive);
        if (RefPtr layerForScrollCorner = m_layerForScrollCorner)
            layerForScrollCorner->setUserInteractionEnabled(userInteractive);
    }

#if ENABLE(SPATIAL_PORTAL)
    if (RefPtr element = renderer().element()) {
        if (CheckedPtr controller = element->spatialPortalController())
            updatePortalPromotedChildren(*controller);
    }
#endif
}

#if ENABLE(SPATIAL_PORTAL)
void RenderLayerBacking::configureSpatialPortalLayer(SpatialPortalController& controller)
{
    updateContentsRects();
    CheckedRef renderer = this->renderer();
    auto portalBackgroundColor = blendSourceOver(renderer->theme().systemColor(CSSValueID::Canvas, renderer->styleColorOptions(StyleColorOptionsPurpose::Rendering)), rendererBackgroundColor());
    controller.configureGraphicsLayer(protect(*m_graphicsLayer), portalBackgroundColor, protect(m_portalSelectionLayer).get(), protect(m_portalSelectionMaskLayer).get());
    controller.sizeMayHaveChanged();
}

static bool collectPortalHostedLayers(RenderLayer& promotedChild, NodeIdentifier rootNodeID, RenderLayer& layer, const FloatPoint& childOriginInPortal, const FloatSize& childSize, Vector<PortalPromotedChild>& children)
{
    if (auto* backing = layer.backing()) {
#if ENABLE(VIDEO)
        CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(layer.renderer());
        bool isHostedVideo = renderVideo && renderVideo->shouldDisplayVideo() && renderVideo->supportsAcceleratedRendering();
#else
        bool isHostedVideo = false;
#endif
        if ((!isHostedVideo && backing->foregroundLayer()) || backing->backgroundLayer() || backing->hasClippingLayer() || backing->hasAncestorClippingLayers() || backing->scrollContainerLayer() || backing->hasMaskLayer() || backing->viewportClippingOrAnchorLayer() || backing->overflowControlsContainer())
            return false;

        RefPtr graphicsLayer = backing->graphicsLayer();
#if ENABLE(VIDEO)
        if (isHostedVideo && compositedWithOwnBackingStore(layer)) {
            RefPtr videoElement = dynamicDowncast<HTMLVideoElement>(layer.renderer().element());
            if (!videoElement || backing->tiledBacking() || !SpatialPortalController::canHostPromotedChild(layer.renderer()))
                return false;

            auto transform = SpatialPortalController::transformForHostedLayer(layer, promotedChild);
            if (!transform)
                return false;

            FloatSize rootOffset;
            if (&layer == &promotedChild)
                rootOffset = graphicsLayer->offsetFromRenderer() + backing->subpixelOffsetFromRenderer();

            if (graphicsLayer->drawsContent() && layer.hasVisibleBoxDecorationsOrBackground()) {
                FloatRect quadRect { { }, graphicsLayer->size() };
                quadRect.move(rootOffset);
                children.append({
                    .nodeID = videoElement->nodeIdentifier(),
                    .rootNodeID = rootNodeID,
                    .kind = PortalHostedLayerKind::Content,
                    .layer = *graphicsLayer,
                    .quadRectInChildSpace = quadRect,
                    .childOriginInPortal = childOriginInPortal,
                    .childSize = childSize,
                    .transform = *transform,
                });
            }

            FloatRect videoRect { backing->contentsBox() };
            videoRect.move(rootOffset);
            if (!videoRect.isEmpty()) {
                std::optional<MediaPlayerIdentifier> mediaPlayerIdentifier;
                if (RefPtr player = videoElement->player())
                    mediaPlayerIdentifier = player->identifier();
                Markable<LayerHostingContextIdentifier> videoLayerHostingContextID;
                if (auto contextID = videoElement->layerHostingContext().contextID)
                    videoLayerHostingContextID = LayerHostingContextIdentifier(contextID);

                float cornerRadius = 0;
                auto radii = graphicsLayer->contentsClippingRect().radii();
                if (!radii.isZero())
                    cornerRadius = std::max(radii.topLeft().width(), radii.topLeft().height());

                children.append({
                    .nodeID = videoElement->nodeIdentifier(),
                    .rootNodeID = rootNodeID,
                    .kind = PortalHostedLayerKind::Video,
                    .layer = *graphicsLayer,
                    .quadRectInChildSpace = videoRect,
                    .childOriginInPortal = childOriginInPortal,
                    .childSize = childSize,
                    .transform = *transform,
                    .videoMediaPlayerIdentifier = mediaPlayerIdentifier,
                    .videoLayerHostingContextID = videoLayerHostingContextID,
                    .cornerRadius = cornerRadius,
                });
            }

            if (RefPtr foregroundLayer = backing->foregroundLayer(); foregroundLayer && foregroundLayer->drawsContent()) {
                FloatRect foregroundRect { { }, foregroundLayer->size() };
                foregroundRect.move(rootOffset);
                children.append({
                    .nodeID = videoElement->nodeIdentifier(),
                    .rootNodeID = rootNodeID,
                    .kind = PortalHostedLayerKind::Foreground,
                    .layer = *foregroundLayer,
                    .quadRectInChildSpace = foregroundRect,
                    .childOriginInPortal = childOriginInPortal,
                    .childSize = childSize,
                    .transform = *transform,
                });
            }
        } else
#endif
        if (compositedWithOwnBackingStore(layer) && graphicsLayer->drawsContent()) {
            RefPtr element = layer.renderer().element();
            if (!element || backing->tiledBacking() || !SpatialPortalController::canHostPromotedChild(layer.renderer()))
                return false;

            auto transform = SpatialPortalController::transformForHostedLayer(layer, promotedChild);
            if (!transform)
                return false;

            FloatRect quadRect { { }, graphicsLayer->size() };
            if (&layer == &promotedChild)
                quadRect.move(graphicsLayer->offsetFromRenderer() + backing->subpixelOffsetFromRenderer());

            children.append({
                .nodeID = element->nodeIdentifier(),
                .rootNodeID = rootNodeID,
                .kind = PortalHostedLayerKind::Content,
                .layer = *graphicsLayer,
                .quadRectInChildSpace = quadRect,
                .childOriginInPortal = childOriginInPortal,
                .childSize = childSize,
                .transform = *transform,
            });
        }
    }

    if (!layer.hasCompositingDescendant())
        return true;

    if (layer.renderer().hasNonVisibleOverflow() || !SpatialPortalController::canHostPromotedChild(layer.renderer()))
        return false;

    layer.updateLayerListsIfNeeded();
    if (layer.isStackingContext()) {
        for (CheckedPtr child : layer.negativeZOrderLayers()) {
            if (child->isComposited() || child->hasCompositingDescendant())
                return false;
        }
    }

    for (CheckedPtr child : layer.normalFlowLayers()) {
        if (!collectPortalHostedLayers(promotedChild, rootNodeID, *child, childOriginInPortal, childSize, children))
            return false;
    }

    if (layer.isStackingContext()) {
        for (CheckedPtr child : layer.positiveZOrderLayers()) {
            if (!collectPortalHostedLayers(promotedChild, rootNodeID, *child, childOriginInPortal, childSize, children))
                return false;
        }
    }

    return true;
}

static void forEachPromotedChild(const RenderLayer& portal, RenderLayer& layer, NOESCAPE const auto& function)
{
    bool childrenCanBePromoted = layer.preserves3D() && (&layer == &portal || !layer.participatesInPreserve3D());
    for (CheckedPtr child = layer.firstChild(); child; child = child->nextSibling()) {
        bool isPromoted = childrenCanBePromoted && child->participatesInPreserve3D();
        ASSERT(isPromoted == (RenderLayerCompositor::spatialPortalForPromotedChild(*child) == &portal));
        if (isPromoted) {
            function(*child);
            continue;
        }

        if (!RenderLayerCompositor::isSpatialPortal(child->renderer()) && !child->transform())
            forEachPromotedChild(portal, *child, function);
    }
}

static void forEachPromotedChild(RenderLayer& portal, NOESCAPE const auto& function)
{
    if (!RenderLayerCompositor::isSpatialPortal(portal.renderer()))
        return;

    forEachPromotedChild(portal, portal, function);
}

static bool canHostAncestorsOfPromotedChild(const RenderLayer& promotedChild, const RenderLayer& portal)
{
    for (CheckedPtr ancestor = promotedChild.parent(); ancestor && ancestor != &portal; ancestor = ancestor->parent()) {
        if (ancestor->renderer().hasNonVisibleOverflow() || !SpatialPortalController::canHostPromotedChild(ancestor->renderer()))
            return false;
    }
    return true;
}

void RenderLayerBacking::updatePortalPromotedChildren(SpatialPortalController& controller)
{
    CheckedPtr portalBox = dynamicDowncast<RenderBox>(renderer());
    if (!portalBox)
        return;

    FloatSize portalBorderOffset { portalBox->borderLeft().toFloat(), portalBox->borderTop().toFloat() };
    Vector<PortalPromotedChild> children;
    forEachPromotedChild(*m_owningLayer, [&](RenderLayer& childLayer) {
        RefPtr childElement = childLayer.renderer().element();
        if (!childElement || !compositedWithOwnBackingStore(childLayer) || childLayer.paintsIntoProvidedBacking() || !canHostAncestorsOfPromotedChild(childLayer, *m_owningLayer))
            return;

        FloatSize offsetFromPortal { childLayer.offsetFromAncestor(m_owningLayer.get()) };
        Vector<PortalPromotedChild> hostedLayers;
        FloatSize childSize { childLayer.rendererBorderBoxRect().size() };
        if (collectPortalHostedLayers(childLayer, childElement->nodeIdentifier(), childLayer, toFloatPoint(offsetFromPortal - portalBorderOffset), childSize, hostedLayers))
            children.appendVector(WTF::move(hostedLayers));
    });

    bool hadPortalContent = controller.hasPortalContent();
    controller.updatePromotedChildren(WTF::move(children));
    if (hadPortalContent != controller.hasPortalContent())
        configureSpatialPortalLayer(controller);

    controller.hostedPromotedChildrenDidChange();
}

void RenderLayerBacking::updateIsHostedInSpatialPortalScene()
{
    bool isHosted = !!hostingSpatialPortalController();
    if (m_graphicsLayer->isHostedInSpatialPortalScene() == isHosted)
        return;

    m_owningLayer->clearClipRectsIncludingDescendants(RootRelativeClipRects);
    m_graphicsLayer->setIsHostedInSpatialPortalScene(isHosted);
}

static SpatialPortalController* spatialPortalControllerForPortalLayer(const RenderLayer& portalLayer)
{
    RefPtr portalElement = portalLayer.renderer().element();
    return portalElement ? portalElement->spatialPortalController() : nullptr;
}

SpatialPortalController* RenderLayerBacking::promotedChildPortalController() const
{
    CheckedPtr promotedChild = RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer);
    if (!promotedChild)
        return nullptr;

    CheckedPtr portalLayer = RenderLayerCompositor::spatialPortalForPromotedChild(*promotedChild);
    return portalLayer ? spatialPortalControllerForPortalLayer(*portalLayer) : nullptr;
}

SpatialPortalController* RenderLayerBacking::hostingSpatialPortalController() const
{
    CheckedPtr portalLayer = RenderLayerCompositor::spatialPortalForPromotedChild(*m_owningLayer);
    if (!portalLayer)
        return nullptr;

    auto* controller = spatialPortalControllerForPortalLayer(*portalLayer);
    RefPtr element = renderer().element();
    if (!element || !controller || !controller->hostsPromotedChild(element->nodeIdentifier()))
        return nullptr;

    return controller;
}
#endif

// FIXME: Avoid repaints when clip path changes.
void RenderLayerBacking::updateMaskingLayerGeometry()
{
    Ref maskLayer = *m_maskLayer;
    maskLayer->setSize(m_graphicsLayer->size());
    maskLayer->setPosition(FloatPoint());
    maskLayer->setOffsetFromRenderer(m_graphicsLayer->offsetFromRenderer());
    
    if (!maskLayer->drawsContent()) {
        CheckedRef renderer = this->renderer();
        if (renderer->hasClipPath()) {
            ASSERT(!WTF::holdsAlternative<Style::ReferencePath>(renderer->style().clipPath()));

            // FIXME: Use correct reference box for inlines: https://bugs.webkit.org/show_bug.cgi?id=129047, https://github.com/w3c/csswg-drafts/issues/6383
            CheckedRef owningLayer = *m_owningLayer;
            LayoutRect boundingBox = owningLayer->boundingBox(owningLayer.ptr());
            LayoutRect referenceBoxForClippedInline = LayoutRect(snapRectToDevicePixelsIfNeeded(boundingBox, renderer));
            auto [clipPath, windRule] = Paint::ClipPathScope::computeClipPath(renderer, -m_subpixelOffsetFromRenderer, referenceBoxForClippedInline);

            FloatSize pathOffset = maskLayer->offsetFromRenderer();
            if (!pathOffset.isZero())
                clipPath.translate(-pathOffset);
            
            maskLayer->setShapeLayerPath(clipPath);
            maskLayer->setShapeLayerWindRule(windRule);
        }
    }
}

void RenderLayerBacking::updateDirectlyCompositedBoxDecorations(PaintedContentsInfo& contentsInfo, bool& didUpdateContentsRect)
{
    if (!m_owningLayer->hasVisibleContent())
        return;

    // The order of operations here matters, since the last valid type of contents needs
    // to also update the contentsRect.
    updateDirectlyCompositedBackgroundColor(contentsInfo, didUpdateContentsRect);
    updateDirectlyCompositedBackgroundImage(contentsInfo, didUpdateContentsRect);
}

GraphicsLayer* RenderLayerBacking::layerForContents() const
{
    if (!RenderLayerCompositor::isCompositedPlugin(protect(renderer())))
        return nullptr;

    RefPtr pluginViewBase = dynamicDowncast<PluginViewBase>(downcast<RenderEmbeddedObject>(renderer()).widget());
    if (!pluginViewBase)
        return nullptr;

    if (pluginViewBase->layerHostingStrategy() != PluginLayerHostingStrategy::GraphicsLayer)
        return nullptr;

    return pluginViewBase->graphicsLayer();
}

void RenderLayerBacking::updateInternalHierarchy()
{
    // m_foregroundLayer has to be inserted in the correct order with child layers,
    // so it's not inserted here.
    RefPtr<GraphicsLayer> lastClippingLayer;
    if (m_ancestorClippingStack) {
        connectClippingStackLayers(*m_ancestorClippingStack);
        lastClippingLayer = m_ancestorClippingStack->lastLayer();
    }

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    constexpr size_t maxOrderedLayers = 8;
#else
    constexpr size_t maxOrderedLayers = 6;
#endif
    Vector<GraphicsLayer*, maxOrderedLayers> orderedLayers;

    if (lastClippingLayer)
        orderedLayers.append(lastClippingLayer);

    if (m_viewportClippingLayer)
        orderedLayers.append(m_viewportClippingLayer.get());

    if (m_viewportAnchorLayer)
        orderedLayers.append(m_viewportAnchorLayer.get());

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    // Insert the system-preview wrapper above the contents containment so the badge layer (added
    // as a sibling below) composites in front of the model's separated portal subtree.
    if (m_systemPreviewWrapperLayer)
        orderedLayers.append(m_systemPreviewWrapperLayer.get());
#endif

    if (RefPtr contentsContainmentLayer = m_contentsContainmentLayer) {
        contentsContainmentLayer->removeAllChildren();

        if (m_backgroundLayer)
            contentsContainmentLayer->addChild(*m_backgroundLayer);

        // The loop below will add a second child to the m_contentsContainmentLayer.
        orderedLayers.append(m_contentsContainmentLayer.get());
    }

    orderedLayers.append(m_graphicsLayer.get());

    // The transform flattening layer is outside the clipping stack, so we need
    // to make sure we add the first layer in the clipping stack as its child.
    if (RefPtr transformFlatteningLayer = m_transformFlatteningLayer) {
        if (lastClippingLayer)
            transformFlatteningLayer->addChild(*m_ancestorClippingStack->firstLayer());
        else
            transformFlatteningLayer->addChild(*orderedLayers[0]);
    }

    if (m_childContainmentLayer)
        orderedLayers.append(m_childContainmentLayer.get());

    if (m_scrollContainerLayer)
        orderedLayers.append(m_scrollContainerLayer.get());

    RefPtr<GraphicsLayer> previousLayer;
    for (RefPtr layer : orderedLayers) {
        if (previousLayer)
            previousLayer->addChild(*layer);

        previousLayer = layer;
    }

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    // Add the badge as the topmost child of the wrapper, after the loop has already parented
    // m_contentsContainmentLayer (or m_graphicsLayer) under the wrapper. The badge therefore
    // composites in front of the model subtree.
    if (m_systemPreviewWrapperLayer && m_systemPreviewBadgeLayer)
        m_systemPreviewWrapperLayer->addChild(*m_systemPreviewBadgeLayer);
#endif

    // The clip for child layers does not include space for overflow controls, so they exist as
    // siblings of the clipping layer if we have one. Normal children of this layer are set as
    // children of the clipping layer.
    if (RefPtr overflowControlsContainer = m_overflowControlsContainer) {
        if (m_layerForHorizontalScrollbar)
            overflowControlsContainer->addChild(*m_layerForHorizontalScrollbar);

        if (m_layerForVerticalScrollbar)
            overflowControlsContainer->addChild(*m_layerForVerticalScrollbar);

        if (m_layerForScrollCorner)
            overflowControlsContainer->addChild(*m_layerForScrollCorner);

        // m_overflowControlsContainer may get reparented later.
        protect(m_graphicsLayer)->addChild(*overflowControlsContainer);
    }
}

void RenderLayerBacking::updateContentsRects()
{
    CheckedRef renderer = this->renderer();
    Ref graphicsLayer = *m_graphicsLayer;
#if ENABLE(VIDEO)
    if (CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(renderer); renderVideo && !renderVideo->style().objectViewBox().isNone()) {
        auto croppedContentsRect = renderVideo->croppedVideoBoxForCompositing();
        croppedContentsRect.move(contentOffsetInCompositingLayer());
        graphicsLayer->setContentsRect(snapRectToDevicePixelsIfNeeded(croppedContentsRect, renderer));

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
        if (RenderLayerCompositor::isSeparated(renderer)) {
            auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderVideo->usedStyle(), renderVideo->borderBoxRect());
            auto contentsClippingRect = contentsClippingRectForCornerShape(borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor()), renderVideo->style());
            contentsClippingRect.move(contentOffsetInCompositingLayer());
            graphicsLayer->setContentsClippingRect(contentsClippingRect);
            setContentsClipShapePath(graphicsLayer, renderVideo->style(), borderShape, pixelSnappingScaleFactor(), contentOffsetInCompositingLayer());
            return;
        }
#endif

        FloatRoundedRect contentsClippingRect;
        if (renderVideo->isBypassingObjectViewBoxForPictureInPicture()) {
            // Nothing to crop to: the contents rect above is already the full, uncropped
            // natural-size rect. Clamping to the (small, pre-transition) border box below,
            // as the cropping case does, would clip this PiP-sized layer down to the inline
            // box size, showing only its top-left corner.
            contentsClippingRect = FloatRoundedRect(graphicsLayer->contentsRect());
        } else {
            CheckedRef style = renderVideo->style();
            auto borderShape = renderVideo->borderShapeForContentClipping(renderVideo->borderBoxRect());
            contentsClippingRect = contentsClippingRectForCornerShape(borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor()), style);
            // Intersect with the (small) destination rect so the oversized contents layer is clipped to what's actually visible.
            contentsClippingRect = FloatRoundedRect(intersection(contentsClippingRect.rect(), FloatRect(renderVideo->videoBox())), contentsClippingRect.radii());
            contentsClippingRect.move(contentOffsetInCompositingLayer());
            setContentsClipShapePath(graphicsLayer, style, borderShape, pixelSnappingScaleFactor(), contentOffsetInCompositingLayer());
        }
        graphicsLayer->setContentsClippingRect(contentsClippingRect);
        return;
    }
#endif

    graphicsLayer->setContentsRect(snapRectToDevicePixelsIfNeeded(contentsBox(), renderer));

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS) || ENABLE(SPATIAL_PORTAL)
    bool needsContentsClippingRectUpdate = false;
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    if (RenderLayerCompositor::isSeparated(renderer))
        needsContentsClippingRectUpdate = true;
#endif
#if ENABLE(SPATIAL_PORTAL)
    if (RenderLayerCompositor::isSpatialPortal(renderer))
        needsContentsClippingRectUpdate = true;
#endif

    if (needsContentsClippingRectUpdate) {
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer)) {
            auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(renderBox->usedStyle(), renderBox->borderBoxRect());
            auto contentsClippingRect = contentsClippingRectForCornerShape(borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor()), renderBox->style());
            contentsClippingRect.move(contentOffsetInCompositingLayer());
            graphicsLayer->setContentsClippingRect(contentsClippingRect);
            setContentsClipShapePath(graphicsLayer, renderBox->style(), borderShape, pixelSnappingScaleFactor(), contentOffsetInCompositingLayer());
            return;
        }
    }
#endif

    if (CheckedPtr renderReplaced = dynamicDowncast<RenderReplaced>(renderer)) {
        if (renderer->isRenderViewTransitionCapture() && !renderer->hasNonVisibleOverflow())
            graphicsLayer->setContentsClippingRect(FloatRoundedRect(graphicsLayer->contentsRect()));
        else {
            // FIXME: Support visible overflow for replaced content.
            CheckedRef style = renderReplaced->style();
            auto borderShape = renderReplaced->borderShapeForContentClipping(renderReplaced->borderBoxRect());
            auto contentsClippingRect = contentsClippingRectForCornerShape(borderShape.deprecatedPixelSnappedInnerRoundedRect(pixelSnappingScaleFactor()), style);
            contentsClippingRect.move(contentOffsetInCompositingLayer());
            graphicsLayer->setContentsClippingRect(contentsClippingRect);
            setContentsClipShapePath(graphicsLayer, style, borderShape, pixelSnappingScaleFactor(), contentOffsetInCompositingLayer());
        }
    }
}

void RenderLayerBacking::resetContentsRect()
{
    updateContentsRects();
    Ref graphicsLayer = *m_graphicsLayer;
    graphicsLayer->setContentsTileSize(IntSize());
    graphicsLayer->setContentsTilePhase(IntSize());
}

void RenderLayerBacking::updateDrawsContent()
{
    PaintedContentsInfo contentsInfo(*this);
    updateDrawsContent(contentsInfo);
}

void RenderLayerBacking::updateDrawsContent(PaintedContentsInfo& contentsInfo)
{
    Ref graphicsLayer = *m_graphicsLayer;
    if (m_scrollContainerLayer) {
        // We don't have to consider overflow controls, because we know that the scrollbars are drawn elsewhere.
        // m_graphicsLayer only needs backing store if the non-scrolling parts (background, outlines, borders, shadows etc) need to paint.
        // m_scrollContainerLayer never has backing store.
        // m_scrolledContentsLayer only needs backing store if the scrolled contents need to paint.
        bool hasNonScrollingPaintedContent = m_owningLayer->hasVisibleContent() && (protect(*m_owningLayer)->hasVisibleBoxDecorationsOrBackground() || renderer().style().backdropFilter().hasReferenceFilter());
        graphicsLayer->setDrawsContent(hasNonScrollingPaintedContent);

        bool hasScrollingPaintedContent = hasBackingSharingLayers() || (m_owningLayer->hasVisibleContent() && (protect(renderer())->hasBackground() || contentsInfo.paintsContent()));
        protect(m_scrolledContentsLayer)->setDrawsContent(hasScrollingPaintedContent);
        return;
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (protect(renderer().document())->drawsHDRContent())
        contentsInfo.setDetectsHDRContent();
#endif

    bool hasPaintedContent = containsPaintedContent(contentsInfo);

    // FIXME: we could refine this to only allocate backing for one of these layers if possible.
    graphicsLayer->setDrawsContent(hasPaintedContent);
    if (RefPtr foregroundLayer = m_foregroundLayer)
        foregroundLayer->setDrawsContent(hasPaintedContent);

    if (!m_svgPaintOrderSegments.isEmpty())
        updateSVGSegmentLayersDrawsContent(hasPaintedContent);

    if (RefPtr backgroundLayer = m_backgroundLayer)
        backgroundLayer->setDrawsContent(m_backgroundLayerPaintsFixedRootBackground ? hasPaintedContent : contentsInfo.paintsBoxDecorations());

#if HAVE(SUPPORT_HDR_DISPLAY)
    graphicsLayer->setDrawsHDRContent(contentsInfo.paintsHDRContent() || contentsInfo.rendererHasHDRContent());
    if (contentsInfo.paintsHDRContent() || contentsInfo.rendererHasHDRContent()) {
        LOG_WITH_STREAM(HDR, stream << "RenderLayerBacking " << *this << " updateDrawContent headroom " << m_owningLayer->page().displayEDRHeadroom());
        graphicsLayer->setNeedsDisplayIfEDRHeadroomExceeds(m_owningLayer->page().displayEDRHeadroom());
        graphicsLayer->setTonemappingEnabled(m_owningLayer->page().hdrLayersRequireTonemapping());
    } else
        graphicsLayer->setTonemappingEnabled(false);
#endif
}

#if ENABLE(ASYNC_SCROLLING)
bool RenderLayerBacking::maintainsEventRegion() const
{
    RefPtr scrollingCoordinator = protect(m_owningLayer->page())->scrollingCoordinator();
    if (!scrollingCoordinator)
        return false;

    if (paintsIntoCompositedAncestor())
        return false;

    if (renderer().view().needsEventRegionUpdateForNonCompositedFrame())
        return true;

#if ENABLE(TOUCH_ACTION_REGIONS)
    if (renderer().document().mayHaveElementsWithNonAutoTouchAction())
        return true;
#endif
#if ENABLE(EDITABLE_REGION)
    LOG_WITH_STREAM(EventRegions, stream << "RenderLayerBacking: " << this << " maintainsEventRegion - mayHaveEditableElements: " << renderer().document().mayHaveEditableElements() << " shouldBuildEditableRegion: " << renderer().page().shouldBuildEditableRegion());
    if (renderer().document().mayHaveEditableElements() && protect(renderer().page())->shouldBuildEditableRegion())
        return true;
#endif
#if ENABLE(WHEEL_EVENT_REGIONS)
    if (renderer().document().hasWheelEventHandlers() || renderer().document().mayHaveListBoxes())
        return true;
#endif
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (renderer().page().shouldBuildInteractionRegions())
        return true;
#endif
#if ENABLE(TOUCH_EVENT_REGIONS)
    if (renderer().document().shouldUseTouchEventRegions()) {
        if (protect(renderer().document())->hasTouchEventHandlers())
            return true;
        if (renderer().document().needsPointerEventHandlingForPopoverOrDialog())
            return true;
    }
#endif

    if (m_owningLayer->isRenderViewLayer())
        return false;

    Ref settings = renderer().settings();
    if (!settings->asyncFrameScrollingEnabled() && !settings->asyncOverflowScrollingEnabled())
        return false;

    if (!scrollingCoordinator->hasSubscrollers(renderer().view().frame().rootFrame().frameID()))
        return false;

    return true;
}

void RenderLayerBacking::setNeedsEventRegionUpdate(bool needsUpdate)
{
    m_needsEventRegionUpdate = needsUpdate;
}

void RenderLayerBacking::updateEventRegion()
{
    LOG_WITH_STREAM(EventRegions, stream << *m_owningLayer << " " << this << " updateEventRegion (needs update: " << needsEventRegionUpdate() << ", maintainsEventRegion: " << maintainsEventRegion() << ")");

    if (!maintainsEventRegion())
        return;

    if (!needsEventRegionUpdate())
        return;

    TraceScope scope(ComputeEventRegionsStart, ComputeEventRegionsEnd);

    auto visibleToHitTesting = protect(renderer())->visibleToHitTesting();

    auto setEventRegionToLayerBounds = [&](GraphicsLayer* graphicsLayer) {
        if (!graphicsLayer)
            return;

        EventRegion eventRegion;
        auto eventRegionContext = eventRegion.makeContext();
        if (visibleToHitTesting)
            eventRegionContext->unite(FloatRoundedRect(FloatRect({ }, graphicsLayer->size())), protect(renderer()), protect(renderer().style()));

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        eventRegionContext->copyInteractionRegionsToEventRegion(renderer().document().settings().interactionRegionMinimumCornerRadius());
#endif
        graphicsLayer->setEventRegion(WTF::move(eventRegion));
    };

    auto updateEventRegionForLayer = [&](GraphicsLayer& graphicsLayer) {
        NullGraphicsContext nullContext;
        EventRegion eventRegion;
#if ENABLE(EDITABLE_REGION)
        if (protect(renderer().page())->shouldBuildEditableRegion())
            eventRegion.ensureEditableRegion();
#endif
        auto eventRegionContext = eventRegion.makeContext();
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        eventRegionContext->reserveCapacityForInteractionRegions(graphicsLayer.eventRegion().interactionRegions().size());
#endif
        auto layerOffset = graphicsLayer.scrollOffset() - graphicsLayer.offsetFromRenderer();
        auto layerBounds = FloatRoundedRect(FloatRect(-layerOffset, graphicsLayer.size()));

        if (visibleToHitTesting) {
            if (&graphicsLayer == m_scrolledContentsLayer) {
                // Initialize scrolled contents layer with layer-sized event region as it can all used for scrolling.
                // This avoids generating unnecessarily complex event regions. We still need to to do the paint to capture touch-action regions.
                eventRegionContext->unite(layerBounds, protect(renderer()), protect(renderer().style()));
            }
        }

        if (m_owningLayer->isRenderViewLayer() && (&graphicsLayer == m_graphicsLayer || &graphicsLayer == m_foregroundLayer)) {
            // Event handlers on the root cover the entire layer.
            eventRegionContext->unite(layerBounds, protect(renderer()), protect(renderer().style()));
        }

        auto dirtyRect = enclosingIntRect(FloatRect(FloatPoint(graphicsLayer.offsetFromRenderer()), graphicsLayer.size()));
        paintIntoLayer(&graphicsLayer, nullContext, dirtyRect, { }, eventRegionContext.ptr());

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        eventRegionContext->copyInteractionRegionsToEventRegion(renderer().document().settings().interactionRegionMinimumCornerRadius());
#endif
        eventRegion.translate(toIntSize(roundedIntPoint(layerOffset)));
        graphicsLayer.setEventRegion(WTF::move(eventRegion));
    };

    updateEventRegionForLayer(Ref { *m_graphicsLayer });

    setEventRegionToLayerBounds(protect(m_scrollContainerLayer).get());
    setEventRegionToLayerBounds(protect(m_layerForHorizontalScrollbar).get());
    setEventRegionToLayerBounds(protect(m_layerForVerticalScrollbar).get());
    setEventRegionToLayerBounds(protect(m_layerForScrollCorner).get());

    if (m_scrolledContentsLayer)
        updateEventRegionForLayer(Ref { *m_scrolledContentsLayer });

    if (m_foregroundLayer)
        updateEventRegionForLayer(Ref { *m_foregroundLayer });

    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        updateEventRegionForLayer(segmentLayer);
    });

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS) && ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    // Give the system-preview badge its own interaction region so gaze hover lights it up
    // the way it would for the (anchor-wrapped) model itself, AND make it click-through
    // outside the actual badge rect so users can still click the model area for AR launch.
    if (m_systemPreviewBadgeLayer) {
        FloatRect layerBounds({ }, m_systemPreviewBadgeLayer->size());
        // Match ARKitBadgeSystemImage::draw: top-right corner with size 35+8 (small) or 70+20 (large).
        using BadgeMetrics = ARKitBadgeSystemImage::BadgeMetrics;
        bool useSmallBadge = layerBounds.width() < BadgeMetrics::minimumSizeForLarge || layerBounds.height() < BadgeMetrics::minimumSizeForLarge;
        int badgeOffset = useSmallBadge ? BadgeMetrics::smallOffset : BadgeMetrics::largeOffset;
        int badgeDimension = useSmallBadge ? BadgeMetrics::smallDimension : BadgeMetrics::largeDimension;
        FloatRect badgeRect(layerBounds.width() - badgeDimension - badgeOffset, badgeOffset, badgeDimension, badgeDimension);

        EventRegion eventRegion;
        auto eventRegionContext = eventRegion.makeContext();
        if (visibleToHitTesting)
            eventRegionContext->unite(FloatRoundedRect(badgeRect, CornerRadii(badgeDimension / 2.0f)), renderer(), renderer().style());
        eventRegionContext->uniteInteractionRegions(renderer(), badgeRect, { }, std::nullopt);
        eventRegionContext->copyInteractionRegionsToEventRegion(renderer().document().settings().interactionRegionMinimumCornerRadius());
        m_systemPreviewBadgeLayer->setEventRegion(WTF::move(eventRegion));
    }
#endif

#if ENABLE(SPATIAL_PORTAL) && ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    // A portal scene draws the layers of promoted children, and so their interaction regions too.
    if (CheckedPtr controller = promotedChildPortalController())
        controller->promotedChildEventRegionDidChange();
#endif

    setNeedsEventRegionUpdate(false);
}
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
void RenderLayerBacking::clearInteractionRegions()
{
    auto clearInteractionRegionsForLayer = [&](GraphicsLayer& graphicsLayer) {
        if (graphicsLayer.eventRegion().interactionRegions().isEmpty())
            return;

        EventRegion eventRegion = graphicsLayer.eventRegion();
        eventRegion.clearInteractionRegions();
        graphicsLayer.setEventRegion(WTF::move(eventRegion));
    };

    clearInteractionRegionsForLayer(*m_graphicsLayer);

    if (m_scrolledContentsLayer)
        clearInteractionRegionsForLayer(*m_scrolledContentsLayer);

    if (m_foregroundLayer)
        clearInteractionRegionsForLayer(*m_foregroundLayer);

    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        clearInteractionRegionsForLayer(segmentLayer);
    });

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    if (m_systemPreviewBadgeLayer)
        clearInteractionRegionsForLayer(*m_systemPreviewBadgeLayer);
#endif
}
#endif

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
void RenderLayerBacking::updateSeparatedProperties()
{
    bool isSeparated = RenderLayerCompositor::isSeparated(renderer());
    m_graphicsLayer->setIsSeparated(isSeparated);

    const auto& renderImage = dynamicDowncast<RenderImage>(renderer());
    if (!renderImage)
        return;

    bool isSeparatedImage = [&] {
        if (!isSeparated)
            return false;
        if (!renderImage->cachedImage() || renderImage->cachedImage()->errorOccurred())
            return false;
        RefPtr bitmapImage = dynamicDowncast<BitmapImage>(renderImage->cachedImage()->image());
        if (!bitmapImage)
            return false;
        if (bitmapImage.get() == &BitmapImage::nullImage())
            return false;
        return !bitmapImage->isAnimated() && bitmapImage->nativeImage();
    }();

    m_graphicsLayer->setIsSeparatedImage(isSeparatedImage);
}
#endif

bool RenderLayerBacking::updateAncestorClippingStack(Vector<CompositedClipData>&& clippingData)
{
    if (!m_ancestorClippingStack && clippingData.isEmpty())
        return false;

    if (m_ancestorClippingStack && clippingData.isEmpty()) {
        m_ancestorClippingStack->clear(protect(compositor()));
        m_ancestorClippingStack = nullptr;
        
        if (m_overflowControlsHostLayerAncestorClippingStack) {
            m_overflowControlsHostLayerAncestorClippingStack->clear(protect(compositor()));
            m_overflowControlsHostLayerAncestorClippingStack = nullptr;
        }
        return true;
    }
    
    if (!m_ancestorClippingStack) {
        m_ancestorClippingStack = makeUnique<LayerAncestorClippingStack>(WTF::move(clippingData));
        LOG_WITH_STREAM(Compositing, stream << "layer " << m_owningLayer.get() << " ancestorClippingStack " << *m_ancestorClippingStack);
        return true;
    }
    
    if (m_ancestorClippingStack->equalToClipData(clippingData)) {
        LOG_WITH_STREAM(Compositing, stream << "layer " << m_owningLayer.get() << " ancestorClippingStack " << *m_ancestorClippingStack);
        return false;
    }
    
    m_ancestorClippingStack->updateWithClipData(protect(compositor()), Vector { clippingData });
    LOG_WITH_STREAM(Compositing, stream << "layer " << m_owningLayer.get() << " ancestorClippingStack " << *m_ancestorClippingStack);
    if (m_overflowControlsHostLayerAncestorClippingStack)
        m_overflowControlsHostLayerAncestorClippingStack->updateWithClipData(protect(compositor()), WTF::move(clippingData));
    return true;
}

void RenderLayerBacking::ensureOverflowControlsHostLayerAncestorClippingStack(const RenderLayer* compositedAncestor)
{
    auto clippingData = m_ancestorClippingStack->compositedClipData();

    if (m_overflowControlsHostLayerAncestorClippingStack)
        m_overflowControlsHostLayerAncestorClippingStack->updateWithClipData(protect(compositor()), WTF::move(clippingData));
    else
        m_overflowControlsHostLayerAncestorClippingStack = makeUnique<LayerAncestorClippingStack>(WTF::move(clippingData));

    ensureClippingStackLayers(*m_overflowControlsHostLayerAncestorClippingStack);

    LayoutRect parentGraphicsLayerRect = computeParentGraphicsLayerRect(compositedAncestor);
    updateClippingStackLayerGeometry(*m_overflowControlsHostLayerAncestorClippingStack, compositedAncestor, parentGraphicsLayerRect);

    connectClippingStackLayers(*m_overflowControlsHostLayerAncestorClippingStack);
}

static const RenderBox* boxNeedingShapeMaskForClip(const CompositedClipData& clipData)
{
    // Rectangular clip entries are an intersection of ancestor clips, and their clippingLayer is the layer being clipped, not the clipper.
    if (!clipData.clipRect.hasNonZeroRadii() && !clipData.clipsToBorderShape)
        return nullptr;

    CheckedPtr clippingLayer = clipData.clippingLayer.get();
    if (!clippingLayer)
        return nullptr;

    auto* box = dynamicDowncast<RenderBox>(clippingLayer->renderer());
    if (!box || (!box->style().border().hasCornerShapeOutsideRoundedRect() && !box->style().hasBorderShape()))
        return nullptr;
    return box;
}

void RenderLayerBacking::ensureClippingStackLayers(LayerAncestorClippingStack& clippingStack)
{
    for (auto& entry : clippingStack.stack()) {
        if (!entry.clippingLayer) {
            Ref clippingLayer = createGraphicsLayer(entry.clipData.isOverflowScroll ? "clip for scroller"_s : "ancestor clipping"_s);
            clippingLayer->setMasksToBounds(true);
            clippingLayer->setPaintingPhase({ });
            entry.clippingLayer = WTF::move(clippingLayer);
        }

        if (boxNeedingShapeMaskForClip(entry.clipData)) {
            if (!entry.shapeMaskLayer) {
                entry.shapeMaskLayer = createGraphicsLayer("ancestor clip shape mask"_s, GraphicsLayer::Type::Shape);
                protect(entry.clippingLayer)->setMaskLayer(entry.shapeMaskLayer.copyRef());
            }
        } else if (entry.shapeMaskLayer) {
            protect(entry.clippingLayer)->setMaskLayer(nullptr);
            GraphicsLayer::unparentAndClear(entry.shapeMaskLayer);
        }

        if (entry.clipData.isOverflowScroll) {
            if (!entry.scrollingLayer)
                entry.scrollingLayer = createGraphicsLayer("scrolling proxy"_s);
        } else if (entry.scrollingLayer)
            GraphicsLayer::unparentAndClear(entry.scrollingLayer);
    }
}

void RenderLayerBacking::removeClippingStackLayers(LayerAncestorClippingStack& clippingStack)
{
    for (auto& entry : clippingStack.stack()) {
        if (entry.clippingLayer && entry.shapeMaskLayer)
            protect(entry.clippingLayer)->setMaskLayer(nullptr);
        GraphicsLayer::unparentAndClear(entry.shapeMaskLayer);
        GraphicsLayer::unparentAndClear(entry.clippingLayer);
        GraphicsLayer::unparentAndClear(entry.scrollingLayer);
    }
}

void RenderLayerBacking::connectClippingStackLayers(LayerAncestorClippingStack& clippingStack)
{
    auto connectEntryLayers = [](LayerAncestorClippingStack::ClippingStackEntry& entry) {
        if (entry.scrollingLayer)
            protect(entry.clippingLayer)->setChildren({ Ref { *entry.scrollingLayer } });
    };

    auto& clippingEntryStack = clippingStack.stack();
    for (unsigned i = 0; i < clippingEntryStack.size() - 1; ++i) {
        auto& entry = clippingEntryStack.at(i);
        connectEntryLayers(entry);

        RefPtr entryParentForSublayers = entry.parentForSublayers();
        RefPtr childLayer = clippingEntryStack.at(i + 1).childForSuperlayers();
        entryParentForSublayers->setChildren({ Ref { *childLayer } });
    }

    connectEntryLayers(clippingEntryStack.last());
    protect(clippingEntryStack.last().parentForSublayers())->removeAllChildren();
}

void RenderLayerBacking::updateClippingStackLayerGeometry(LayerAncestorClippingStack& clippingStack, const RenderLayer* compositedAncestor, LayoutRect& parentGraphicsLayerRect)
{
    // All clipRects in the stack are computed relative to m_owningLayer, so convert them back to compositedAncestor.
    auto offsetFromCompositedAncestor = toLayoutSize(protect(*m_owningLayer)->convertToLayerCoords(compositedAncestor, { }, RenderLayer::AdjustForColumns));
    LayoutRect lastClipLayerRect = parentGraphicsLayerRect;

    auto pixelSnappingScaleFactor = this->pixelSnappingScaleFactor();
    for (auto& entry : clippingStack.stack()) {
        auto roundedClipRect = entry.clipData.clipRect;
        auto clipRect = roundedClipRect.rect();
        LayoutSize clippingOffset = computeOffsetFromAncestorGraphicsLayer(compositedAncestor, clipRect.location() + offsetFromCompositedAncestor, pixelSnappingScaleFactor);
        LayoutRect snappedClippingLayerRect = snappedGraphicsLayer(clippingOffset, clipRect.size(), renderer()).m_snappedRect;
        
        auto clippingLayerPosition = toLayoutPoint(snappedClippingLayerRect.location() - lastClipLayerRect.location());
        Ref clippingGraphicsLayer = *entry.clippingLayer;
        clippingGraphicsLayer->setPosition(clippingLayerPosition);
        clippingGraphicsLayer->setSize(snappedClippingLayerRect.size());

        clipRect.setLocation({ });
        roundedClipRect.setRect(clipRect);

        if (CheckedPtr box = boxNeedingShapeMaskForClip(entry.clipData); box && entry.shapeMaskLayer) {
            clippingGraphicsLayer->setContentsClippingRect(contentsClippingRectForCornerShape(FloatRoundedRect(roundedClipRect), protect(box->style())));

            auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(box->usedStyle(), box->borderBoxRect());
            auto shapePath = borderShape.pathForInnerShape(pixelSnappingScaleFactor);
            // Not overflowClipRect(): it is infinite in the unclipped axis of a single-axis clip.
            auto clipOffsetInBox = protect(*m_owningLayer)->convertToLayerCoords(protect(entry.clipData.clippingLayer.get()), entry.clipData.clipRect.rect().location(), RenderLayer::AdjustForColumns);
            shapePath.translate(FloatSize { -clipOffsetInBox.x().toFloat(), -clipOffsetInBox.y().toFloat() });

            Ref shapeMaskLayer = *entry.shapeMaskLayer;
            shapeMaskLayer->setSize(snappedClippingLayerRect.size());
            shapeMaskLayer->setPosition(FloatPoint());
            shapeMaskLayer->setShapeLayerPath(shapePath);
            shapeMaskLayer->setShapeLayerWindRule(WindRule::NonZero);
        } else if (CheckedPtr clippingLayer = entry.clipData.clippingLayer.get(); clippingLayer && clippingLayer->renderer().style().border().hasNonRoundCornerShape()) {
            clippingGraphicsLayer->setContentsClippingRect(contentsClippingRectForCornerShape(FloatRoundedRect(roundedClipRect), protect(clippingLayer->renderer().style())));
        } else
            clippingGraphicsLayer->setContentsClippingRect(FloatRoundedRect(roundedClipRect));
        clippingGraphicsLayer->setContentsRectClipsDescendants(true);

        lastClipLayerRect = snappedClippingLayerRect;

        if (entry.clipData.isOverflowScroll) {
            ScrollOffset scrollOffset;
            if (CheckedPtr scrollableArea = entry.clipData.clippingLayer ? entry.clipData.clippingLayer->scrollableArea() : nullptr)
                scrollOffset = scrollableArea->scrollOffset();

            // scrollingLayer size and position are always 0,0.
            protect(entry.scrollingLayer)->setBoundsOrigin(scrollOffset);
            lastClipLayerRect.moveBy(-scrollOffset);
        }
    }

    parentGraphicsLayerRect = lastClipLayerRect;
}

// Return true if the layer changed.
bool RenderLayerBacking::updateAncestorClipping(bool needsAncestorClip, const RenderLayer* compositingAncestor)
{
    bool layersChanged = false;

    if (needsAncestorClip) {
        if (protect(compositor())->updateAncestorClippingStack(protect(*m_owningLayer), compositingAncestor)) {
            if (m_ancestorClippingStack)
                ensureClippingStackLayers(*m_ancestorClippingStack);

            layersChanged = true;
        }
    } else if (m_ancestorClippingStack) {
        m_ancestorClippingStack->clear(protect(compositor()));
        m_ancestorClippingStack = nullptr;
        
        if (m_overflowControlsHostLayerAncestorClippingStack) {
            m_overflowControlsHostLayerAncestorClippingStack->clear(protect(compositor()));
            m_overflowControlsHostLayerAncestorClippingStack = nullptr;
        }
        
        layersChanged = true;
    }
    
    return layersChanged;
}

// Return true if the layer changed.
bool RenderLayerBacking::updateDescendantClippingLayer(bool needsDescendantClip)
{
    bool layersChanged = false;

    if (needsDescendantClip) {
        if (!m_childContainmentLayer && !m_isFrameLayerWithTiledBacking) {
            m_childContainmentLayer = createGraphicsLayer("child clipping"_s);
            Ref childContainmentLayer = *m_childContainmentLayer;
            childContainmentLayer->setMasksToBounds(true);
            childContainmentLayer->setContentsRectClipsDescendants(true);
            layersChanged = true;
        }
    } else if (hasClippingLayer()) {
        willDestroyLayer(protect(m_childContainmentLayer).get());
        GraphicsLayer::unparentAndClear(m_childContainmentLayer);
        layersChanged = true;
    }
    
    return layersChanged;
}

bool RenderLayerBacking::needsRepaintOnCompositedScroll() const
{
    if (!hasScrollingLayer())
        return false;

    if (Style::hasImageWithAttachment(renderer().style().backgroundLayers(), FillAttachment::LocalBackground))
        return true;

    if (RefPtr scrollingCoordinator = protect(m_owningLayer->page())->scrollingCoordinator())
        return scrollingCoordinator->hasSynchronousScrollingReasons(m_scrollingNodeID);

    return false;
}

void RenderLayerBacking::setBackgroundLayerPaintsFixedRootBackground(bool backgroundLayerPaintsFixedRootBackground)
{
    if (backgroundLayerPaintsFixedRootBackground == m_backgroundLayerPaintsFixedRootBackground)
        return;

    m_backgroundLayerPaintsFixedRootBackground = backgroundLayerPaintsFixedRootBackground;

    if (m_backgroundLayerPaintsFixedRootBackground) {
        ASSERT(m_isFrameLayerWithTiledBacking);
        CheckedRef view = renderer().view();
        protect(view->frameView())->removeSlowRepaintObject(*view->rendererForRootBackground());
    }
}

void RenderLayerBacking::setRequiresBackgroundLayer(bool requiresBackgroundLayer)
{
    if (requiresBackgroundLayer == m_requiresBackgroundLayer)
        return;

    m_requiresBackgroundLayer = requiresBackgroundLayer;
    m_owningLayer->setNeedsCompositingConfigurationUpdate();
}

bool RenderLayerBacking::requiresLayerForScrollbar(Scrollbar* scrollbar) const
{
    return scrollbar && (scrollbar->isOverlayScrollbar()
#if !PLATFORM(IOS_FAMILY) // FIXME: This should be an #if ENABLE(): webkit.org/b/210460
        || renderer().settings().asyncOverflowScrollingEnabled()
#endif
        );
}

bool RenderLayerBacking::requiresHorizontalScrollbarLayer() const
{
    if (CheckedPtr scrollableArea = m_owningLayer->scrollableArea())
        return requiresLayerForScrollbar(protect(scrollableArea->horizontalScrollbar()));
    return false;
}

bool RenderLayerBacking::requiresVerticalScrollbarLayer() const
{
    if (CheckedPtr scrollableArea = m_owningLayer->scrollableArea())
        return requiresLayerForScrollbar(protect(scrollableArea->verticalScrollbar()));
    return false;
}

bool RenderLayerBacking::requiresScrollCornerLayer() const
{
    if (!is<RenderBox>(m_owningLayer->renderer()))
        return false;

    CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
    if (!scrollableArea)
        return false;

    auto cornerRect = scrollableArea->overflowControlsRects().scrollCornerOrResizerRect();
    if (cornerRect.isEmpty())
        return false;

    RefPtr verticalScrollbar = scrollableArea->verticalScrollbar();
    RefPtr scrollbar = verticalScrollbar ? verticalScrollbar.get() : scrollableArea->horizontalScrollbar();
    return requiresLayerForScrollbar(scrollbar);
}

void RenderLayerBacking::clearAncestorClippingStack()
{
    auto clearStack = [](std::unique_ptr<LayerAncestorClippingStack>& stack) {
        if (!stack)
            return;

        for (auto& entry : stack->stack()) {
            GraphicsLayer::unparentAndClear(entry.clippingLayer);
            GraphicsLayer::unparentAndClear(entry.scrollingLayer);
        }
        stack = nullptr;
    };

    clearStack(m_ancestorClippingStack);
    clearStack(m_overflowControlsHostLayerAncestorClippingStack);
}

void RenderLayerBacking::clearOverflowControlsLayers()
{
    auto destroyLayer = [&](RefPtr<GraphicsLayer>& layer) {
        if (!layer)
            return;

        willDestroyLayer(layer.get());
        GraphicsLayer::unparentAndClear(layer);
    };

    destroyLayer(m_overflowControlsContainer);
    destroyLayer(m_layerForHorizontalScrollbar);
    destroyLayer(m_layerForVerticalScrollbar);
    destroyLayer(m_layerForScrollCorner);
}

bool RenderLayerBacking::updateOverflowControlsLayers(bool needsHorizontalScrollbarLayer, bool needsVerticalScrollbarLayer, bool needsScrollCornerLayer)
{
    auto createOrDestroyLayer = [&](RefPtr<GraphicsLayer>& layer, bool needLayer, bool drawsContent, ASCIILiteral layerName) {
        if (needLayer == !!layer)
            return false;

        if (needLayer) {
            layer = createGraphicsLayer(layerName);
            if (drawsContent) {
                layer->setAllowsBackingStoreDetaching(false);
                layer->setAllowsTiling(false);
            } else {
                layer->setPaintingPhase({ });
                layer->setDrawsContent(false);
            }
        } else {
            willDestroyLayer(layer.get());
            GraphicsLayer::unparentAndClear(layer);
        }
        return true;
    };

    bool layersChanged = createOrDestroyLayer(m_overflowControlsContainer, needsHorizontalScrollbarLayer || needsVerticalScrollbarLayer || needsScrollCornerLayer, false, "overflow controls container"_s);

    bool horizontalScrollbarLayerChanged = createOrDestroyLayer(m_layerForHorizontalScrollbar, needsHorizontalScrollbarLayer, true, "horizontal scrollbar"_s);
    layersChanged |= horizontalScrollbarLayerChanged;

    bool verticalScrollbarLayerChanged = createOrDestroyLayer(m_layerForVerticalScrollbar, needsVerticalScrollbarLayer, true, "vertical scrollbar"_s);
    layersChanged |= verticalScrollbarLayerChanged;

    layersChanged |= createOrDestroyLayer(m_layerForScrollCorner, needsScrollCornerLayer, true, "scroll corner"_s);

    if (RefPtr scrollingCoordinator = protect(m_owningLayer->page())->scrollingCoordinator()) {
        if (CheckedPtr scrollableArea = m_owningLayer->scrollableArea()) {
            if (horizontalScrollbarLayerChanged)
                scrollingCoordinator->scrollableAreaScrollbarLayerDidChange(*scrollableArea, ScrollbarOrientation::Horizontal);
            if (verticalScrollbarLayerChanged)
                scrollingCoordinator->scrollableAreaScrollbarLayerDidChange(*scrollableArea, ScrollbarOrientation::Vertical);
        }
    }

    return layersChanged;
}

void RenderLayerBacking::positionOverflowControlsLayers()
{
    CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
    if (!scrollableArea || !scrollableArea->hasScrollbars())
        return;
    // FIXME: Should do device-pixel snapping.
    CheckedPtr box = renderBox();
    auto borderBox = snappedIntRect(box->borderBoxRect());

    // m_overflowControlsContainer is positioned using the paddingBoxRectIncludingScrollbar.
    auto paddingBox = snappedIntRect(box->paddingBoxRectIncludingScrollbar());
    auto paddingBoxInset = paddingBox.location() - borderBox.location();

    auto positionScrollbarLayer = [](GraphicsLayer& layer, const IntRect& scrollbarRect, IntSize paddingBoxInset) {
        layer.setPosition(scrollbarRect.location() - paddingBoxInset);
        layer.setSize(scrollbarRect.size());
        if (layer.usesContentsLayer()) {
            IntRect barRect = IntRect(IntPoint(), scrollbarRect.size());
            layer.setContentsRect(barRect);
            layer.setContentsClippingRect(FloatRoundedRect(barRect));
        }
    };

    // These rects are relative to the borderBoxRect.
    auto rects = scrollableArea->overflowControlsRects();
    if (RefPtr layer = layerForHorizontalScrollbar()) {
        positionScrollbarLayer(*layer, rects.horizontalScrollbar, paddingBoxInset);
        layer->setDrawsContent(scrollableArea->horizontalScrollbar() && !layer->usesContentsLayer());
    }

    if (RefPtr layer = layerForVerticalScrollbar()) {
        positionScrollbarLayer(*layer, rects.verticalScrollbar, paddingBoxInset);
        layer->setDrawsContent(scrollableArea->verticalScrollbar() && !layer->usesContentsLayer());
    }

    if (RefPtr layer = layerForScrollCorner()) {
        auto cornerRect = rects.scrollCornerOrResizerRect();
        layer->setPosition(cornerRect.location() - paddingBoxInset);
        layer->setSize(cornerRect.size());
        layer->setDrawsContent(!cornerRect.isEmpty());
    }
}

NODELETE static bool ancestorLayerWillCombineTransform(const RenderLayer* compositingAncestor)
{
    if (!compositingAncestor)
        return false;

    auto& style = compositingAncestor->renderer().style();
    return style.usedTransformStyle3D() == TransformStyle3D::Preserve3D
        || !style.perspective().isNone();
}

bool RenderLayerBacking::updateTransformFlatteningLayer(const RenderLayer* compositingAncestor)
{
    bool needsFlatteningLayer = false;
    // If our parent layer has preserve-3d or perspective, and it's not our DOM parent, then we need a flattening layer to block that from being applied in 3d.
    if (ancestorLayerWillCombineTransform(compositingAncestor) && !protect(*m_owningLayer)->ancestorLayerIsDOMParent(compositingAncestor))
        needsFlatteningLayer = true;

    bool layerChanged = false;
    if (needsFlatteningLayer) {
        if (!m_transformFlatteningLayer) {
            m_transformFlatteningLayer = createGraphicsLayer(makeString(protect(*m_owningLayer)->name(), " (3d flattening)"_s));
            layerChanged = true;
        }
    } else if (m_transformFlatteningLayer) {
        willDestroyLayer(protect(m_transformFlatteningLayer).get());
        GraphicsLayer::unparentAndClear(m_transformFlatteningLayer);
        layerChanged = true;
    }

    return layerChanged;
}

bool RenderLayerBacking::updateViewportConstrainedSublayers(ViewportConstrainedSublayers sublayers)
{
    bool layerChanged = false;

    using enum ViewportConstrainedSublayers;

    bool needsAnchorLayer = false;
    bool needsClippingLayer = false;
    switch (sublayers) {
    case None:
        break;
    case ClippingAndAnchor:
        needsClippingLayer = true;
        [[fallthrough]];
    case Anchor:
        needsAnchorLayer = true;
        break;
    }

    if (needsAnchorLayer) {
        if (!m_viewportAnchorLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (anchor)"_s);
            m_viewportAnchorLayer = createGraphicsLayer(layerName, GraphicsLayer::Type::Structural);
            layerChanged = true;
        }
    } else if (m_viewportAnchorLayer) {
        willDestroyLayer(protect(m_viewportAnchorLayer).get());
        GraphicsLayer::unparentAndClear(m_viewportAnchorLayer);
        layerChanged = true;
    }

    if (needsClippingLayer) {
        if (!m_viewportClippingLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (clipping)"_s);
            m_viewportClippingLayer = createGraphicsLayer(layerName, GraphicsLayer::Type::Normal);
            protect(m_viewportClippingLayer)->setMasksToBounds(true);
            layerChanged = true;
        }
    } else if (m_viewportClippingLayer) {
        willDestroyLayer(protect(m_viewportClippingLayer).get());
        GraphicsLayer::unparentAndClear(m_viewportClippingLayer);
        layerChanged = true;
    }

    return layerChanged;
}

bool RenderLayerBacking::updateForegroundLayer(bool needsForegroundLayer)
{
    bool layerChanged = false;
    if (needsForegroundLayer) {
        if (!m_foregroundLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (foreground)"_s);
            m_foregroundLayer = createGraphicsLayer(layerName);
            protect(m_foregroundLayer)->setDrawsContent(true);
            layerChanged = true;
        }
    } else if (m_foregroundLayer) {
        willDestroyLayer(protect(m_foregroundLayer).get());
        GraphicsLayer::unparentAndClear(m_foregroundLayer);
        layerChanged = true;
    }

    return layerChanged;
}

#if ENABLE(SPATIAL_PORTAL)
bool RenderLayerBacking::updatePortalSelectionLayers(bool needsPortalSelectionLayers)
{
    bool layerChanged = false;
    if (needsPortalSelectionLayers) {
        if (!m_portalSelectionLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (portal selection)"_s);
            m_portalSelectionLayer = createGraphicsLayer(layerName);
            Ref selectionLayer = *m_portalSelectionLayer;
            selectionLayer->setDrawsContent(false);
            selectionLayer->setPaintingPhase({ });
            layerChanged = true;
        }
        if (!m_portalSelectionMaskLayer) {
            auto maskName = makeString(protect(*m_owningLayer)->name(), " (portal selection mask)"_s);
            m_portalSelectionMaskLayer = createGraphicsLayer(maskName);
            Ref maskLayer = *m_portalSelectionMaskLayer;
            maskLayer->setDrawsContent(false);
            maskLayer->setPaintingPhase({ });
            layerChanged = true;
        }
    } else {
        if (m_portalSelectionLayer) {
            m_portalSelectionLayer->setMaskLayer(nullptr);
            willDestroyLayer(protect(m_portalSelectionLayer).get());
            GraphicsLayer::unparentAndClear(m_portalSelectionLayer);
            layerChanged = true;
        }
        if (m_portalSelectionMaskLayer) {
            willDestroyLayer(protect(m_portalSelectionMaskLayer).get());
            GraphicsLayer::clear(m_portalSelectionMaskLayer);
            layerChanged = true;
        }
    }

    return layerChanged;
}
#endif

bool RenderLayerBacking::updateBackgroundLayer(bool needsBackgroundLayer)
{
    bool layerChanged = false;
    if (needsBackgroundLayer) {
        if (!m_backgroundLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (background)"_s);
            m_backgroundLayer = createGraphicsLayer(layerName);
            Ref backgroundLayer = *m_backgroundLayer;
            backgroundLayer->setDrawsContent(true);
            backgroundLayer->setAnchorPoint(FloatPoint3D());
            layerChanged = true;
        }
#if !ENABLE(MODEL_PROCESS)
        if (!m_contentsContainmentLayer) {
            auto layerName = makeString(protect(*m_owningLayer)->name(), " (contents containment)"_s);
            m_contentsContainmentLayer = createGraphicsLayer(layerName);
            protect(m_contentsContainmentLayer)->setAppliesPageScale(true);
            protect(m_graphicsLayer)->setAppliesPageScale(false);
            layerChanged = true;
        }
#endif
    } else {
        if (m_backgroundLayer) {
            willDestroyLayer(protect(m_backgroundLayer).get());
            GraphicsLayer::unparentAndClear(m_backgroundLayer);
            layerChanged = true;
        }
#if !ENABLE(MODEL_PROCESS)
        if (m_contentsContainmentLayer) {
            willDestroyLayer(protect(m_contentsContainmentLayer).get());
            GraphicsLayer::unparentAndClear(m_contentsContainmentLayer);
            layerChanged = true;
            protect(m_graphicsLayer)->setAppliesPageScale(true);
        }
#endif
    }

#if ENABLE(MODEL_PROCESS)
    if (updateContentsContainmentLayer())
        layerChanged = true;
#endif

    return layerChanged;
}

#if ENABLE(MODEL_PROCESS)
bool RenderLayerBacking::updateContentsContainmentLayer()
{
#if USE(SYSTEM_PREVIEW)
    bool needsContainment = m_backgroundLayer || m_systemPreviewBadgeLayer;
#else
    bool needsContainment = m_backgroundLayer;
#endif
    bool layerChanged = false;
    if (needsContainment) {
        if (!m_contentsContainmentLayer) {
            auto layerName = makeString(m_owningLayer->name(), " (contents containment)"_s);
            m_contentsContainmentLayer = createGraphicsLayer(layerName);
            m_contentsContainmentLayer->setAppliesPageScale(true);
            m_graphicsLayer->setAppliesPageScale(false);
            layerChanged = true;
        }
    } else if (m_contentsContainmentLayer) {
        willDestroyLayer(m_contentsContainmentLayer.get());
        GraphicsLayer::unparentAndClear(m_contentsContainmentLayer);
        layerChanged = true;
        m_graphicsLayer->setAppliesPageScale(true);
    }
    return layerChanged;
}
#endif

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
bool RenderLayerBacking::needsSystemPreviewBadgeLayer() const
{
#if PLATFORM(VISION)
    if (!renderer().document().settings().systemPreviewEnabled())
        return false;
    CheckedPtr renderModel = dynamicDowncast<RenderModel>(renderer());
    if (!renderModel)
        return false;
    RefPtr anchor = dynamicDowncast<HTMLAnchorElement>(renderModel->modelElement().parentElement());
    return anchor && anchor->isSystemPreviewLink();
#else
    // On other platforms the inline paint in RenderModel::paintReplaced is sufficient.
    return false;
#endif
}

bool RenderLayerBacking::updateSystemPreviewBadgeLayer(bool needsLayer)
{
    bool layerChanged = false;
    if (needsLayer) {
        if (!m_systemPreviewBadgeLayer) {
            auto layerName = makeString(m_owningLayer->name(), " (system preview badge)"_s);
            m_systemPreviewBadgeLayer = createGraphicsLayer(layerName);
            m_systemPreviewBadgeLayer->setDrawsContent(true);
            m_systemPreviewBadgeLayer->setAnchorPoint({ });
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
            m_systemPreviewBadgeLayer->setIsSeparated(false);
#endif
            layerChanged = true;
        }
        if (!m_systemPreviewWrapperLayer) {
            auto layerName = makeString(m_owningLayer->name(), " (system preview wrapper)"_s);
            m_systemPreviewWrapperLayer = createGraphicsLayer(layerName);
            m_systemPreviewWrapperLayer->setAnchorPoint({ });
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
            m_systemPreviewWrapperLayer->setIsSeparated(false);
#endif
            layerChanged = true;
        }
    } else {
        if (m_systemPreviewBadgeLayer) {
            willDestroyLayer(m_systemPreviewBadgeLayer.get());
            GraphicsLayer::unparentAndClear(m_systemPreviewBadgeLayer);
            layerChanged = true;
        }
        if (m_systemPreviewWrapperLayer) {
            willDestroyLayer(m_systemPreviewWrapperLayer.get());
            GraphicsLayer::unparentAndClear(m_systemPreviewWrapperLayer);
            layerChanged = true;
        }
    }
    return layerChanged;
}

void RenderLayerBacking::updateSystemPreviewBadgeLayerGeometry()
{
    if (!m_systemPreviewBadgeLayer)
        return;
    CheckedPtr renderModel = dynamicDowncast<RenderModel>(renderer());
    if (!renderModel)
        return;

    auto contentRect = renderModel->replacedContentRect();
    auto snapped = snapRectToDevicePixels(contentRect, renderModel->documentState().pixelSnappingScaleFactor);
    m_systemPreviewBadgeLayer->setPosition(snapped.location());
    m_systemPreviewBadgeLayer->setSize(snapped.size());
    m_systemPreviewBadgeLayer->setNeedsDisplay();
}

void RenderLayerBacking::paintSystemPreviewBadgeLayer(GraphicsContext& context, const FloatRect& clip)
{
    if (!m_systemPreviewBadgeLayer)
        return;
    auto rect = FloatRect({ }, m_systemPreviewBadgeLayer->size());
    GraphicsContextStateSaver stateSaver(context);
    context.clip(clip);
    PaintInfo paintInfo(context, LayoutRect(rect), PaintPhase::Foreground, { });
    renderer().theme().paintSystemPreviewBadge(paintInfo, rect);
}
#endif

bool RenderLayerBacking::updateMaskingLayer(bool hasMask, bool hasClipPath)
{
    bool layerChanged = false;
    Ref graphicsLayer = *m_graphicsLayer;
    if (hasMask || hasClipPath) {
        OptionSet<GraphicsLayerPaintingPhase> maskPhases;
        if (hasMask)
            maskPhases = GraphicsLayerPaintingPhase::Mask;

        auto shouldAddClipPathPaintingPhase = [&] {
            if (!hasClipPath)
                return false;

            // If we have a mask, we need to paint the combined clip-path and mask into the mask layer.
            if (hasMask)
                return true;

            if (WTF::holdsAlternative<Style::ReferencePath>(renderer().style().clipPath()))
                return true;

            if (!GraphicsLayer::supportsLayerType(GraphicsLayer::Type::Shape))
                return true;

            return false;
        };
        if (shouldAddClipPathPaintingPhase())
            maskPhases.add(GraphicsLayerPaintingPhase::ClipPath);

        bool paintsContent = !maskPhases.isEmpty();
        GraphicsLayer::Type requiredLayerType = paintsContent ? GraphicsLayer::Type::Normal : GraphicsLayer::Type::Shape;
        if (m_maskLayer && m_maskLayer->type() != requiredLayerType) {
            graphicsLayer->setMaskLayer(nullptr);
            willDestroyLayer(protect(m_maskLayer).get());
            GraphicsLayer::clear(m_maskLayer);
        }

        if (!m_maskLayer) {
            m_maskLayer = createGraphicsLayer("mask"_s, requiredLayerType);
            layerChanged = true;
            graphicsLayer->setMaskLayer(m_maskLayer.copyRef());
            // We need a geometry update to size the new mask layer.
            m_owningLayer->setNeedsCompositingGeometryUpdate();
        }
        Ref maskLayer = *m_maskLayer;
        maskLayer->setDrawsContent(paintsContent);
        maskLayer->setPaintingPhase(maskPhases);
    } else if (m_maskLayer) {
        graphicsLayer->setMaskLayer(nullptr);
        willDestroyLayer(protect(m_maskLayer).get());
        GraphicsLayer::clear(m_maskLayer);
        layerChanged = true;
    }

    return layerChanged;
}

bool RenderLayerBacking::updateScrollingLayers(bool needsScrollingLayers)
{
    if (needsScrollingLayers == !!m_scrollContainerLayer)
        return false;

    if (!m_scrollContainerLayer) {
        // Outer layer which corresponds with the scroll view. This never paints content.
        m_scrollContainerLayer = createGraphicsLayer("scroll container"_s, GraphicsLayer::Type::ScrollContainer);
        Ref scrollContainerLayer = *m_scrollContainerLayer;
        scrollContainerLayer->setPaintingPhase({ });
        scrollContainerLayer->setDrawsContent(false);
        scrollContainerLayer->setMasksToBounds(true);

        // Inner layer which renders the content that scrolls.
        m_scrolledContentsLayer = createGraphicsLayer("scrolled contents"_s, GraphicsLayer::Type::ScrolledContents);
        Ref scrolledContentsLayer = *m_scrolledContentsLayer;
        scrolledContentsLayer->setDrawsContent(true);
        scrolledContentsLayer->setAnchorPoint({ });
        scrollContainerLayer->addChild(*m_scrolledContentsLayer);
    } else {
        // This is called from the destructor, while the owning layer may be getting destroyed, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG SUPPRESS_UNCOUNTED_ARG protect(compositor())->willRemoveScrollingLayerWithBacking(*m_owningLayer, *this);

        willDestroyLayer(protect(m_scrollContainerLayer).get());
        willDestroyLayer(protect(m_scrolledContentsLayer).get());
        
        GraphicsLayer::unparentAndClear(m_scrollContainerLayer);
        GraphicsLayer::unparentAndClear(m_scrolledContentsLayer);
    }

    if (m_scrollContainerLayer)
        protect(compositor())->didAddScrollingLayer(protect(*m_owningLayer));
    
    return true;
}

void RenderLayerBacking::detachFromScrollingCoordinator(OptionSet<ScrollCoordinationRole> roles)
{
    if (!m_scrollingNodeID && !m_ancestorClippingStack && !m_frameHostingNodeID && !m_pluginHostingNodeID && !m_viewportConstrainedNodeID && !m_positioningNodeID)
        return;

    RefPtr scrollingCoordinator = protect(m_owningLayer->page())->scrollingCoordinator();
    if (!scrollingCoordinator)
        return;

    if (roles.contains(ScrollCoordinationRole::Scrolling) && m_scrollingNodeID) {
        LOG_WITH_STREAM(Compositing, stream << "Detaching Scrolling node " << *m_scrollingNodeID);
        scrollingCoordinator->unparentChildrenAndDestroyNode(*m_scrollingNodeID);
        m_scrollingNodeID = std::nullopt;
        
#if ENABLE(SCROLLING_THREAD)
        if (RefPtr scrollContainerLayer = m_scrollContainerLayer)
            scrollContainerLayer->setScrollingNodeID(std::nullopt);
        if (RefPtr layerForHorizontalScrollbar = m_layerForHorizontalScrollbar)
            layerForHorizontalScrollbar->setScrollingNodeID(std::nullopt);
        if (RefPtr layerForVerticalScrollbar = m_layerForVerticalScrollbar)
            layerForVerticalScrollbar->setScrollingNodeID(std::nullopt);
        if (RefPtr layerForScrollCorner = m_layerForScrollCorner)
            layerForScrollCorner->setScrollingNodeID(std::nullopt);
#endif
    }

    if (roles.contains(ScrollCoordinationRole::ScrollingProxy) && m_ancestorClippingStack) {
        m_ancestorClippingStack->detachFromScrollingCoordinator(protect(compositor()));
        LOG_WITH_STREAM(Compositing, stream << "Detaching nodes in ancestor clipping stack");
    }

    if (roles.contains(ScrollCoordinationRole::FrameHosting) && m_frameHostingNodeID) {
        LOG_WITH_STREAM(Compositing, stream << "Detaching FrameHosting node " << *m_frameHostingNodeID);
        scrollingCoordinator->unparentChildrenAndDestroyNode(*m_frameHostingNodeID);
        m_frameHostingNodeID = std::nullopt;
    }

    if (roles.contains(ScrollCoordinationRole::PluginHosting) && m_pluginHostingNodeID) {
        LOG_WITH_STREAM(Compositing, stream << "Detaching PluginHosting node " << *m_pluginHostingNodeID);
        scrollingCoordinator->unparentChildrenAndDestroyNode(*m_pluginHostingNodeID);
        m_pluginHostingNodeID = std::nullopt;
    }

    if (roles.contains(ScrollCoordinationRole::ViewportConstrained) && m_viewportConstrainedNodeID) {
        LOG_WITH_STREAM(Compositing, stream << "Detaching ViewportConstrained node " << *m_viewportConstrainedNodeID);
        scrollingCoordinator->unparentChildrenAndDestroyNode(*m_viewportConstrainedNodeID);
        m_viewportConstrainedNodeID = std::nullopt;
    }

    if (roles.contains(ScrollCoordinationRole::Positioning) && m_positioningNodeID) {
        LOG_WITH_STREAM(Compositing, stream << "Detaching Positioned node " << *m_positioningNodeID);
        scrollingCoordinator->unparentChildrenAndDestroyNode(*m_positioningNodeID);
        m_positioningNodeID = std::nullopt;
#if ENABLE(SCROLLING_THREAD)
        protect(m_graphicsLayer)->setScrollingNodeID(std::nullopt);
#endif
    }
}

void RenderLayerBacking::setScrollingNodeIDForRole(ScrollingNodeID nodeID, ScrollCoordinationRole role)
{
    switch (role) {
    case ScrollCoordinationRole::Scrolling:
        m_scrollingNodeID = nodeID;
#if ENABLE(SCROLLING_THREAD)
        if (RefPtr scrollContainerLayer = m_scrollContainerLayer)
            scrollContainerLayer->setScrollingNodeID(m_scrollingNodeID);

        if (RefPtr layerForHorizontalScrollbar = m_layerForHorizontalScrollbar)
            layerForHorizontalScrollbar->setScrollingNodeID(m_scrollingNodeID);
        if (RefPtr layerForVerticalScrollbar = m_layerForVerticalScrollbar)
            layerForVerticalScrollbar->setScrollingNodeID(m_scrollingNodeID);
        if (RefPtr layerForScrollCorner = m_layerForScrollCorner)
            layerForScrollCorner->setScrollingNodeID(m_scrollingNodeID);
#endif
        break;
    case ScrollCoordinationRole::ScrollingProxy:
        // These nodeIDs are stored in m_ancestorClippingStack.
        ASSERT_NOT_REACHED();
        break;
    case ScrollCoordinationRole::FrameHosting:
        m_frameHostingNodeID = nodeID;
        break;
    case ScrollCoordinationRole::PluginHosting:
        m_pluginHostingNodeID = nodeID;
        break;
    case ScrollCoordinationRole::ViewportConstrained:
        m_viewportConstrainedNodeID = nodeID;
        break;
    case ScrollCoordinationRole::Positioning:
        m_positioningNodeID = nodeID;
#if ENABLE(SCROLLING_THREAD)
        protect(m_graphicsLayer)->setScrollingNodeID(m_positioningNodeID);
#endif
        break;
    }
}

float RenderLayerBacking::compositingOpacity(float rendererOpacity) const
{
    float finalOpacity = rendererOpacity;

    for (auto* curr = m_owningLayer->stackingContext(); curr; curr = curr->stackingContext()) {
        // If we found a compositing layer, we want to compute opacity
        // relative to it. So we can break here.
        if (curr->isComposited())
            break;

        finalOpacity *= curr->renderer().opacity();
    }

    return finalOpacity;
}

// FIXME: Code is duplicated in RenderLayer. Also, we should probably not consider filters a box decoration here.
static inline bool hasVisibleBoxDecorations(const Style::ComputedStyle& style)
{
    return style.border().hasVisibleBorder()
        || style.border().hasBorderRadius()
        || style.hasOutline()
        || style.hasUsedAppearance()
        || !style.boxShadow().isNone()
        || !style.filter().isNone();
}

static bool canDirectlyCompositeBackgroundBackgroundImage(const RenderElement& renderer)
{
    CheckedRef style = renderer.style();

    if (!GraphicsLayer::supportsContentsTiling())
        return false;

    auto& backgroundLayers = style->backgroundLayers();
    if (backgroundLayers.usedLength() > 1)
        return false;

    if (!Style::imagesAreLoaded(backgroundLayers, renderer))
        return false;

    auto& layer = backgroundLayers.usedFirst();

    if (layer.attachment() != FillAttachment::ScrollBackground)
        return false;

    // FIXME: Allow color+image compositing when it makes sense.
    // For now bailing out.
    if (style->visitedDependentUsedBackgroundColorApplyingColorFilter().isVisible())
        return false;

    // FIXME: support gradients with isGeneratedImage.
    RefPtr styleImage = layer.image().tryStyleImage();
    if (!styleImage->hasCachedImage())
        return false;

    RefPtr image = protect(styleImage->cachedImage())->image();
    if (!image->isBitmapImage())
        return false;

    return true;
}

static bool hasPaintedBoxDecorationsOrBackgroundImage(const RenderElement& renderer)
{
    CheckedRef style = renderer.style();

    if (hasVisibleBoxDecorations(style))
        return true;

    if (!Style::hasImageInAnyLayer(style->backgroundLayers()))
        return false;

    return !canDirectlyCompositeBackgroundBackgroundImage(renderer);
}

NODELETE static inline bool hasPerspectiveOrPreserves3D(const Style::ComputedStyle& style)
{
    return !style.perspective().isNone() || style.usedTransformStyle3D() == TransformStyle3D::Preserve3D;
}

Color RenderLayerBacking::rendererBackgroundColor() const
{
    CheckedPtr<RenderElement> backgroundRenderer;
    if (renderer().isDocumentElementRenderer())
        backgroundRenderer = protect(renderer().view())->rendererForRootBackground();

    if (!backgroundRenderer)
        backgroundRenderer = &renderer();

    return protect(backgroundRenderer->style())->visitedDependentUsedBackgroundColorApplyingColorFilter();
}

void RenderLayerBacking::updateDirectlyCompositedBackgroundColor(PaintedContentsInfo& contentsInfo, bool& didUpdateContentsRect)
{
    RefPtr graphicsLayer = m_graphicsLayer;
    if (RefPtr backgroundLayer = m_backgroundLayer; backgroundLayer && !m_backgroundLayerPaintsFixedRootBackground && !contentsInfo.paintsBoxDecorations()) {
        graphicsLayer->setContentsToSolidColor(Color());
        backgroundLayer->setContentsToSolidColor(rendererBackgroundColor());

        FloatRect contentsRect = backgroundBoxForSimpleContainerPainting();
        // NOTE: This is currently only used by RenderFullScreen, which we want to be
        // big enough to hide overflow areas of the root.
        contentsRect.inflate(contentsRect.size());
        backgroundLayer->setContentsRect(contentsRect);
        backgroundLayer->setContentsClippingRect(FloatRoundedRect(contentsRect));
        return;
    }

    if (!contentsInfo.isSimpleContainer() || (is<RenderBox>(renderer()) && !Paint::BackgroundPainter::paintsOwnBackground(protect(*renderBox())))) {
        graphicsLayer->setContentsToSolidColor(Color());
        return;
    }

    Color backgroundColor = rendererBackgroundColor();

    // An unset (invalid) color will remove the solid color.
    graphicsLayer->setContentsToSolidColor(backgroundColor);
    FloatRect contentsRect = backgroundBoxForSimpleContainerPainting();
    graphicsLayer->setContentsRect(contentsRect);
    graphicsLayer->setContentsClippingRect(FloatRoundedRect(contentsRect));
    didUpdateContentsRect = true;
}

// Only bitmap images are directly composited, so the layer shows the image's current frame at its natural size.
static RefPtr<NativeImage> nativeImageForDirectlyCompositedImage(Image& image)
{
    // Showing the image in a layer uses its decoded data, as drawing it would.
    if (RefPtr observer = image.imageObserver())
        observer->didDraw(image);

    RefPtr bitmapImage = dynamicDowncast<BitmapImage>(image);
    if (!bitmapImage)
        return nullptr;

    return bitmapImage->currentNativeImage();
}

void RenderLayerBacking::updateDirectlyCompositedBackgroundImage(PaintedContentsInfo& contentsInfo, bool& didUpdateContentsRect)
{
    if (!GraphicsLayer::supportsContentsTiling())
        return;

    if (contentsInfo.isDirectlyCompositedImage())
        return;

    Ref graphicsLayer = *m_graphicsLayer;
    if (!contentsInfo.isSimpleContainer()) {
        graphicsLayer->setContentsToNativeImage(nullptr);
        return;
    }

    auto& backgroundLayers = renderer().style().backgroundLayers();
    if (!Style::hasImageInAnyLayer(backgroundLayers)) {
        graphicsLayer->setContentsToNativeImage(nullptr);
        return;
    }

    auto& backgroundLayer = backgroundLayers.usedFirst();
    auto backgroundBox = LayoutRect { backgroundBoxForSimpleContainerPainting() };
    // FIXME: Absolute paint location is required here.
    CheckedPtr renderBox = this->renderBox();
    auto geometry = Paint::BackgroundPainter::calculateFillLayerImageGeometry(*renderBox, renderBox, backgroundLayer, renderer().style().usedZoomForLength(), { }, backgroundBox);

    graphicsLayer->setContentsTileSize(geometry.tileSize);
    graphicsLayer->setContentsTilePhase(geometry.phase);
    graphicsLayer->setContentsRect(geometry.destinationRect);
    graphicsLayer->setContentsClippingRect(FloatRoundedRect(geometry.destinationRect));
    if (RefPtr nativeImage = nativeImageForDirectlyCompositedImage(Ref { *protect(backgroundLayer.image().tryStyleImage()->cachedImage())->image() }))
        graphicsLayer->setContentsToNativeImage(nativeImage.get());

    didUpdateContentsRect = true;
}

void RenderLayerBacking::updateRootLayerConfiguration()
{
    if (!m_isFrameLayerWithTiledBacking)
        return;

    Color backgroundColor;
    bool viewIsTransparent = protect(compositor())->viewHasTransparentBackground(&backgroundColor);

    RefPtr graphicsLayer = m_graphicsLayer;
    if (m_backgroundLayerPaintsFixedRootBackground && m_backgroundLayer) {
        if (m_isMainFrameRenderViewLayer) {
            RefPtr backgroundLayer = m_backgroundLayer;
            backgroundLayer->setBackgroundColor(backgroundColor);
            backgroundLayer->setContentsOpaque(!viewIsTransparent);
        }

        graphicsLayer->setBackgroundColor(Color());
        graphicsLayer->setContentsOpaque(false);
    } else if (m_isMainFrameRenderViewLayer) {
        graphicsLayer->setBackgroundColor(backgroundColor);
        graphicsLayer->setContentsOpaque(!viewIsTransparent);
    }
}

void RenderLayerBacking::updatePaintingPhases()
{
    // Phases for m_maskLayer are set elsewhere.
    OptionSet<GraphicsLayerPaintingPhase> primaryLayerPhases = { GraphicsLayerPaintingPhase::Background, GraphicsLayerPaintingPhase::Foreground };
    
    if (m_foregroundLayer) {
        OptionSet<GraphicsLayerPaintingPhase> foregroundLayerPhases { GraphicsLayerPaintingPhase::Foreground };
        
        if (m_scrolledContentsLayer)
            foregroundLayerPhases.add(GraphicsLayerPaintingPhase::OverflowContents);

        protect(m_foregroundLayer)->setPaintingPhase(foregroundLayerPhases);
        primaryLayerPhases.remove(GraphicsLayerPaintingPhase::Foreground);
    }

    if (m_backgroundLayer) {
        protect(m_backgroundLayer)->setPaintingPhase(GraphicsLayerPaintingPhase::Background);
        primaryLayerPhases.remove(GraphicsLayerPaintingPhase::Background);
    }

    if (m_scrolledContentsLayer) {
        OptionSet<GraphicsLayerPaintingPhase> scrolledContentLayerPhases = { GraphicsLayerPaintingPhase::OverflowContents, GraphicsLayerPaintingPhase::CompositedScroll };
        if (!m_foregroundLayer)
            scrolledContentLayerPhases.add(GraphicsLayerPaintingPhase::Foreground);
        protect(m_scrolledContentsLayer)->setPaintingPhase(scrolledContentLayerPhases);

        primaryLayerPhases.remove(GraphicsLayerPaintingPhase::Foreground);
        primaryLayerPhases.add(GraphicsLayerPaintingPhase::CompositedScroll);
    }

    protect(m_graphicsLayer)->setPaintingPhase(primaryLayerPhases);

    // Overlay segment layers paint the foreground of their flat-list range. The primary graphics layer
    // keeps the Foreground phase (it paints the primary segment). Each layer's content is scoped by limiting its range,
    // not by removing a phase. A foreground layer and segments are never used together.
    ASSERT(!m_foregroundLayer || m_svgPaintOrderSegments.isEmpty());
    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        segmentLayer.setPaintingPhase({ GraphicsLayerPaintingPhase::Foreground });
    });
}

static bool supportsDirectlyCompositedBoxDecorations(const RenderLayerModelObject& renderer)
{
    CheckedRef style = renderer.style();
    if (renderer.hasClip())
        return false;

    if (style->border().hasNonRoundCornerShape())
        return false;

    if (hasPaintedBoxDecorationsOrBackgroundImage(renderer))
        return false;

    // FIXME: We can't create a directly composited background if this
    // layer will have children that intersect with the background layer.
    // A better solution might be to introduce a flattening layer if
    // we do direct box decoration composition.
    // https://bugs.webkit.org/show_bug.cgi?id=119461
    if (hasPerspectiveOrPreserves3D(style))
        return false;

    return true;
}

bool RenderLayerBacking::paintsBoxDecorations() const
{
    if (!protect(*m_owningLayer)->hasVisibleBoxDecorations())
        return false;

    return !supportsDirectlyCompositedBoxDecorations(protect(renderer()));
}

void RenderLayerBacking::determinePaintsContent(RenderLayer::PaintedContentRequest& request) const
{
    CheckedRef owningLayer = *m_owningLayer;
    owningLayer->updateDescendantDependentFlags();
    bool shouldScanDescendants = owningLayer->hasVisibleContent();

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (!request.isHDRContentSatisfied())
        shouldScanDescendants = true;
#endif

    if (shouldScanDescendants) {
        owningLayer->determineNonLayerDescendantsPaintedContent(request);

        if (request.isSatisfied())
            return;
    }

    determineNonCompositedLayerDescendantsPaintedContent(request);

    if (request.isSatisfied())
        return;

    if (is<RenderSVGModelObject>(owningLayer->renderer())) {
        // FIXME: [LBSE] Eventually cache if we're part of a RenderSVGHiddenContainer subtree to avoid tree walks.
        // FIXME: [LBSE] Eventually refine the logic to end up with a narrower set of conditions (webkit.org/b/243417).
        if (owningLayer->hasVisibleContent() && !lineageOfType<RenderSVGHiddenContainer>(owningLayer->renderer()).first())
            request.setHasPaintedContent();

        if (request.isSatisfied())
            return;
    }

    if (request.hasPaintedContent == RequestState::Unknown)
        request.hasPaintedContent = RequestState::False;

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (request.hasHDRContent == RequestState::Unknown)
        request.hasHDRContent = RequestState::False;
#endif
}

// A "simple container layer" is a RenderLayer which has no visible content to render.
// It may have no children, or all its children may be themselves composited.
// This is a useful optimization, because it allows us to avoid allocating backing store.
bool RenderLayerBacking::isSimpleContainerCompositingLayer(PaintedContentsInfo& contentsInfo) const
{
    if (m_owningLayer->isRenderViewLayer())
        return false;

#if ENABLE(SPATIAL_PORTAL)
    if ((RenderLayerCompositor::isSpatialPortal(renderer()) || RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer)) && rendererBackgroundColor().isVisible())
        return false;
#endif

    // Scroll containers intentionally use the bitmap path for their background
    // in updateDrawsContent(), so they are not simple containers.
    if (m_scrollContainerLayer)
        return false;

    if (hasBackingSharingLayers())
        return false;

    if (CheckedPtr replaced = dynamicDowncast<RenderReplaced>(renderer())) {
        if (replaced->paintsContent())
            return false;
    }

    if (renderer().isRenderTextControl())
        return false;

    if (contentsInfo.paintsBoxDecorations() || contentsInfo.paintsContent())
        return false;

    if (renderer().style().backgroundLayers().usedFirst().clip() == FillBox::Text
        || renderer().style().backgroundLayers().usedFirst().clip() == FillBox::BorderAreaText)
        return false;
    
    if (renderer().isDocumentElementRenderer() && m_owningLayer->isolatesCompositedBlending())
        return false;

    return true;
}

// Returning true stops the traversal.
enum class LayerTraversal { Continue, Stop };

static LayerTraversal traverseVisibleNonCompositedDescendantLayers(RenderLayer& parent, NOESCAPE const Function<LayerTraversal(const RenderLayer&)>& layerFunc)
{
    // FIXME: We shouldn't be called with a stale z-order lists. See bug 85512.
    parent.updateLayerListsIfNeeded();

#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    LayerListMutationDetector mutationChecker(parent);
#endif

    for (CheckedPtr childLayer : parent.normalFlowLayers()) {
        if (compositedWithOwnBackingStore(*childLayer) || childLayer->paintsIntoProvidedBacking())
            continue;

        if (layerFunc(*childLayer) == LayerTraversal::Stop)
            return LayerTraversal::Stop;

        if (traverseVisibleNonCompositedDescendantLayers(*childLayer, layerFunc) == LayerTraversal::Stop)
            return LayerTraversal::Stop;
    }

    if (parent.isStackingContext() && !parent.hasVisibleDescendant())
        return LayerTraversal::Continue;

    // Use the m_hasCompositingDescendant bit to optimize?
    for (CheckedPtr childLayer : parent.negativeZOrderLayers()) {
        if (compositedWithOwnBackingStore(*childLayer) || childLayer->paintsIntoProvidedBacking())
            continue;

        if (layerFunc(*childLayer) == LayerTraversal::Stop)
            return LayerTraversal::Stop;

        if (traverseVisibleNonCompositedDescendantLayers(*childLayer, layerFunc) == LayerTraversal::Stop)
            return LayerTraversal::Stop;
    }

    for (CheckedPtr childLayer : parent.positiveZOrderLayers()) {
        if (compositedWithOwnBackingStore(*childLayer) || childLayer->paintsIntoProvidedBacking())
            continue;

        if (layerFunc(*childLayer) == LayerTraversal::Stop)
            return LayerTraversal::Stop;

        if (traverseVisibleNonCompositedDescendantLayers(*childLayer, layerFunc) == LayerTraversal::Stop)
            return LayerTraversal::Stop;
    }

    return LayerTraversal::Continue;
}

static LayerTraversal traverseLayersForPaintedContentDetection(RenderLayer& backingOwnerLayer, NOESCAPE const Function<LayerTraversal(const RenderLayer&)>& layerFunc)
{
    if (traverseVisibleNonCompositedDescendantLayers(backingOwnerLayer, layerFunc) == LayerTraversal::Stop)
        return LayerTraversal::Stop;

    if (backingOwnerLayer.isComposited() && backingOwnerLayer.backing()->hasBackingSharingLayers()) {
        for (CheckedRef sharingLayer : backingOwnerLayer.backing()->backingSharingLayers() | dereferenceView) {
            if (layerFunc(sharingLayer) == LayerTraversal::Stop)
                return LayerTraversal::Stop;

            if (traverseVisibleNonCompositedDescendantLayers(sharingLayer, layerFunc) == LayerTraversal::Stop)
                return LayerTraversal::Stop;
        }
    }

    return LayerTraversal::Continue;
}

static std::optional<bool> intersectsWithAncestor(const RenderLayer& child, const RenderLayer& ancestor, const LayoutRect& ancestorCompositedBounds)
{
    // If any layers between child and ancestor are transformed, then adjusting the offset is
    // insufficient to convert coordinates into ancestor's coordinate space.
    if (!child.canUseOffsetFromAncestor(ancestor))
            return std::nullopt;

    auto overlap = child.boundingBox(&ancestor, child.offsetFromAncestor(&ancestor), RenderLayer::UseFragmentBoxesExcludingCompositing);
    return overlap.intersects(ancestorCompositedBounds);
}

void RenderLayerBacking::determineNonCompositedLayerDescendantsPaintedContent(RenderLayer::PaintedContentRequest& request) const
{
    bool hasPaintingDescendant = false;
    CheckedRef owningLayer = *m_owningLayer;
    traverseLayersForPaintedContentDetection(owningLayer, [&hasPaintingDescendant, &request, &owningLayer, this](const RenderLayer& layer) {
        auto localRequest = RenderLayer::PaintedContentRequest { };
#if HAVE(SUPPORT_HDR_DISPLAY)
        localRequest.setHDRRequestState(request.hasHDRContent);
#endif
        if (layer.isVisuallyNonEmpty(&localRequest)) {
            bool mayIntersect = intersectsWithAncestor(layer, owningLayer, compositedBounds()).value_or(true);
            if (mayIntersect) {
                hasPaintingDescendant = true;
                request.setHasPaintedContent();
            }
        }
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (localRequest.probablyHasPaintedContent() && localRequest.hasHDRContent == RequestState::True)
            request.hasHDRContent = RequestState::True;
#endif
        return (hasPaintingDescendant && request.isSatisfied()) ? LayerTraversal::Stop : LayerTraversal::Continue;
    });
}

bool RenderLayerBacking::hasVisibleNonCompositedDescendants() const
{
    bool hasVisibleDescendant = false;
    traverseVisibleNonCompositedDescendantLayers(protect(*m_owningLayer), [&hasVisibleDescendant](const RenderLayer& layer) {
        hasVisibleDescendant |= layer.hasVisibleContent();
        return hasVisibleDescendant ? LayerTraversal::Stop : LayerTraversal::Continue;
    });

    return hasVisibleDescendant;
}

bool RenderLayerBacking::containsPaintedContent(PaintedContentsInfo& contentsInfo) const
{
    if (contentsInfo.isSimpleContainer() || paintsIntoWindow() || paintsIntoCompositedAncestor() || m_artificiallyInflatedBounds || m_owningLayer->isReflection())
        return false;

    if (CheckedPtr viewTransitionCapture = dynamicDowncast<RenderViewTransitionCapture>(renderer()); viewTransitionCapture && viewTransitionCapture->displayOnlyImage())
        return protect(*m_owningLayer)->hasVisibleBoxDecorationsOrBackground();

    if (contentsInfo.isDirectlyCompositedImage())
        return false;

    if (auto styleable = Styleable::fromRenderer(protect(renderer()))) {
        if (!styleable->mayHaveNonZeroOpacity())
            return false;
    }

    // FIXME: we could optimize cases where the image, video or canvas is known to fill the border box entirely,
    // and set background color on the layer in that case, instead of allocating backing store and painting.
#if ENABLE(VIDEO)
    if (CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(renderer()); renderVideo && renderVideo->shouldDisplayVideo()) {
        bool hasPortalForegroundLayer = false;
#if ENABLE(SPATIAL_PORTAL)
        hasPortalForegroundLayer = m_foregroundLayer && promotedChildPortalController();
#endif
        return protect(*m_owningLayer)->hasVisibleBoxDecorationsOrBackground() || hasPortalForegroundLayer || (!(renderVideo->supportsAcceleratedRendering()) && m_requiresOwnBackingStore);
    }
#endif

#if ENABLE(WEBGL) || ENABLE(OFFSCREEN_CANVAS)
    if (CheckedPtr canvas = dynamicDowncast<RenderHTMLCanvas>(renderer()); canvas && canvasCompositingStrategy(*canvas) == CanvasAsLayerContents) {
        if (canvas->hasDrawableContent())
            return true;
        return protect(*m_owningLayer)->hasVisibleBoxDecorationsOrBackground();
    }
#endif

    return true;
}

// An image can be directly compositing if it's the sole content of the layer, and has no box decorations
// that require painting. Direct compositing saves backing store.
bool RenderLayerBacking::isDirectlyCompositedImage() const
{
    // Cannot be painted, so it is composited whatever else the layer has.
    // FIXME: A clip, corner shape, or filter that has to be painted is not applied to it.
    if (CheckedPtr viewTransitionCapture = dynamicDowncast<RenderViewTransitionCapture>(renderer()); viewTransitionCapture && viewTransitionCapture->displayOnlyImage())
        return true;

#if ENABLE(SPATIAL_PORTAL)
    if (RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer))
        return false;
#endif

    CheckedRef owningLayer = *m_owningLayer;
    if (owningLayer->hasVisibleBoxDecorationsOrBackground() || owningLayer->shouldPaintWithFilters() || renderer().hasClip())
        return false;

    if (renderer().style().border().hasNonRoundCornerShape())
        return false;

    // Fixed layers that allow detaching won't have a backing store,
    // so using a directly composited image doesn't help (and has non-zero cost)
    if (owningLayer->behavesAsFixed() && protect(m_graphicsLayer)->allowsBackingStoreDetaching())
        return false;

    if (CheckedPtr viewTransitionCapture = dynamicDowncast<RenderViewTransitionCapture>(renderer())) {
        auto image = viewTransitionCapture->image();
        if (!image)
            return false;
        return protect(m_graphicsLayer)->shouldDirectlyCompositeImageBuffer(image.get());
    }

    CheckedPtr imageRenderer = dynamicDowncast<RenderImage>(renderer());
    if (!imageRenderer)
        return false;

#if ENABLE(VIDEO)
    if (is<RenderMedia>(renderer()))
        return false;
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
    // A directly composited image is never painted, so it could not be inverted.
    if (RefPtr styleImage = imageRenderer->styleImage(); styleImage && AXCustomColorModeController::shouldForceInvertBitmapImage(*imageRenderer, *styleImage))
        return false;
#endif

    if (RefPtr cachedImage = imageRenderer->cachedImage()) {
        if (!cachedImage->hasImage())
            return false;

        RefPtr image = dynamicDowncast<BitmapImage>(cachedImage->image());
        if (!image)
            return false;

        if (image->currentFrameOrientation() != ImageOrientation::Orientation::None)
            return false;

        return protect(m_graphicsLayer)->canDirectlyCompositeNativeImage();
    }

    return false;
}

bool RenderLayerBacking::isBitmapOnly() const
{
    return protect(*m_owningLayer)->isBitmapOnly();
}

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
bool RenderLayerBacking::layerAllowsDynamicContentScaling(const GraphicsLayer*) const
{
    return m_owningLayer->allowsDynamicContentScaling();
}
#endif

bool RenderLayerBacking::isUnscaledBitmapOnly() const
{
    if (!is<RenderImage>(renderer()) && !is<RenderHTMLCanvas>(renderer()))
        return false;

#if ENABLE(SPATIAL_PORTAL)
    if (RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer))
        return false;
#endif

    if (protect(*m_owningLayer)->hasVisibleBoxDecorationsOrBackground())
        return false;

    if (pageScaleFactor() < 1.0f)
        return false;

    auto contents = contentsBox();
    if (contents.location() != LayoutPoint(0, 0))
        return false;

    if (CheckedPtr imageRenderer = dynamicDowncast<RenderImage>(renderer())) {
        if (RefPtr cachedImage = imageRenderer->cachedImage()) {
            if (!cachedImage->hasImage())
                return false;

            RefPtr image = dynamicDowncast<BitmapImage>(cachedImage->image());
            if (!image)
                return false;

            if (image->currentFrameOrientation() != ImageOrientation::Orientation::None)
                return false;

            return contents.size() == image->size();
        }
        return false;
    }

    if (renderer().style().imageRendering() == ImageRendering::CrispEdges || renderer().style().imageRendering() == ImageRendering::Pixelated)
        return false;

    CheckedRef canvasRenderer = downcast<RenderHTMLCanvas>(renderer());
    if (snappedIntRect(contents).size() == canvasRenderer->canvasElement().size())
        return true;
    return false;
}

#if HAVE(SUPPORT_HDR_DISPLAY)
bool RenderLayerBacking::rendererHasHDRContent() const
{
    return protect(*m_owningLayer)->rendererHasHDRContent();
}
#endif

void RenderLayerBacking::contentChanged(ContentChangeType changeType, const std::optional<FloatRect>& dirtyRect)
{
    PaintedContentsInfo contentsInfo(*this);
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    if (changeType == ContentChangeType::Image && RenderLayerCompositor::isSeparated(renderer()))
        updateSeparatedProperties();
#endif
    if (changeType == ContentChangeType::Image || changeType == ContentChangeType::Canvas) {
        if (contentsInfo.isDirectlyCompositedImage()) {
            updateImageContents(contentsInfo);
            return;
        }
        if (contentsInfo.isUnscaledBitmapOnly() != m_graphicsLayer->appliesDeviceScale()) {
            protect(compositor())->scheduleCompositingLayerUpdate();
            return;
        }
    }

    if (changeType == ContentChangeType::Video) {
        protect(compositor())->scheduleCompositingLayerUpdate();
        return;
    }

#if ENABLE(MODEL_ELEMENT)
    if (changeType == ContentChangeType::Model) {
        protect(compositor())->scheduleCompositingLayerUpdate();
        return;
    }
#endif

    if ((changeType == ContentChangeType::BackgroundImage) && canDirectlyCompositeBackgroundBackgroundImage(protect(renderer())))
        m_owningLayer->setNeedsCompositingConfigurationUpdate();

    if ((changeType == ContentChangeType::MaskImage) && m_maskLayer)
        m_owningLayer->setNeedsCompositingConfigurationUpdate();

#if ENABLE(WEBGL) || ENABLE(OFFSCREEN_CANVAS)
    if ((changeType == ContentChangeType::Canvas || changeType == ContentChangeType::CanvasPixels) && renderer().isRenderHTMLCanvas() && canvasCompositingStrategy(protect(renderer())) == CanvasAsLayerContents) {
        if (changeType == ContentChangeType::Canvas)
            protect(compositor())->scheduleCompositingLayerUpdate();

        RefPtr graphicsLayer = m_graphicsLayer;
        if (dirtyRect)
            graphicsLayer->setContentsNeedsDisplayInRect(*dirtyRect);
        else
            graphicsLayer->setContentsNeedsDisplay();
        return;
    }
#else
    UNUSED_PARAM(dirtyRect);
#endif
}

void RenderLayerBacking::updateImageContents(PaintedContentsInfo& contentsInfo)
{
    if (CheckedPtr viewTransitionCapture = dynamicDowncast<RenderViewTransitionCapture>(renderer())) {
        if (RefPtr image = viewTransitionCapture->displayOnlyImage())
            protect(m_graphicsLayer)->setContentsToNativeImage(image.get());
        else if (auto image = viewTransitionCapture->image())
            protect(m_graphicsLayer)->setContentsToImageBuffer(image.get());
    } else {
        CheckedRef imageRenderer = downcast<RenderImage>(renderer());

        RefPtr cachedImage = imageRenderer->cachedImage();
        if (!cachedImage)
            return;

        RefPtr image = cachedImage->image();
        if (!image)
            return;

        // We have to wait until the image is fully loaded before setting it on the layer.
        if (!cachedImage->isLoaded())
            return;

        if (RefPtr nativeImage = nativeImageForDirectlyCompositedImage(*image))
            protect(m_graphicsLayer)->setContentsToNativeImage(nativeImage.get());

        // Image animation is "lazy", in that it automatically stops unless someone is drawing
        // the image. So we have to kick the animation each time; this has the downside that the
        // image will keep animating, even if its layer is not visible.
        image->startAnimation();
    }

    updateContentsRects();
    updateDrawsContent(contentsInfo);
}

// Return the offset from the top-left of this compositing layer at which the renderer's contents are painted.
LayoutSize RenderLayerBacking::contentOffsetInCompositingLayer() const
{
    return LayoutSize(-m_compositedBounds.x() + m_compositedBoundsOffsetFromGraphicsLayer.width(), -m_compositedBounds.y() + m_compositedBoundsOffsetFromGraphicsLayer.height());
}

LayoutRect RenderLayerBacking::contentsBox() const
{
    CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer());
    if (!renderBox)
        return LayoutRect();

    LayoutRect contentsRect;
#if ENABLE(VIDEO)
    if (CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(*renderBox))
        contentsRect = renderVideo->videoBox();
    else
#endif

#if ENABLE(SPATIAL_PORTAL)
    // The portal StereoLayer should cover the whole padding box.
    if (RenderLayerCompositor::isSpatialPortal(renderer()))
        contentsRect = renderBox->paddingBoxRect();
    else
#endif

    if (CheckedPtr renderViewTransitionCapture = dynamicDowncast<RenderViewTransitionCapture>(*renderBox))
        contentsRect = renderViewTransitionCapture->captureLocalOverflowRect();
    else if (CheckedPtr renderReplaced = dynamicDowncast<RenderReplaced>(*renderBox))
        contentsRect = renderReplaced->replacedContentPaintRect();
    else
        contentsRect = renderBox->contentBoxRect();

    contentsRect.move(contentOffsetInCompositingLayer());
    return contentsRect;
}

LayoutRect RenderLayerBacking::inlineVideoContentsBox() const
{
#if ENABLE(VIDEO)
    if (CheckedPtr renderVideo = dynamicDowncast<RenderVideo>(renderer())) {
        auto contentsRect = renderVideo->inlineVideoBox();
        contentsRect.move(contentOffsetInCompositingLayer());
        return contentsRect;
    }
#endif
    return contentsBox();
}

static LayoutRect backgroundRectForBox(const RenderBox& box)
{
    switch (box.style().backgroundLayers().usedFirst().clip()) {
    case FillBox::BorderBox:
        return box.borderBoxRect();
    case FillBox::PaddingBox:
        return box.paddingBoxRect();
    case FillBox::ContentBox:
        return box.contentBoxRect();
    default:
        break;
    }

    ASSERT_NOT_REACHED();
    return { };
}

FloatRect RenderLayerBacking::backgroundBoxForSimpleContainerPainting() const
{
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer());
    if (!box)
        return FloatRect();

    LayoutRect backgroundBox = backgroundRectForBox(*box);
    backgroundBox.move(contentOffsetInCompositingLayer());
    return snapRectToDevicePixels(backgroundBox, pixelSnappingScaleFactor());
}

GraphicsLayer* RenderLayerBacking::parentForSublayers() const
{
    if (m_scrolledContentsLayer)
        return m_scrolledContentsLayer.get();

    return m_childContainmentLayer ? m_childContainmentLayer.get() : m_graphicsLayer.get();
}

void RenderLayerBacking::updateClipEscapeLayer(bool needsClipEscapeLayer)
{
    RefPtr previousSource = m_clipEscapeLayer ? m_clipEscapeLayer->portalSourceLayer() : nullptr;
    RefPtr source = needsClipEscapeLayer ? childForSuperlayers() : nullptr;
    if (previousSource && previousSource != source)
        previousSource->setIsPortalSourceLayer(false);

    if (!needsClipEscapeLayer) {
        GraphicsLayer::unparentAndClear(m_clipEscapeLayer);
        return;
    }

    if (!m_clipEscapeLayer)
        m_clipEscapeLayer = createGraphicsLayer("clip escape layer"_s, GraphicsLayer::Type::LayerPortal);

    source->setIsPortalSourceLayer(true);
    protect(m_clipEscapeLayer)->setPortalSourceLayer(source.get());
}

void RenderLayerBacking::setClipEscapeLayers(Vector<Ref<GraphicsLayer>>&& clipEscapeLayers)
{
    if (clipEscapeLayers.isEmpty()) {
        GraphicsLayer::unparentAndClear(m_clipEscapeLayersContainer);
        return;
    }

    if (!m_clipEscapeLayersContainer) {
        m_clipEscapeLayersContainer = createGraphicsLayer("clip escape layers"_s);
        protect(m_graphicsLayer)->addChild(*m_clipEscapeLayersContainer);
    }

    protect(m_clipEscapeLayersContainer)->setChildren(WTF::move(clipEscapeLayers));
}

GraphicsLayer* RenderLayerBacking::childForSuperlayers() const
{
    if (m_owningLayer->isRenderViewLayer()) {
        // If the document element is captured, then the RenderView's layer will get attached
        // into the view-transition tree, and we instead want to attach the root of the VT tree to our ancestor.
        if (protect(m_owningLayer->renderer().document())->activeViewTransitionCapturedDocumentElement()) {
            if (WeakPtr viewTransitionContainingBlock = m_owningLayer->renderer().view().viewTransitionContainingBlock(); viewTransitionContainingBlock && viewTransitionContainingBlock->hasLayer() && viewTransitionContainingBlock->layer()->backing())
                return viewTransitionContainingBlock->layer()->backing()->childForSuperlayers();
        }
    }
    return childForSuperlayersExcludingViewTransitions();
}

GraphicsLayer* RenderLayerBacking::childForSuperlayersExcludingViewTransitions() const
{
    if (m_transformFlatteningLayer)
        return m_transformFlatteningLayer.get();

    if (m_ancestorClippingStack)
        return m_ancestorClippingStack->firstLayer();

    if (auto* viewportConstrainedLayer = viewportClippingOrAnchorLayer())
        return viewportConstrainedLayer;

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    if (m_systemPreviewWrapperLayer)
        return m_systemPreviewWrapperLayer.get();
#endif

    if (m_contentsContainmentLayer)
        return m_contentsContainmentLayer.get();

    return m_graphicsLayer.get();
}

LayoutSize RenderLayerBacking::offsetRelativeToRendererOriginForDescendantLayers() const
{
    if (m_scrolledContentsLayer)
        return toLayoutSize(scrollContainerLayerBox(protect(downcast<RenderBox>(renderer()))).location());

    if (hasClippingLayer())
        return toLayoutSize(clippingLayerBox(protect(renderer())).location());

    return { };
}

bool RenderLayerBacking::paintsIntoWindow() const
{
#if USE(COORDINATED_GRAPHICS)
        return false;
#endif

    if (m_isFrameLayerWithTiledBacking)
        return false;

    if (m_owningLayer->isRenderViewLayer()) {
#if PLATFORM(IOS_FAMILY) || USE(COORDINATED_GRAPHICS)
        if (compositor().inForcedCompositingMode())
            return false;
#endif

        // Site-isolated root frames don't have a window to paint into.
        if (m_isRootFrameRenderViewLayer && !m_isMainFrameRenderViewLayer)
            return false;

        return compositor().rootLayerAttachment() != RenderLayerCompositor::RootLayerAttachedViaEnclosingFrame;
    }
    
    return false;
}

void RenderLayerBacking::setRequiresOwnBackingStore(bool requiresOwnBacking)
{
    if (requiresOwnBacking == m_requiresOwnBackingStore)
        return;

    m_requiresOwnBackingStore = requiresOwnBacking;

    // This affects the answer to paintsIntoCompositedAncestor(), which in turn affects
    // cached clip rects, so we have to notify the layer.
    CheckedRef owningLayer = *m_owningLayer;
    owningLayer->compositingStatusChanged(LayoutUpToDate::Yes);

    protect(owningLayer->compositor())->repaintInCompositedAncestor(owningLayer, compositedBounds());

    // This change can make m_owningLayer start or stop being a segment anchor in its enclosing SVG
    // container, so re-run that container's segmentation.
    owningLayer->invalidateEnclosingSVGContainerSegmentation();

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (!requiresOwnBacking)
        clearInteractionRegions();
#endif
}

void RenderLayerBacking::setContentsNeedDisplay(GraphicsLayer::ShouldClipToLayer shouldClip)
{
    ASSERT(!paintsIntoCompositedAncestor());

    CheckedRef owningLayer = *m_owningLayer;
    protect(compositor())->repaintBackdropFilters(owningLayer);

    // Use the repaint as a trigger to re-evaluate direct compositing (which is never used on the root layer).
    if (!owningLayer->isRenderViewLayer())
        owningLayer->setNeedsCompositingConfigurationUpdate();

    owningLayer->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::Paint);

#if ENABLE(ADAPTIVE_DARK_MODE)
    // Without a controller no pass has run yet, and the first one will cover this repaint anyway.
    if (CheckedPtr controller = renderer().document().axCustomColorModeControllerIfExists())
        controller->setNeedsTextBackdropUpdate();
#endif

    CheckedRef frameView = renderer().view().frameView();
    if (m_isMainFrameRenderViewLayer && frameView->isTrackingRepaints())
        frameView->addTrackedRepaintRect(owningLayer->absoluteBoundingBoxForPainting());

    if (m_graphicsLayer && m_graphicsLayer->drawsContent()) {
        // By default, setNeedsDisplay will clip to the size of the GraphicsLayer, which does not include margin tiles.
        // So if the TiledBacking has a margin that needs to be invalidated, we need to send in a rect to setNeedsDisplayInRect
        // that is large enough to include the margin. TiledBacking::bounds() includes the margin.
        CheckedPtr tiledBacking = this->tiledBacking();
        FloatRect rectToRepaint = tiledBacking ? tiledBacking->bounds() : FloatRect(FloatPoint(0, 0), m_graphicsLayer->size());
        protect(m_graphicsLayer)->setNeedsDisplayInRect(rectToRepaint, shouldClip);
    }

    if (m_foregroundLayer && m_foregroundLayer->drawsContent())
        protect(m_foregroundLayer)->setNeedsDisplay();

    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        if (segmentLayer.drawsContent())
            segmentLayer.setNeedsDisplay();
    });

    if (m_backgroundLayer && m_backgroundLayer->drawsContent())
        protect(m_backgroundLayer)->setNeedsDisplay();

    if (m_maskLayer && m_maskLayer->drawsContent())
        protect(m_maskLayer)->setNeedsDisplay();

    if (m_scrolledContentsLayer && m_scrolledContentsLayer->drawsContent())
        protect(m_scrolledContentsLayer)->setNeedsDisplay();

    setNeedsFixedContainerEdgesUpdateIfNeeded();
}

// r is in the coordinate space of the layer's render object
void RenderLayerBacking::setContentsNeedDisplayInRect(const LayoutRect& r, GraphicsLayer::ShouldClipToLayer shouldClip)
{
    ASSERT(!paintsIntoCompositedAncestor());

    protect(compositor())->repaintBackdropFilters(protect(*m_owningLayer), r);

    // Use the repaint as a trigger to re-evaluate direct compositing (which is never used on the root layer).
    if (!m_owningLayer->isRenderViewLayer())
        m_owningLayer->setNeedsCompositingConfigurationUpdate();

    protect(*m_owningLayer)->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::Paint);

#if ENABLE(ADAPTIVE_DARK_MODE)
    // Without a controller no pass has run yet, and the first one will cover this repaint anyway.
    if (CheckedPtr controller = renderer().document().axCustomColorModeControllerIfExists())
        controller->setNeedsTextBackdropUpdate();
#endif

    FloatRect pixelSnappedRectForPainting = snapRectToDevicePixelsIfNeeded(r, renderer());
    CheckedRef frameView = renderer().view().frameView();
    if (m_isMainFrameRenderViewLayer && frameView->isTrackingRepaints())
        frameView->addTrackedRepaintRect(pixelSnappedRectForPainting);

    if (m_graphicsLayer && m_graphicsLayer->drawsContent()) {
        FloatRect layerDirtyRect = pixelSnappedRectForPainting;
        layerDirtyRect.move(-m_graphicsLayer->offsetFromRenderer() - m_subpixelOffsetFromRenderer);
        protect(m_graphicsLayer)->setNeedsDisplayInRect(layerDirtyRect, shouldClip);
    }

    if (m_foregroundLayer && m_foregroundLayer->drawsContent()) {
        FloatRect layerDirtyRect = pixelSnappedRectForPainting;
        layerDirtyRect.move(-m_foregroundLayer->offsetFromRenderer() - m_subpixelOffsetFromRenderer);
        protect(m_foregroundLayer)->setNeedsDisplayInRect(layerDirtyRect, shouldClip);
    }

    setSVGSegmentLayersNeedDisplayInRect(pixelSnappedRectForPainting, shouldClip);

    // FIXME: need to split out repaints for the background.
    if (m_backgroundLayer && m_backgroundLayer->drawsContent()) {
        FloatRect layerDirtyRect = pixelSnappedRectForPainting;
        layerDirtyRect.move(-m_backgroundLayer->offsetFromRenderer() - m_subpixelOffsetFromRenderer);
        protect(m_backgroundLayer)->setNeedsDisplayInRect(layerDirtyRect, shouldClip);
    }

    if (m_maskLayer && m_maskLayer->drawsContent()) {
        FloatRect layerDirtyRect = pixelSnappedRectForPainting;
        layerDirtyRect.move(-m_maskLayer->offsetFromRenderer() - m_subpixelOffsetFromRenderer);
        protect(m_maskLayer)->setNeedsDisplayInRect(layerDirtyRect, shouldClip);
    }

    if (m_scrolledContentsLayer && m_scrolledContentsLayer->drawsContent()) {
        FloatRect layerDirtyRect = pixelSnappedRectForPainting;
        ScrollOffset scrollOffset;
        if (CheckedPtr scrollableArea = m_owningLayer->scrollableArea())
            scrollOffset = scrollableArea->scrollOffset();
        layerDirtyRect.move(-m_scrolledContentsLayer->offsetFromRenderer() + toLayoutSize(scrollOffset) - m_subpixelOffsetFromRenderer);
        protect(m_scrolledContentsLayer)->setNeedsDisplayInRect(layerDirtyRect, shouldClip);
    }

    setNeedsFixedContainerEdgesUpdateIfNeeded();
}

void RenderLayerBacking::paintIntoLayer(const GraphicsLayer* graphicsLayer, GraphicsContext& context,
    const IntRect& paintDirtyRect, // In the coords of rootLayer.
    OptionSet<PaintBehavior> paintBehavior, RegionContext* regionContext)
{
    if ((paintsIntoWindow() || paintsIntoCompositedAncestor()) && graphicsLayer->paintingPhase() != OptionSet<GraphicsLayerPaintingPhase>(GraphicsLayerPaintingPhase::ChildClippingMask)) {
#if !PLATFORM(IOS_FAMILY) && !OS(WINDOWS)
        // FIXME: Looks like the CALayer tree is out of sync with the GraphicsLayer heirarchy
        // when pages are restored from the BackForwardCache.
        // <rdar://problem/8712587> ASSERT: When Going Back to Page with Plugins in BackForwardCache
        ASSERT_NOT_REACHED();
#endif
        return;
    }
    auto paintFlags = paintFlagsForLayer(*graphicsLayer);

    if (is<EventRegionContext>(regionContext))
        paintFlags.add(RenderLayer::PaintLayerFlag::CollectingEventRegion);

    RenderObject::SetLayoutNeededForbiddenScope forbidSetNeedsLayout(renderer());

    Paint::SelectionFillTracker selectionFillTracker;
    auto paintOneLayer = [&](RenderLayer& layer, OptionSet<RenderLayer::PaintLayerFlag> paintFlags) {
        LocalFrameView::PaintingState paintingState;
        if (!regionContext) {
            InspectorInstrumentation::willPaint(layer.renderer());

            if (layer.isRenderViewLayer())
                protect(renderer().view().frameView())->willPaintContents(context, paintDirtyRect, paintingState, regionContext);
        }

        RenderLayer::LayerPaintingInfo paintingInfo(m_owningLayer.get(), paintDirtyRect, paintBehavior, -m_subpixelOffsetFromRenderer);
        paintingInfo.regionContext = regionContext;
        if (renderer().pageSettings().selectionPaintWithoutOverlapEnabled && renderer().view().selection().start())
            paintingInfo.selectionFillTracker = &selectionFillTracker;

        if (&layer == m_owningLayer.get()) {
            // Limit the owning SVG layer's DOM-order child walk to the part of the flat list this GraphicsLayer
            // owns: the primary segment for the primary layer, the matching segment for each overlay. std::nullopt (no segments)
            // leaves the common path unchanged. Only m_owningLayer has a flat list.
            auto svgPaintOrderItemRange = svgSegmentRangeForGraphicsLayer(*graphicsLayer);
            {
                bool shouldResetCompositeMode = false;
                if (m_shouldPaintUsingCompositeCopy && context.compositeMode() == CompositeMode { CompositeOperator::SourceOver, BlendMode::Normal }) {
                    context.setCompositeMode({ CompositeOperator::Copy, BlendMode::Normal });
                    shouldResetCompositeMode = true;
                }
                layer.paintLayerContents(context, paintingInfo, paintFlags, svgPaintOrderItemRange);
                if (shouldResetCompositeMode)
                    context.setCompositeMode({ CompositeOperator::SourceOver, BlendMode::Normal });
            }
            CheckedPtr scrollableArea = layer.scrollableArea();
            if (scrollableArea && scrollableArea->containsDirtyOverlayScrollbars() && !regionContext)
                layer.paintLayerContents(context, paintingInfo, paintFlags | RenderLayer::PaintLayerFlag::PaintingOverlayScrollbars, svgPaintOrderItemRange);
        } else
            layer.paintLayerWithEffects(context, paintingInfo, paintFlags);

        if (!regionContext) {
            if (layer.isRenderViewLayer())
                protect(renderer().view().frameView())->didPaintContents(context, paintDirtyRect, paintingState);

            InspectorInstrumentation::didPaint(layer.renderer(), paintDirtyRect);
        }

        ASSERT(!m_owningLayer->m_usedTransparency);
    };

    paintOneLayer(protect(*m_owningLayer), paintFlags);
    
    // FIXME: Need to check m_foregroundLayer, masking etc. webkit.org/b/197565.
    RefPtr<GraphicsLayer> destinationForSharingLayers = m_scrolledContentsLayer ? m_scrolledContentsLayer.get() : m_graphicsLayer.get();

    if (graphicsLayer == destinationForSharingLayers) {
        OptionSet<RenderLayer::PaintLayerFlag> sharingLayerPaintFlags = {
            RenderLayer::PaintLayerFlag::PaintingCompositingBackgroundPhase,
            RenderLayer::PaintLayerFlag::PaintingCompositingForegroundPhase
        };

        if (graphicsLayer->paintingPhase().contains(GraphicsLayerPaintingPhase::OverflowContents))
            sharingLayerPaintFlags.add(RenderLayer::PaintLayerFlag::PaintingOverflowContents);

        if (is<EventRegionContext>(regionContext))
            sharingLayerPaintFlags.add(RenderLayer::PaintLayerFlag::CollectingEventRegion);

        for (CheckedRef layer : m_backingSharingLayers | dereferenceView)
            paintOneLayer(layer, sharingLayerPaintFlags);
    }

    if (!regionContext)
        protect(compositor())->didPaintBacking(this);
}

OptionSet<RenderLayer::PaintLayerFlag> RenderLayerBacking::paintFlagsForLayer(const GraphicsLayer& graphicsLayer) const
{
    OptionSet<RenderLayer::PaintLayerFlag> paintFlags;

    auto paintingPhase = graphicsLayer.paintingPhase();
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::Background))
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingCompositingBackgroundPhase);
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::Foreground))
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingCompositingForegroundPhase);
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::Mask))
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingCompositingMaskPhase);
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::ClipPath))
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingCompositingClipPathPhase);
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::ChildClippingMask))
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingChildClippingMaskPhase);
    if (paintingPhase.contains(GraphicsLayerPaintingPhase::OverflowContents))
        paintFlags.add({ RenderLayer::PaintLayerFlag::PaintingOverflowContents, RenderLayer::PaintLayerFlag::PaintingOverflowContentsRoot });

    if (paintingPhase.contains(GraphicsLayerPaintingPhase::CompositedScroll)) {
        if (&graphicsLayer == m_graphicsLayer.get())
            paintFlags.add(RenderLayer::PaintLayerFlag::PaintingOverflowContainer);
    }

    if (&graphicsLayer == m_backgroundLayer.get() && m_backgroundLayerPaintsFixedRootBackground)
        paintFlags.add({ RenderLayer::PaintLayerFlag::PaintingRootBackgroundOnly, RenderLayer::PaintLayerFlag::PaintingCompositingForegroundPhase }); // Need PaintLayerFlag::PaintingCompositingForegroundPhase to walk child layers.
    else if (compositor().fixedRootBackgroundLayer())
        paintFlags.add(RenderLayer::PaintLayerFlag::PaintingSkipRootBackground);

    return paintFlags;
}

#if ENABLE(TOUCH_ACTION_REGIONS) || ENABLE(WHEEL_EVENT_REGIONS) || ENABLE(TOUCH_EVENT_REGIONS)
struct PatternDescription {
    ASCIILiteral name;
    FloatSize phase;
    SRGBA<uint8_t> fillColor;
};

static RefPtr<const Pattern> patternForDescription(PatternDescription description, FloatSize contentOffset, GraphicsContext& destContext)
{
    const FloatSize tileSize { 32, 18 };

    auto imageBuffer = destContext.createAlignedImageBuffer(tileSize);
    if (!imageBuffer)
        return nullptr;

    {
        GraphicsContext& imageContext = imageBuffer->context();

        FontCascadeDescription fontDescription;
        fontDescription.setOneFamily("Helvetica"_s);
        fontDescription.setComputedSize(10);
        fontDescription.setUsedSize(10);
        fontDescription.setWeight(FontSelectionValue(500));
        FontCascade font(WTF::move(fontDescription));
        font.update(nullptr);

        TextRun textRun = TextRun(StringView { description.name });
        imageContext.setFillColor(description.fillColor);

        constexpr float textGap = 4;
        constexpr float yOffset = 12;
        font.drawText(imageContext, textRun, { textGap, yOffset }, 0);
    }

    AffineTransform patternOffsetTransform;
    patternOffsetTransform.translate(contentOffset + description.phase);
    patternOffsetTransform.scale(1 / destContext.scaleFactor());

    RefPtr nativeImage = ImageBuffer::sinkIntoNativeImage(WTF::move(imageBuffer));
    if (!nativeImage)
        return nullptr;

    return Pattern::create(nativeImage.releaseNonNull(), { true, true, patternOffsetTransform });
};
#endif

#if ENABLE(TOUCH_ACTION_REGIONS)
static RefPtr<const Pattern> patternForTouchAction(TouchAction touchAction, FloatSize contentOffset, GraphicsContext& destContext)
{
    auto toIndex = [](TouchAction touchAction) -> unsigned {
        switch (touchAction) {
        case TouchAction::None:
            return 1;
        case TouchAction::Manipulation:
            return 2;
        case TouchAction::PanX:
            return 3;
        case TouchAction::PanY:
            return 4;
        case TouchAction::PinchZoom:
            return 5;
        case TouchAction::Auto:
            break;
        }
        return 0;
    };

    constexpr auto fillColor = Color::black.colorWithAlphaByte(128);

    static const std::array patternDescriptions {
        PatternDescription { "auto"_s, { }, fillColor },
        PatternDescription { "none"_s, { }, fillColor },
        PatternDescription { "manip"_s, { }, fillColor },
        PatternDescription { "pan-x"_s, { }, fillColor },
        PatternDescription { "pan-y"_s, { 0, 9 }, fillColor },
        PatternDescription { "p-z"_s, { 16, 4.5 }, fillColor },
    };
    
    auto actionIndex = toIndex(touchAction);
    if (!actionIndex || actionIndex >= patternDescriptions.size())
        return nullptr;

    return patternForDescription(patternDescriptions[actionIndex], contentOffset, destContext);
}
#endif

#if ENABLE(WHEEL_EVENT_REGIONS) || ENABLE(TOUCH_EVENT_REGIONS)
static RefPtr<const Pattern> patternForEventListenerRegionType(EventListenerRegionType type, FloatSize contentOffset, GraphicsContext& destContext)
{
    auto patternAndPhase = [&]() -> PatternDescription {
        switch (type) {
        case EventListenerRegionType::Wheel:
            return { "wheel"_s, { }, Color::darkGreen.colorWithAlphaByte(128) };
        case EventListenerRegionType::NonPassiveWheel:
            return { "sync"_s, { 0, 9 }, SRGBA<uint8_t> { 200, 0, 0, 128 } };
        case EventListenerRegionType::MouseClick:
            break;
        case EventListenerRegionType::TouchStart:
        case EventListenerRegionType::TouchMove:
        case EventListenerRegionType::TouchEnd:
        case EventListenerRegionType::TouchForceChange:
        case EventListenerRegionType::TouchCancel:
            return { "touch"_s, { }, Color::gray.colorWithAlphaByte(128) };
        case EventListenerRegionType::NonPassiveTouchStart:
        case EventListenerRegionType::NonPassiveTouchEnd:
        case EventListenerRegionType::NonPassiveTouchMove:
        case EventListenerRegionType::NonPassiveTouchForceChange:
            return { "sync touch"_s, { 0, 9 }, SRGBA<uint8_t> { 200, 200, 0, 128 } };
        case EventListenerRegionType::PointerDown:
        case EventListenerRegionType::PointerEnter:
        case EventListenerRegionType::PointerLeave:
        case EventListenerRegionType::PointerMove:
        case EventListenerRegionType::PointerOut:
        case EventListenerRegionType::PointerOver:
        case EventListenerRegionType::PointerUp:
            return { "pointer"_s, { }, Color::gray.colorWithAlphaByte(128) };
        case EventListenerRegionType::NonPassivePointerDown:
        case EventListenerRegionType::NonPassivePointerEnter:
        case EventListenerRegionType::NonPassivePointerLeave:
        case EventListenerRegionType::NonPassivePointerMove:
        case EventListenerRegionType::NonPassivePointerOut:
        case EventListenerRegionType::NonPassivePointerOver:
        case EventListenerRegionType::NonPassivePointerUp:
            return { "sync pointer"_s, { 0, 9 }, SRGBA<uint8_t> { 200, 200, 0, 128 } };
        case EventListenerRegionType::GestureChange:
        case EventListenerRegionType::GestureEnd:
        case EventListenerRegionType::GestureStart:
            return { "gesture"_s, { }, Color::lightGray.colorWithAlphaByte(128) };
        case EventListenerRegionType::NonPassiveGestureChange:
        case EventListenerRegionType::NonPassiveGestureEnd:
        case EventListenerRegionType::NonPassiveGestureStart:
            return { "sync gesture"_s, { 0, 9 }, SRGBA<uint8_t> { 200, 200, 0, 128 } };
        default:
            return { ""_s, { }, Color::black };
        }
        ASSERT_NOT_REACHED();
        return { ""_s, { }, Color::black };
    }();

    return patternForDescription(patternAndPhase, contentOffset, destContext);
}
#endif

void RenderLayerBacking::paintDebugOverlays(const GraphicsLayer* graphicsLayer, GraphicsContext& context)
{
    auto& eventRegion = graphicsLayer->eventRegion();
    if (eventRegion.isEmpty())
        return;

    GraphicsContextStateSaver stateSaver(context);

    // The region is offset by offsetFromRenderer() so undo that.
    auto contentOffset = roundedIntSize(graphicsLayer->offsetFromRenderer());
    context.translate(contentOffset);

    auto visibleDebugOverlayRegions = OptionSet<DebugOverlayRegions>::fromRaw(renderer().settings().visibleDebugOverlayRegions());
    if (visibleDebugOverlayRegions.containsAny({ DebugOverlayRegions::TouchActionRegion, DebugOverlayRegions::WheelEventHandlerRegion })) {
        constexpr auto regionColor = Color::blue.colorWithAlphaByte(50);
        context.setFillColor(regionColor);
        for (auto rect : eventRegion.region().rects())
            context.fillRect(rect);
    }

    if (visibleDebugOverlayRegions.contains(DebugOverlayRegions::TouchEventRegion)) {
        static constexpr auto regionColor = Color::red.colorWithAlphaByte(50);
        context.setFillColor(regionColor);
        for (auto rect : eventRegion.region().rects())
            context.fillRect(rect);
    }

#if ENABLE(TOUCH_ACTION_REGIONS)
    if (visibleDebugOverlayRegions.contains(DebugOverlayRegions::TouchActionRegion)) {
        constexpr std::array touchActionList {
            TouchAction::None,
            TouchAction::Manipulation,
            TouchAction::PanX,
            TouchAction::PanY,
            TouchAction::PinchZoom,
        };

        for (auto action : touchActionList) {
            auto* actionRegion = graphicsLayer->eventRegion().regionForTouchAction(action);
            if (!actionRegion)
                continue;

            auto fillPattern = patternForTouchAction(action, contentOffsetInCompositingLayer(), context);
            if (!fillPattern)
                continue;

            context.setFillPattern(fillPattern.releaseNonNull());
            for (auto rect : actionRegion->rects())
                context.fillRect(rect);
        }
    }
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
    if (visibleDebugOverlayRegions.contains(DebugOverlayRegions::WheelEventHandlerRegion)) {
        for (auto type : { EventListenerRegionType::Wheel, EventListenerRegionType::NonPassiveWheel }) {
            auto fillPattern = patternForEventListenerRegionType(type, graphicsLayer->offsetFromRenderer(), context);
            if (!fillPattern)
                continue;

            context.setFillPattern(fillPattern.releaseNonNull());

            auto& region = graphicsLayer->eventRegion().eventListenerRegionForType(type);
            for (auto rect : region.rects())
                context.fillRect(rect);
        }
    }
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
    if (visibleDebugOverlayRegions.contains(DebugOverlayRegions::TouchEventRegion)) {
        const auto& touchEventRegion = graphicsLayer->eventRegion().touchEventListenerRegion();

        if (!touchEventRegion.asynchronousDispatchRegion.isEmpty()) {
            if (RefPtr fillPattern = patternForEventListenerRegionType(EventListenerRegionType::TouchStart, graphicsLayer->offsetFromRenderer(), context)) {
                context.setFillPattern(fillPattern.releaseNonNull());
                for (auto rect : touchEventRegion.asynchronousDispatchRegion.rects())
                    context.fillRect(rect);
            }
        }

        for (const auto& [eventType, region] : touchEventRegion.eventSpecificSynchronousDispatchRegions) {
            if (region.isEmpty())
                continue;

            EventListenerRegionType regionType;
            switch (eventType) {
            case EventTrackingRegionsEventType::Touchstart:
                regionType = EventListenerRegionType::NonPassiveTouchStart;
                break;
            case EventTrackingRegionsEventType::Touchend:
                regionType = EventListenerRegionType::NonPassiveTouchEnd;
                break;
            case EventTrackingRegionsEventType::Touchmove:
                regionType = EventListenerRegionType::NonPassiveTouchMove;
                break;
            case EventTrackingRegionsEventType::Touchforcechange:
                regionType = EventListenerRegionType::NonPassiveTouchForceChange;
                break;
            default:
                continue;
            }

            if (RefPtr fillPattern = patternForEventListenerRegionType(regionType, graphicsLayer->offsetFromRenderer(), context)) {
                context.setFillPattern(fillPattern.releaseNonNull());
                for (auto rect : region.rects())
                    context.fillRect(rect);
            }
        }
    }
#endif

#if ENABLE(EDITABLE_REGION)
    if (visibleDebugOverlayRegions.contains(DebugOverlayRegions::EditableElementRegion)) {
        context.setFillColor(SRGBA<uint8_t> { 128, 0, 128, 50 });
        for (auto rect : eventRegion.rectsForEditableElements())
            context.fillRect(rect);
    }
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (DebugPageOverlays::shouldPaintOverlayIntoLayerForRegionType(renderer().page(), DebugPageOverlays::RegionType::InteractionRegion)) {
        context.setStrokeThickness(1);

        for (const auto& region : eventRegion.interactionRegions()) {
            if (region.type == InteractionRegion::Type::Occlusion)
                context.setStrokeColor(Color::red);
            else
                context.setStrokeColor(Color::green);
            
            auto rect = region.rectInLayerCoordinates;
            Path path;
            path.addRoundedRect(rect, { region.cornerRadius, region.cornerRadius });
            context.strokePath(path);
        }
    }
#endif
}

// Up-call from compositing layer drawing callback.
void RenderLayerBacking::paintContents(const GraphicsLayer& graphicsLayer, GraphicsContext& context, const FloatRect& clip, OptionSet<GraphicsLayerPaintBehavior> layerPaintBehavior)
{
#ifndef NDEBUG
    renderer().page().setIsPainting(true);
#endif

#if PLATFORM(MAC)
    LocalDefaultSystemAppearance localAppearance(protect(renderer())->useDarkAppearance());
#endif

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (layerPaintBehavior.contains(GraphicsLayerPaintBehavior::TonemapHDRToDisplayHeadroom))
        context.setMaxEDRHeadroom(m_owningLayer->page().displayEDRHeadroom());
    else
        context.setMaxEDRHeadroom(std::nullopt);
#endif

    // The dirtyRect is in the coords of the painting root.
    FloatRect adjustedClipRect = clip;
    adjustedClipRect.move(m_subpixelOffsetFromRenderer);
    IntRect dirtyRect = enclosingIntRect(adjustedClipRect);

    if (!layerPaintBehavior.contains(GraphicsLayerPaintBehavior::ForceSynchronousImageDecode)) {
        if (!graphicsLayer.repaintCount())
            layerPaintBehavior.add(GraphicsLayerPaintBehavior::DefaultAsynchronousImageDecode);
    }

    if (&graphicsLayer == m_graphicsLayer.get()
        || &graphicsLayer == m_foregroundLayer.get()
        || &graphicsLayer == m_backgroundLayer.get()
        || &graphicsLayer == m_maskLayer.get()
        || &graphicsLayer == m_scrolledContentsLayer.get()
        || svgSegmentRangeForGraphicsLayer(graphicsLayer)) {

        if (!graphicsLayer.paintingPhase().contains(GraphicsLayerPaintingPhase::OverflowContents))
            dirtyRect.intersect(enclosingIntRect(compositedBoundsIncludingMargin()));

        // We have to use the same root as for hit testing, because both methods can compute and cache clipRects.
        OptionSet<PaintBehavior> behavior = PaintBehavior::Normal;
        if (layerPaintBehavior.contains(GraphicsLayerPaintBehavior::ForceSynchronousImageDecode))
            behavior.add(PaintBehavior::ForceSynchronousImageDecode);
        else if (layerPaintBehavior.contains(GraphicsLayerPaintBehavior::DefaultAsynchronousImageDecode))
            behavior.add(PaintBehavior::DefaultAsynchronousImageDecode);

#if HAVE(SUPPORT_HDR_DISPLAY)
        if (graphicsLayer.drawsHDRContent())
            behavior.add(PaintBehavior::DrawsHDRContent);
#endif

        paintIntoLayer(&graphicsLayer, context, dirtyRect, behavior);

#if ENABLE(SPATIAL_PORTAL)
        if (&graphicsLayer == m_graphicsLayer.get() || &graphicsLayer == m_foregroundLayer.get()) {
            if (CheckedPtr controller = promotedChildPortalController())
                controller->promotedChildDidPaint();
        }
#endif

        auto visibleDebugOverlayRegions = OptionSet<DebugOverlayRegions>::fromRaw(renderer().settings().visibleDebugOverlayRegions());

        if (visibleDebugOverlayRegions.containsAny({ DebugOverlayRegions::TouchActionRegion, DebugOverlayRegions::TouchEventRegion, DebugOverlayRegions::EditableElementRegion, DebugOverlayRegions::WheelEventHandlerRegion, DebugOverlayRegions::InteractionRegion }))
            paintDebugOverlays(&graphicsLayer, context);

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    } else if (&graphicsLayer == m_systemPreviewBadgeLayer.get()) {
        paintSystemPreviewBadgeLayer(context, clip);
#endif
    } else if (&graphicsLayer == layerForHorizontalScrollbar()) {
        if (m_owningLayer->hasVisibleContent()) {
            CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
            ASSERT(scrollableArea);

            paintScrollbar(protect(scrollableArea->horizontalScrollbar()).get(), context, dirtyRect);
        }
    } else if (&graphicsLayer == layerForVerticalScrollbar()) {
        if (m_owningLayer->hasVisibleContent()) {
            CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
            ASSERT(scrollableArea);

            paintScrollbar(protect(scrollableArea->verticalScrollbar()).get(), context, dirtyRect);
        }
    } else if (&graphicsLayer == layerForScrollCorner()) {
        CheckedPtr scrollableArea = m_owningLayer->scrollableArea();
        ASSERT(scrollableArea);

        auto controlsRects = scrollableArea->overflowControlsRects();
        auto cornerRect = controlsRects.scrollCornerOrResizerRect();
        GraphicsContextStateSaver stateSaver(context);
        context.translate(-cornerRect.location());
        LayoutRect transformedClip = LayoutRect(clip);
        transformedClip.moveBy(cornerRect.location());

        scrollableArea->paintScrollCorner(context, IntPoint(), controlsRects.scrollCorner, snappedIntRect(transformedClip));
        scrollableArea->paintResizer(context, IntPoint(), controlsRects.resizer, transformedClip);
    }
#ifndef NDEBUG
    renderer().page().setIsPainting(false);
#endif
#if HAVE(SUPPORT_HDR_DISPLAY)
    context.setMaxEDRHeadroom(std::nullopt);
#endif
}

float RenderLayerBacking::pageScaleFactor() const
{
    return compositor().pageScaleFactor();
}

float RenderLayerBacking::zoomedOutPageScaleFactor() const
{
    return protect(compositor())->zoomedOutPageScaleFactor();
}

bool RenderLayerBacking::delegatesScaling() const
{
    return compositor().delegatesScaling();
}

FloatSize RenderLayerBacking::enclosingFrameViewVisibleSize() const
{
    return protect(compositor())->enclosingFrameViewVisibleSize();
}

float RenderLayerBacking::deviceScaleFactor() const
{
    return compositor().deviceScaleFactor();
}

float RenderLayerBacking::pixelSnappingScaleFactor() const
{
    return renderer().documentState().pixelSnappingScaleFactor;
}

float RenderLayerBacking::contentsScaleMultiplierForNewTiles(const GraphicsLayer* layer) const
{
    return protect(compositor())->contentsScaleMultiplierForNewTiles(layer);
}

bool RenderLayerBacking::paintsOpaquelyAtNonIntegralScales(const GraphicsLayer*) const
{
    return m_isMainFrameRenderViewLayer;
}

void RenderLayerBacking::didChangePlatformLayerForLayer(const GraphicsLayer* layer)
{
    if (RefPtr clipEscapeLayer = m_clipEscapeLayer; clipEscapeLayer && layer == clipEscapeLayer->portalSourceLayer())
        clipEscapeLayer->portalSourcePlatformLayerDidChange();

    protect(compositor())->didChangePlatformLayerForLayer(protect(*m_owningLayer), layer);
}

bool RenderLayerBacking::getCurrentTransform(const GraphicsLayer* graphicsLayer, TransformationMatrix& transform) const
{
    RefPtr transformedLayer = m_contentsContainmentLayer.get() ? m_contentsContainmentLayer.get() : m_graphicsLayer.get();
    if (graphicsLayer != transformedLayer)
        return false;

    if (m_owningLayer->isTransformed()) {
        transform = protect(*m_owningLayer)->currentTransform(Style::TransformResolver::individualTransformOperations);
        return true;
    }
    return false;
}

bool RenderLayerBacking::isFlushingLayers() const
{
    return static_cast<GraphicsLayerClient&>(compositor()).isFlushingLayers();
}

bool RenderLayerBacking::isTrackingRepaints() const
{
    return static_cast<GraphicsLayerClient&>(compositor()).isTrackingRepaints();
}

bool RenderLayerBacking::shouldSkipLayerInDump(const GraphicsLayer* layer, OptionSet<LayerTreeAsTextOptions> options) const
{
    if (options & LayerTreeAsTextOptions::Debug)
        return false;

    // Skip the root tile cache's flattening layer.
    return m_isMainFrameRenderViewLayer && layer && layer == m_childContainmentLayer.get();
}

bool RenderLayerBacking::shouldDumpPropertyForLayer(const GraphicsLayer* layer, ASCIILiteral propertyName, OptionSet<LayerTreeAsTextOptions> options) const
{
    // For backwards compatibility with WebKit1 and other platforms,
    // skip some properties on the root tile cache.
    if (m_isMainFrameRenderViewLayer && layer == m_graphicsLayer.get() && !(options & LayerTreeAsTextOptions::IncludeRootLayerProperties)) {
        if (propertyName == "drawsContent"_s)
            return false;

        // Background color could be of interest to tests or other dumpers if it's non-white.
        if (propertyName == "backgroundColor"_s && Color::isWhiteColor(layer->backgroundColor()))
            return false;

        // The root tile cache's repaints will show up at the top with FrameView's,
        // so don't dump them twice.
        if (propertyName == "repaintRects"_s)
            return false;
    }

    if (m_owningLayer->isRenderViewLayer() && (layer == m_graphicsLayer || layer == m_contentsContainmentLayer)) {
        if (propertyName == "anchorPoint"_s)
            return layer->anchorPoint() != FloatPoint3D { };

        return true;
    }

    if (propertyName == "anchorPoint"_s)
        return layer->anchorPoint() != FloatPoint3D(0.5f, 0.5f, 0);

    return true;
}

bool RenderLayerBacking::shouldAggressivelyRetainTiles(const GraphicsLayer*) const
{
    // Only the main frame TileController has enough information about in-window state to
    // correctly implement aggressive tile retention.
    if (!m_isMainFrameRenderViewLayer)
        return false;

    return renderer().settings().aggressiveTileRetentionEnabled();
}

bool RenderLayerBacking::shouldTemporarilyRetainTileCohorts(const GraphicsLayer*) const
{
    return renderer().settings().temporaryTileCohortRetentionEnabled();
}

bool RenderLayerBacking::useGiantTiles() const
{
    return renderer().settings().useGiantTiles();
}

bool RenderLayerBacking::cssUnprefixedBackdropFilterEnabled() const
{
    return renderer().settings().cssUnprefixedBackdropFilterEnabled();
}

#if ENABLE(SPATIAL_SCENE_SELECTION)
bool RenderLayerBacking::prefersSpatialSceneLayer() const
{
    return renderer().style().prefersSpatialSceneLayer();
}
#endif

void RenderLayerBacking::logFilledVisibleFreshTile(unsigned blankPixelCount)
{
    if (auto* loggingClient = renderer().page().performanceLoggingClient())
        loggingClient->logScrollingEvent(PerformanceLoggingClient::ScrollingEvent::FilledTile, MonotonicTime::now(), blankPixelCount);
}

#ifndef NDEBUG
void RenderLayerBacking::verifyNotPainting()
{
    ASSERT(!renderer().page().isPainting());
}
#endif

bool RenderLayerBacking::startAnimation(double timeOffset, const GraphicsLayerAnimation& animation, const BlendingKeyframes& keyframes, const IntOutsets& filterAnimationOutsets)
{
    if (renderer().capturedInViewTransition())
        return false;

    bool shouldApplyAnimationsToTargetRenderer = renderer().isRenderBox() || renderer().isSVGLayerAwareRenderer();

    bool hasOpacity = keyframes.containsProperty(CSSPropertyID::Opacity);
    bool hasRotate = shouldApplyAnimationsToTargetRenderer && keyframes.containsProperty(CSSPropertyID::Rotate);
    bool hasScale = shouldApplyAnimationsToTargetRenderer && keyframes.containsProperty(CSSPropertyID::Scale);
    bool hasTranslate = shouldApplyAnimationsToTargetRenderer && keyframes.containsProperty(CSSPropertyID::Translate);
    bool hasTransform = shouldApplyAnimationsToTargetRenderer && keyframes.containsProperty(CSSPropertyID::Transform);
    bool hasFilter = keyframes.containsProperty(CSSPropertyID::Filter);

    bool hasBackdropFilter = false;
    hasBackdropFilter = keyframes.containsProperty(CSSPropertyID::WebkitBackdropFilter) || keyframes.containsProperty(CSSPropertyID::BackdropFilter);

    if (!hasOpacity && !hasRotate && !hasScale && !hasTranslate && !hasTransform && !hasFilter && !hasBackdropFilter)
        return false;

    CheckedRef rendererStyle = renderer().style();
    auto referenceBoxRect = protect(renderer())->transformReferenceBoxRect(rendererStyle);
    if (!renderer().isSVGLayerAwareRenderer())
        referenceBoxRect = snappedIntRect(LayoutRect(referenceBoxRect));

    GraphicsLayerKeyframeValueList rotateVector(AnimatedProperty::Rotate);
    GraphicsLayerKeyframeValueList scaleVector(AnimatedProperty::Scale);
    GraphicsLayerKeyframeValueList translateVector(AnimatedProperty::Translate);
    GraphicsLayerKeyframeValueList transformVector(AnimatedProperty::Transform);
    GraphicsLayerKeyframeValueList opacityVector(AnimatedProperty::Opacity);
    GraphicsLayerKeyframeValueList filterVector(AnimatedProperty::Filter);
    GraphicsLayerKeyframeValueList backdropFilterVector(AnimatedProperty::WebkitBackdropFilter);

    for (auto& currentKeyframe : keyframes) {
        CheckedPtr keyframeStyle = currentKeyframe.style();
        if (!keyframeStyle)
            continue;

        auto zoom = keyframeStyle->usedZoomForLength();

        double offset = currentKeyframe.offset();
        RefPtr timingFunction = currentKeyframe.timingFunction();

        if (currentKeyframe.animatesProperty(CSSPropertyID::Rotate))
            rotateVector.insert(makeUnique<GraphicsLayerTransformAnimationValue>(offset, Style::toPlatform(keyframeStyle->rotate(), referenceBoxRect.size(), zoom).get(), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::Scale))
            scaleVector.insert(makeUnique<GraphicsLayerTransformAnimationValue>(offset, Style::toPlatform(keyframeStyle->scale(), referenceBoxRect.size(), zoom).get(), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::Translate))
            translateVector.insert(makeUnique<GraphicsLayerTransformAnimationValue>(offset, Style::toPlatform(keyframeStyle->translate(), referenceBoxRect.size(), zoom).get(), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::Transform))
            transformVector.insert(makeUnique<GraphicsLayerTransformAnimationValue>(offset, Style::toPlatform(keyframeStyle->transform(), referenceBoxRect.size(), zoom), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::Opacity))
            opacityVector.insert(makeUnique<GraphicsLayerFloatAnimationValue>(offset, Style::evaluate<float>(keyframeStyle->opacity()), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::Filter))
            filterVector.insert(makeUnique<GraphicsLayerFilterAnimationValue>(offset, Style::toPlatform(keyframeStyle->filter(), rendererStyle.get()), timingFunction));

        if (currentKeyframe.animatesProperty(CSSPropertyID::WebkitBackdropFilter) || currentKeyframe.animatesProperty(CSSPropertyID::BackdropFilter))
            backdropFilterVector.insert(makeUnique<GraphicsLayerFilterAnimationValue>(offset, Style::toPlatform(keyframeStyle->backdropFilter(), rendererStyle.get()), timingFunction));
    }

    bool didAnimate = false;
    RefPtr graphicsLayer = m_graphicsLayer;

    if (hasRotate && graphicsLayer->addAnimation(rotateVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    if (hasScale && graphicsLayer->addAnimation(scaleVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    if (hasTranslate && graphicsLayer->addAnimation(translateVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    if (hasTransform && graphicsLayer->addAnimation(transformVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    if (hasOpacity && graphicsLayer->addAnimation(opacityVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    bool didAnimateFilter = hasFilter && graphicsLayer->addAnimation(filterVector, &animation, keyframes.acceleratedAnimationName(), timeOffset);
    if (didAnimateFilter)
        didAnimate = true;

    if (hasBackdropFilter && graphicsLayer->addAnimation(backdropFilterVector, &animation, keyframes.acceleratedAnimationName(), timeOffset))
        didAnimate = true;

    if (didAnimate) {
        m_owningLayer->setNeedsPostLayoutCompositingUpdate();
        m_owningLayer->setNeedsCompositingGeometryUpdate();
    }

    if (didAnimateFilter && !filterAnimationOutsets.isZero()) {
        m_filterAnimationOutsetsByName.set(keyframes.acceleratedAnimationName(), filterAnimationOutsets);
        updateFilterAnimationOutsets();
    } else if (m_filterAnimationOutsetsByName.remove(keyframes.acceleratedAnimationName()))
        updateFilterAnimationOutsets();

    return didAnimate;
}

#if ENABLE(THREADED_ANIMATIONS)
const AcceleratedEffectStack* RenderLayerBacking::acceleratedEffectStack() const
{
    return m_graphicsLayer->acceleratedEffectStack();
}

void RenderLayerBacking::updateAcceleratedEffectsAndBaseValues(HashSet<Ref<AcceleratedTimeline>>& timelines)
{
    CheckedRef renderer = this->renderer();
    OptionSet<AcceleratedEffectProperty> disallowedAcceleratedProperties;

    auto rendererAllowsTransform = renderer->isRenderBox() || renderer->isSVGLayerAwareRenderer();
    if (!rendererAllowsTransform)
        disallowedAcceleratedProperties.add(transformRelatedAcceleratedProperties);

    auto target = Styleable::fromRenderer(renderer);
    ASSERT(target);

    bool hasEffectAffectingFilter = false;
    bool hasEffectAffectingBackdropFilter = false;
    auto borderBoxRect = snappedIntRect(m_owningLayer->rendererBorderBoxRect());

    CheckedPtr style = target->lastStyleChangeEventStyle();
    auto baseValues = [&]() -> AcceleratedEffectValues {
        if (style)
            return { *style, borderBoxRect, renderer.ptr() };
        return { };
    }();

    // We keep property sets to track all properties we've encountered as well as
    // those we know will interpolate (ie. the animation is in the "running" state).
    // We will use these to determine if there are non-interpolating animations
    // that we can disregard.
    OptionSet<AcceleratedEffectProperty> allAcceleratedProperties;
    OptionSet<AcceleratedEffectProperty> interpolatingProperties;

    // We keep another property set to track proeprties for which we have found an
    // interpolating effect that fully replaces any previous effect or base value.
    // The purpose of this property set is to not add any effect, running or otherwise,
    // that is fully replaced by effects higher up the effect stack, ensuring a minimal
    // amount of accelerated effects.
    OptionSet<AcceleratedEffectProperty> replacedAcceleratedProperties;

    AcceleratedEffects acceleratedEffects;
    Vector<std::pair<Ref<AcceleratedEffect>, Ref<KeyframeEffect>>> filterEffects;
    HashSet<Ref<AcceleratedTimeline>> effectTimelines;
    if (auto* effectStack = target->keyframeEffectStack()) {
        if (effectStack->allowsAcceleration()) {
            auto animatesWidth = effectStack->containsProperty(CSSPropertyID::Width);
            auto animatesHeight = effectStack->containsProperty(CSSPropertyID::Height);
            auto animatesOffsetPath = effectStack->containsProperty(CSSPropertyID::OffsetPath);

            // If offset-distance is a percentage or is calculated, we won't have the necessary
            // information in the remote layer tree to recompute it based on an animated offset-path.
            if (animatesOffsetPath && style->offsetDistance().isPercentOrCalculated())
                disallowedAcceleratedProperties.add(transformRelatedAcceleratedProperties);

            for (const auto& weakEffect : effectStack->sortedEffects() | std::views::reverse) {
                RefPtr effect = weakEffect;
                if (!effect || !effect->canHaveAcceleratedRepresentation() || !effect->canBeAccelerated())
                    continue;
                if (!disallowedAcceleratedProperties.containsAll(transformRelatedAcceleratedProperties)) {
                    if (animatesWidth || animatesHeight) {
                        auto& blendingKeyframes = effect->blendingKeyframes();
                        if ((animatesWidth && blendingKeyframes.hasWidthDependentTransform()) || (animatesHeight && blendingKeyframes.hasHeightDependentTransform()))
                            disallowedAcceleratedProperties.add(transformRelatedAcceleratedProperties);
                    }
                    if (animatesOffsetPath) {
                        auto& blendingKeyframes = effect->blendingKeyframes();
                        if (blendingKeyframes.animatesOffsetDistanceToPercentOrCalculated())
                            disallowedAcceleratedProperties.add(transformRelatedAcceleratedProperties);
                    }
                }
                Ref acceleratedEffect = effect->acceleratedRepresentation(borderBoxRect, baseValues, disallowedAcceleratedProperties);
                // FIXME: it feels like we should be able to assert here, or perhaps we could just fold this into the logic
                // to determine whether we have an interpolating effect.
                auto& acceleratedProperties = acceleratedEffect->animatedProperties();
                if (acceleratedProperties.isEmpty())
                    continue;
                // This effect is fully replaced by effects higher up the stack.
                if (replacedAcceleratedProperties.containsAll(acceleratedProperties))
                    continue;
                // Keep track of properties replaced by this effect.
                replacedAcceleratedProperties.add(acceleratedEffect->replacedProperties());
                // Keep track of this effect's properties in the list of all known properties.
                allAcceleratedProperties.add(acceleratedProperties);
                if (effect->isRunningAccelerated())
                    interpolatingProperties.add(acceleratedProperties);
                // We can only handle one effect in the stack targeting the filter and backdrop-filter properties
                // because of the complexities involved with possibly blending across multiple filter types. Since
                // this is bound to be rare, it's a lot easier to simply disallow acceleration in this case.
                if (acceleratedProperties.contains(AcceleratedEffectProperty::Filter)) {
                    if (hasEffectAffectingFilter)
                        disallowedAcceleratedProperties.add(AcceleratedEffectProperty::Filter);
                    hasEffectAffectingFilter = true;
                }
                if (acceleratedProperties.contains(AcceleratedEffectProperty::BackdropFilter)) {
                    if (hasEffectAffectingBackdropFilter)
                        disallowedAcceleratedProperties.add(AcceleratedEffectProperty::BackdropFilter);
                    hasEffectAffectingBackdropFilter = true;
                }
                if (acceleratedProperties.contains(AcceleratedEffectProperty::Filter))
                    filterEffects.append(std::pair { acceleratedEffect, Ref { *effect } });
                effectTimelines.add(Ref { *acceleratedEffect->timeline() });
                acceleratedEffects.append(WTF::move(acceleratedEffect));
            }
        }
    }

    // Effects were added in reverse, so we need to reverse the accelerated effects.
    acceleratedEffects.reverse();

    // Now let's prune any effect that only animates a non-interpolating property.
    auto nonInterpolatingProperties = allAcceleratedProperties ^ interpolatingProperties ^ disallowedAcceleratedProperties;
    if (!nonInterpolatingProperties.isEmpty()) {
        // Remove effects that are only animating non-interpolating properties and
        // re-populate the set of timelines from the remaining effects.
        acceleratedEffects.removeAllMatching([&](auto& acceleratedEffect) {
            return nonInterpolatingProperties.containsAll(acceleratedEffect->animatedProperties());
        });
        effectTimelines.clear();
        for (auto& acceleratedEffect : acceleratedEffects)
            effectTimelines.add(Ref { *acceleratedEffect->timeline() });
    }

    // If all of the effects in the stack are either idle, paused or filling, then the
    // effect stack will not produce an interpolated value and we don't need to run
    // any of these effects. Otherwise, add the timelines we've encountered for the
    // effects to the general timelines list.
    if (interpolatingProperties.isEmpty()) {
        acceleratedEffects.clear();
        baseValues = { };
    } else
        timelines.addAll(effectTimelines);

    // If a filter property was disallowed, it's because it cannot be represented remotely,
    // so we must ensure we reset it in the base values so that we don't attempt to encode
    // an unsupported filter operation.
    if (!hasEffectAffectingFilter || disallowedAcceleratedProperties.contains(AcceleratedEffectProperty::Filter)) {
        for (auto& effect : acceleratedEffects)
            effect->clearProperty(AcceleratedEffectProperty::Filter);
        baseValues.filter = { };
    }
    if (!hasEffectAffectingBackdropFilter || disallowedAcceleratedProperties.contains(AcceleratedEffectProperty::BackdropFilter)) {
        for (auto& effect : acceleratedEffects)
            effect->clearProperty(AcceleratedEffectProperty::BackdropFilter);
        baseValues.backdropFilter = { };
    }

    // Accelerated effects remain in the remote layer tree as long as they are interpolating. Once their
    // associated animation reaches its natural end, their target's accelerated effect stack will be update
    // and a new remote layer tree transaction will be committed to remove that accelerated effect. However,
    // in the case where that effect does not fill forwards, there could be a moment between the moment it
    // finished naturally in the remote layer tree and the moment it is indeed removed where the associated
    // layer is in an unwanted state for a frame (or more if the Web process is under heavy load). As such,
    // we must make such effects forward-filling. It is important however not to do so for effects that will
    // be used as input for other effects further up the stack.
    OptionSet<AcceleratedEffectProperty> composedAcceleratedProperties;
    for (auto& effect : acceleratedEffects | std::views::reverse) {
        // Nothing to do if the effect is not associated with a monotonic timeline.
        if (!effect->timeline()->isMonotonic())
            continue;
        // Nothing to do if the effect is forward-filling already.
        const auto& fill = effect->timing().fill;
        if (fill == FillMode::Forwards || fill == FillMode::Both)
            continue;
        // We only want to force the effect to be forward-filling if none of its
        // animated properties affect other effects up the stack.
        auto shouldBecomeForwardsFilling = !composedAcceleratedProperties.containsAny(effect->animatedProperties());
        composedAcceleratedProperties.add(effect->composedProperties());
        if (shouldBecomeForwardsFilling)
            effect->makeForwardsFilling();
    }

    IntOutsets filterAnimationOutsetsFromAcceleratedEffects;
    for (auto& [acceleratedEffect, effect] : filterEffects) {
        if (!acceleratedEffect->animatedProperties().contains(AcceleratedEffectProperty::Filter))
            continue;
        if (acceleratedEffects.containsIf([&](auto& remainingEffect) { return remainingEffect.ptr() == acceleratedEffect.ptr(); }))
            filterAnimationOutsetsFromAcceleratedEffects = max(filterAnimationOutsetsFromAcceleratedEffects, effect->computeExtentOfFilterAnimation());
    }

    protect(m_graphicsLayer)->setAcceleratedEffectsAndBaseValues(WTF::move(acceleratedEffects), WTF::move(baseValues));

    m_filterAnimationOutsetsFromAcceleratedEffects = filterAnimationOutsetsFromAcceleratedEffects;
    updateFilterAnimationOutsets();

    if (!renderer->view().needsLayout() && !m_owningLayer->normalFlowListDirty() && !m_owningLayer->zOrderListsDirty())
        updateAnimationExtent();

    m_owningLayer->setNeedsPostLayoutCompositingUpdate();
    m_owningLayer->setNeedsCompositingGeometryUpdate();
}
#endif

void RenderLayerBacking::animationPaused(double timeOffset, const String& animationName)
{
    protect(m_graphicsLayer)->pauseAnimation(animationName, timeOffset);
}

void RenderLayerBacking::animationFinished(const String& animationName)
{
    protect(m_graphicsLayer)->removeAnimation(animationName, std::nullopt);
    m_owningLayer->setNeedsPostLayoutCompositingUpdate();
    m_owningLayer->setNeedsCompositingGeometryUpdate();
    if (m_filterAnimationOutsetsByName.remove(animationName))
        updateFilterAnimationOutsets();
}

void RenderLayerBacking::transformRelatedPropertyDidChange()
{
    protect(m_graphicsLayer)->transformRelatedPropertyDidChange();
}

void RenderLayerBacking::notifyAnimationStarted(const GraphicsLayer*, const String&, MonotonicTime)
{
}

void RenderLayerBacking::notifyFlushRequired(const GraphicsLayer* layer)
{
    if (renderer().renderTreeBeingDestroyed())
        return;

    compositor().notifyFlushRequired(layer);
}

void RenderLayerBacking::notifySubsequentFlushRequired(const GraphicsLayer* layer)
{
    compositor().notifySubsequentFlushRequired(layer);
}

LayoutRect RenderLayerBacking::compositedBounds() const
{
    return m_compositedBounds;
}

bool RenderLayerBacking::setCompositedBounds(const LayoutRect& bounds)
{
    if (bounds == m_compositedBounds)
        return false;

    m_compositedBounds = bounds;
    return true;
}

LayoutRect RenderLayerBacking::compositedBoundsIncludingMargin() const
{
    CheckedPtr tiledBacking = this->tiledBacking();
    if (!tiledBacking || !tiledBacking->hasMargins())
        return compositedBounds();

    LayoutRect boundsIncludingMargin = compositedBounds();
    LayoutUnit leftMarginWidth = tiledBacking->leftMarginWidth();
    LayoutUnit topMarginHeight = tiledBacking->topMarginHeight();

    boundsIncludingMargin.moveBy(LayoutPoint(-leftMarginWidth, -topMarginHeight));
    boundsIncludingMargin.expand(leftMarginWidth + tiledBacking->rightMarginWidth(), topMarginHeight + tiledBacking->bottomMarginHeight());

    return boundsIncludingMargin;
}

CSSPropertyID RenderLayerBacking::graphicsLayerToCSSProperty(AnimatedProperty property)
{
    CSSPropertyID cssProperty = CSSPropertyID::Invalid;
    switch (property) {
    case AnimatedProperty::Translate:
        cssProperty = CSSPropertyID::Translate;
        break;
    case AnimatedProperty::Scale:
        cssProperty = CSSPropertyID::Scale;
        break;
    case AnimatedProperty::Rotate:
        cssProperty = CSSPropertyID::Rotate;
        break;
    case AnimatedProperty::Transform:
        cssProperty = CSSPropertyID::Transform;
        break;
    case AnimatedProperty::Opacity:
        cssProperty = CSSPropertyID::Opacity;
        break;
    case AnimatedProperty::BackgroundColor:
        cssProperty = CSSPropertyID::BackgroundColor;
        break;
    case AnimatedProperty::Filter:
        cssProperty = CSSPropertyID::Filter;
        break;
    case AnimatedProperty::WebkitBackdropFilter:
        cssProperty = CSSPropertyID::WebkitBackdropFilter;
        break;
    case AnimatedProperty::Invalid:
        ASSERT_NOT_REACHED();
    }
    return cssProperty;
}

AnimatedProperty RenderLayerBacking::cssToGraphicsLayerProperty(CSSPropertyID cssProperty)
{
    switch (cssProperty) {
    case CSSPropertyID::Translate:
        return AnimatedProperty::Translate;
    case CSSPropertyID::Scale:
        return AnimatedProperty::Scale;
    case CSSPropertyID::Rotate:
        return AnimatedProperty::Rotate;
    case CSSPropertyID::Transform:
        return AnimatedProperty::Transform;
    case CSSPropertyID::Opacity:
        return AnimatedProperty::Opacity;
    case CSSPropertyID::BackgroundColor:
        return AnimatedProperty::BackgroundColor;
    case CSSPropertyID::Filter:
        return AnimatedProperty::Filter;
    case CSSPropertyID::BackdropFilter:
    case CSSPropertyID::WebkitBackdropFilter:
        return AnimatedProperty::WebkitBackdropFilter;
    default:
        // It's fine if we see other css properties here; they are just not accelerated.
        break;
    }
    return AnimatedProperty::Invalid;
}

CompositingLayerType RenderLayerBacking::compositingLayerType() const
{
    RefPtr graphicsLayer = m_graphicsLayer;
    if (graphicsLayer->usesContentsLayer())
        return MediaCompositingLayer;

    if (graphicsLayer->drawsContent())
        return graphicsLayer->tiledBacking() ? TiledCompositingLayer : NormalCompositingLayer;
    
    return ContainerCompositingLayer;
}

double RenderLayerBacking::backingStoreMemoryEstimate() const
{
    double backingMemory;
    
    // Layers in m_ancestorClippingStack, m_contentsContainmentLayer and m_childContainmentLayer are just used for masking or containment, so have no backing.
    backingMemory = protect(m_graphicsLayer)->backingStoreMemoryEstimate();
    if (m_foregroundLayer)
        backingMemory += protect(m_foregroundLayer)->backingStoreMemoryEstimate();
    forEachSVGSegmentLayer([&](GraphicsLayer& segmentLayer) {
        backingMemory += segmentLayer.backingStoreMemoryEstimate();
    });
    if (m_backgroundLayer)
        backingMemory += protect(m_backgroundLayer)->backingStoreMemoryEstimate();
    if (m_maskLayer)
        backingMemory += protect(m_maskLayer)->backingStoreMemoryEstimate();

    if (m_scrolledContentsLayer)
        backingMemory += protect(m_scrolledContentsLayer)->backingStoreMemoryEstimate();

    if (m_layerForHorizontalScrollbar)
        backingMemory += protect(m_layerForHorizontalScrollbar)->backingStoreMemoryEstimate();

    if (m_layerForVerticalScrollbar)
        backingMemory += protect(m_layerForVerticalScrollbar)->backingStoreMemoryEstimate();

    if (m_layerForScrollCorner)
        backingMemory += protect(m_layerForScrollCorner)->backingStoreMemoryEstimate();
    
    return backingMemory;
}

TextStream& operator<<(TextStream& ts, const RenderLayerBacking& backing)
{
    ts << "RenderLayerBacking "_s << &backing << " bounds "_s << backing.compositedBounds();

    if (backing.isFrameLayerWithTiledBacking())
        ts << " frame layer tiled backing"_s;
    if (backing.paintsIntoWindow())
        ts << " paintsIntoWindow"_s;
    if (backing.paintsIntoCompositedAncestor())
        ts << " paintsIntoCompositedAncestor"_s;

    ts << " primary layer ID "_s << (backing.graphicsLayer()->primaryLayerID() ? backing.graphicsLayer()->primaryLayerID()->object().toUInt64() : 0);
    if (auto nodeID = backing.scrollingNodeIDForRole(ScrollCoordinationRole::ViewportConstrained))
        ts << " viewport constrained scrolling node "_s << nodeID;
    if (auto nodeID = backing.scrollingNodeIDForRole(ScrollCoordinationRole::Scrolling))
        ts << " scrolling node "_s << nodeID;

    if (backing.ancestorClippingStack())
        ts << " ancestor clip stack "_s << *backing.ancestorClippingStack();

    if (auto nodeID = backing.scrollingNodeIDForRole(ScrollCoordinationRole::FrameHosting))
        ts << " frame hosting node "_s << nodeID;
    if (auto nodeID = backing.scrollingNodeIDForRole(ScrollCoordinationRole::PluginHosting))
        ts << " plugin hosting node "_s << nodeID;
    if (auto nodeID = backing.scrollingNodeIDForRole(ScrollCoordinationRole::Positioning))
        ts << " positioning node "_s << nodeID;
    return ts;
}

TransformationMatrix RenderLayerBacking::transformMatrixForProperty(AnimatedProperty property) const
{
    TransformationMatrix matrix;

    auto applyTransformOperation = [&](const auto& operation) {
        operation.apply(matrix, snappedIntRect(m_owningLayer->rendererBorderBoxRect()).size(), renderer().style().usedZoomForLength());
    };

    if (property == AnimatedProperty::Translate)
        applyTransformOperation(renderer().style().translate());
    else if (property == AnimatedProperty::Scale)
        applyTransformOperation(renderer().style().scale());
    else if (property == AnimatedProperty::Rotate)
        applyTransformOperation(renderer().style().rotate());
    else if (property == AnimatedProperty::Transform)
        applyTransformOperation(renderer().style().transform());
    else
        ASSERT_NOT_REACHED();

    return matrix;
}

void RenderLayerBacking::purgeFrontBufferForTesting()
{
    if (RefPtr graphicsLayer = m_graphicsLayer)
        graphicsLayer->purgeFrontBufferForTesting();
}

void RenderLayerBacking::purgeBackBufferForTesting()
{
    if (RefPtr graphicsLayer = m_graphicsLayer)
        graphicsLayer->purgeBackBufferForTesting();
}

void RenderLayerBacking::markFrontBufferVolatileForTesting()
{
    if (RefPtr graphicsLayer = m_graphicsLayer)
        graphicsLayer->markFrontBufferVolatileForTesting();
}

void RenderLayerBacking::dumpProperties(const GraphicsLayer* layer, TextStream& ts, OptionSet<LayerTreeAsTextOptions> options) const
{
    if (!is<RenderWidget>(renderer()))
        return;

    // If this is the leaf layer for a RemoteFrame, then collect layers from the frame's process.
    if (RefPtr remoteFrame = downcast<RenderWidget>(renderer()).remoteFrame(); remoteFrame && layer->children().isEmpty()) {
        ts << indent << "(children 1\n"_s;
        ts << remoteFrame->client().layerTreeAsText(ts.indent() + 1, options);
        ts << indent << ")\n"_s;
    }
}

void RenderLayerBacking::setNeedsFixedContainerEdgesUpdateIfNeeded()
{
    if (!m_owningLayer->isViewportConstrained())
        return;

    renderer().page().chrome().client().setNeedsFixedContainerEdgesUpdate();
}

OptionSet<ContentsFormat> RenderLayerBacking::screenContentsFormats() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (RenderLayerCompositor::promotedSpatialPortalChildForLayer(*m_owningLayer))
        return { ContentsFormat::RGBA8 };
#endif

#if PLATFORM(MAC) || PLATFORM(IOS_FAMILY)
    return WebCore::screenContentsFormats(protect(renderer().view().frameView()).ptr());
#else
    return { };
#endif
}


} // namespace WebCore
