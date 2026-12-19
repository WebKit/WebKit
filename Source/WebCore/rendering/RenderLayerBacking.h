/*
 * Copyright (C) 2009, 2010, 2011 Apple Inc. All rights reserved.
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

#include <WebCore/BoxExtents.h>
#include <WebCore/BoxSides.h>
#include <WebCore/FloatPoint.h>
#include <WebCore/FloatPoint3D.h>
#include <WebCore/GraphicsLayerClient.h>
#include <WebCore/GraphicsLayerEnums.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/ScrollingCoordinator.h>
#include <wtf/HashMap.h>
#include <wtf/Platform.h>
#include <wtf/Range.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakListHashSet.h>

namespace WebCore {

class BlendingKeyframes;
class GraphicsLayer;
class GraphicsLayerAnimation;
class PaintedContentsInfo;
class RegionContext;
class RenderLayerCompositor;
class SpatialPortalController;
class TiledBacking;
class TransformationMatrix;

#if ENABLE(THREADED_ANIMATIONS)
class AcceleratedEffectStack;
class AcceleratedTimeline;
#endif

enum CompositingLayerType {
    NormalCompositingLayer, // non-tiled layer with backing store
    TiledCompositingLayer, // tiled layer (always has backing store)
    MediaCompositingLayer, // layer that contains an image, video, WebGL or plugin
    ContainerCompositingLayer // layer with no backing store
};

namespace DisplayList {
enum class AsTextFlag : uint8_t;
}

// RenderLayerBacking controls the compositing behavior for a single RenderLayer.
// It holds the various GraphicsLayers, and makes decisions about intra-layer rendering
// optimizations.
// 
// There is one RenderLayerBacking for each RenderLayer that is composited.

class RenderLayerBacking final : public GraphicsLayerClient {
    WTF_MAKE_TZONE_ALLOCATED(RenderLayerBacking);
    WTF_MAKE_NONCOPYABLE(RenderLayerBacking);
public:
    explicit RenderLayerBacking(RenderLayer&);
    ~RenderLayerBacking();

    // Do cleanup while layer->backing() is still valid.
    void willBeDestroyed(OptionSet<UpdateBackingSharingFlags>);

    RenderLayer& owningLayer() const { return *m_owningLayer; }

    // Included layers are non-z-order descendant layers that are painted into this backing.
    const InlineWeakKeyListHashSet<RenderLayer>& backingSharingLayers() const LIFETIME_BOUND { return m_backingSharingLayers; }
    void setBackingSharingLayers(InlineWeakKeyListHashSet<RenderLayer>&&);

    bool hasBackingSharingLayers() const { return !m_backingSharingLayers.computeIsEmpty(); }

    void removeBackingSharingLayer(RenderLayer&, OptionSet<UpdateBackingSharingFlags>);
    void clearBackingSharingLayers(OptionSet<UpdateBackingSharingFlags>);

    void updateConfigurationAfterStyleChange();

    // Returns true if layer configuration changed.
    bool updateConfiguration(const RenderLayer* compositingAncestor);

    // Update graphics layer position and bounds.
    void updateGeometry(const RenderLayer* compositingAncestor);
    void updateAnimationExtent();

    // Update state the requires that descendant layers have been updated.
    void updateAfterDescendants();

    // Update contents and clipping structure.
    void updateDrawsContent();
    
    void updateAfterLayout(bool needsClippingUpdate, bool needsFullRepaint);
    
    GraphicsLayer* graphicsLayer() const LIFETIME_BOUND { return m_graphicsLayer.get(); }
    bool hasContentsDisplayDelegate() const;

    // Layer to clip children
    bool hasClippingLayer() const { return (m_childContainmentLayer && !m_isFrameLayerWithTiledBacking); }
    GraphicsLayer* clippingLayer() const { return !m_isFrameLayerWithTiledBacking ? m_childContainmentLayer.get() : nullptr; }

    bool hasAncestorClippingLayers() const { return !!m_ancestorClippingStack; }
    LayerAncestorClippingStack* ancestorClippingStack() const LIFETIME_BOUND { return m_ancestorClippingStack.get(); }
    bool updateAncestorClippingStack(Vector<CompositedClipData>&&);

    void ensureOverflowControlsHostLayerAncestorClippingStack(const RenderLayer* compositedAncestor);
    LayerAncestorClippingStack* overflowControlsHostLayerAncestorClippingStack() const LIFETIME_BOUND { return m_overflowControlsHostLayerAncestorClippingStack.get(); }

    GraphicsLayer* contentsContainmentLayer() const LIFETIME_BOUND { return m_contentsContainmentLayer.get(); }
    GraphicsLayer* viewportAnchorLayer() const LIFETIME_BOUND { return m_viewportAnchorLayer.get(); }
    GraphicsLayer* viewportClippingOrAnchorLayer() const LIFETIME_BOUND { return m_viewportClippingLayer.get() ?: viewportAnchorLayer(); }

    GraphicsLayer* foregroundLayer() const LIFETIME_BOUND { return m_foregroundLayer.get(); }
#if ENABLE(SPATIAL_PORTAL)
    GraphicsLayer* portalSelectionLayer() const LIFETIME_BOUND { return m_portalSelectionLayer.get(); }
    GraphicsLayer* portalSelectionMaskLayer() const LIFETIME_BOUND { return m_portalSelectionMaskLayer.get(); }
#endif
    GraphicsLayer* backgroundLayer() const LIFETIME_BOUND { return m_backgroundLayer.get(); }
    bool backgroundLayerPaintsFixedRootBackground() const { return m_backgroundLayerPaintsFixedRootBackground; }

    bool hasSVGPaintOrderSegments() const { return !m_svgPaintOrderSegments.isEmpty(); }
    NODELETE GraphicsLayer* svgSegmentLayerAfterCompositedChild(const RenderLayer&) const;
    NODELETE std::optional<WTF::Range<unsigned>> svgSegmentRangeForGraphicsLayer(const GraphicsLayer&) const;

#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    GraphicsLayer* systemPreviewBadgeLayer() const LIFETIME_BOUND { return m_systemPreviewBadgeLayer.get(); }
#endif

    bool needsRepaintOnCompositedScroll() const;

    bool requiresBackgroundLayer() const { return m_requiresBackgroundLayer; }
    NODELETE void setRequiresBackgroundLayer(bool);

    bool hasScrollingLayer() const { return m_scrollContainerLayer != nullptr; }
    GraphicsLayer* scrollContainerLayer() const LIFETIME_BOUND { return m_scrollContainerLayer.get(); }
    GraphicsLayer* scrolledContentsLayer() const LIFETIME_BOUND { return m_scrolledContentsLayer.get(); }

    void detachFromScrollingCoordinator(OptionSet<ScrollCoordinationRole>);

    std::optional<ScrollingNodeID> scrollingNodeIDForRole(ScrollCoordinationRole role) const
    {
        switch (role) {
        case ScrollCoordinationRole::Scrolling:
            return m_scrollingNodeID;
        case ScrollCoordinationRole::ScrollingProxy:
            // These nodeIDs are stored in m_ancestorClippingStack.
            ASSERT_NOT_REACHED();
            return std::nullopt;
        case ScrollCoordinationRole::FrameHosting:
            return m_frameHostingNodeID;
        case ScrollCoordinationRole::PluginHosting:
            return m_pluginHostingNodeID;
        case ScrollCoordinationRole::ViewportConstrained:
            return m_viewportConstrainedNodeID;
        case ScrollCoordinationRole::Positioning:
            return m_positioningNodeID;
        }
        return std::nullopt;
    }

    bool hasAnyScrollingNodeID() const
    {
        return m_scrollingNodeID || m_frameHostingNodeID || m_pluginHostingNodeID
            || m_viewportConstrainedNodeID || m_positioningNodeID || m_ancestorClippingStack;
    }

    void setScrollingNodeIDForRole(ScrollingNodeID, ScrollCoordinationRole);

    bool hasMaskLayer() const { return m_maskLayer; }

    NODELETE WEBCORE_EXPORT GraphicsLayer* parentForSublayers() const;
    GraphicsLayer* childForSuperlayers() const;
    GraphicsLayer* childForSuperlayersExcludingViewTransitions() const;

    // RenderLayers with backing normally short-circuit paintLayer() because
    // their content is rendered via callbacks from GraphicsLayer. However, the document
    // layer is special, because it has a GraphicsLayer to act as a container for the GraphicsLayers
    // for descendants, but its contents usually render into the window (in which case this returns true).
    // This returns false for other layers, and when the document layer actually needs to paint into its backing store
    // for some reason.
    bool paintsIntoWindow() const;

    // Returns true for a composited layer that has no backing store of its own, so
    // paints into some ancestor layer.
    bool paintsIntoCompositedAncestor() const { return !m_requiresOwnBackingStore; }

    void setRequiresOwnBackingStore(bool);

    void setContentsNeedDisplay(GraphicsLayerShouldClipToLayer = GraphicsLayerShouldClipToLayer::Clip);
    // r is in the coordinate space of the layer's render object
    void setContentsNeedDisplayInRect(const LayoutRect&, GraphicsLayerShouldClipToLayer = GraphicsLayerShouldClipToLayer::Clip);

    // Notification from the renderer that its content changed.
    void contentChanged(ContentChangeType, const std::optional<FloatRect>&);

    // Interface to start and finish animations.
    bool startAnimation(double timeOffset, const GraphicsLayerAnimation&, const BlendingKeyframes&, const IntOutsets& filterAnimationOutsets);
    void animationPaused(double timeOffset, const String& name);
    void animationFinished(const String& name);
    void transformRelatedPropertyDidChange();

    const IntOutsets& filterAnimationOutsets() const LIFETIME_BOUND { return m_filterAnimationOutsets; }

#if ENABLE(THREADED_ANIMATIONS)
    NODELETE const AcceleratedEffectStack* acceleratedEffectStack() const;
    void updateAcceleratedEffectsAndBaseValues(HashSet<Ref<AcceleratedTimeline>>&);
#endif

    NODELETE WEBCORE_EXPORT LayoutRect compositedBounds() const;
    // Returns true if changed.
    NODELETE bool setCompositedBounds(const LayoutRect&);
    // Returns true if changed.
    bool updateCompositedBounds();
    
    void updateAllowsBackingStoreDetaching(bool allowDetachingForFixed);

#if ENABLE(ASYNC_SCROLLING)
    bool maintainsEventRegion() const;
    void updateEventRegion();
    
    bool needsEventRegionUpdate() const { return m_needsEventRegionUpdate; }
    NODELETE void setNeedsEventRegionUpdate(bool needsUpdate = true);
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    void clearInteractionRegions();
#endif

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    void updateSeparatedProperties();
#endif

    void updateAfterWidgetResize();
    void positionOverflowControlsLayers();
    
    bool isFrameLayerWithTiledBacking() const { return m_isFrameLayerWithTiledBacking; }

    WEBCORE_EXPORT TiledBacking* tiledBacking() const;
    void adjustTiledBackingCoverage();
    void setTiledBackingHasMargins(BoxSideSet);
    
    void updateDebugIndicators(bool showBorder, bool showRepaintCounter);

    // GraphicsLayerClient interface
    void tiledBackingUsageChanged(const GraphicsLayer*, bool /*usingTiledBacking*/) override;
    void notifyAnimationStarted(const GraphicsLayer*, const String& animationKey, MonotonicTime startTime) override;
    void notifyFlushRequired(const GraphicsLayer*) override;
    void notifySubsequentFlushRequired(const GraphicsLayer*) override;

    void paintContents(const GraphicsLayer&, GraphicsContext&, const FloatRect& clip, OptionSet<GraphicsLayerPaintBehavior>) override;

    float deviceScaleFactor() const override;
    float contentsScaleMultiplierForNewTiles(const GraphicsLayer*) const override;

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    bool layerAllowsDynamicContentScaling(const GraphicsLayer*) const override;
#endif

    bool paintsOpaquelyAtNonIntegralScales(const GraphicsLayer*) const override;

    float pageScaleFactor() const override;
    float zoomedOutPageScaleFactor() const override;
    bool delegatesScaling() const override;

    FloatSize enclosingFrameViewVisibleSize() const override;

    void didChangePlatformLayerForLayer(const GraphicsLayer*) override;
    bool getCurrentTransform(const GraphicsLayer*, TransformationMatrix&) const override;

    bool isFlushingLayers() const override;
    bool isTrackingRepaints() const override;
    bool shouldSkipLayerInDump(const GraphicsLayer*, OptionSet<LayerTreeAsTextOptions>) const override;
    bool shouldDumpPropertyForLayer(const GraphicsLayer*, ASCIILiteral propertyName, OptionSet<LayerTreeAsTextOptions>) const override;

    bool shouldAggressivelyRetainTiles(const GraphicsLayer*) const override;
    bool shouldTemporarilyRetainTileCohorts(const GraphicsLayer*) const override;
    bool useGiantTiles() const override;
    bool cssUnprefixedBackdropFilterEnabled() const override;
#if ENABLE(SPATIAL_SCENE_SELECTION)
    bool prefersSpatialSceneLayer() const override;
#endif
    void logFilledVisibleFreshTile(unsigned) override;
    bool needsPixelAligment() const override { return !m_isMainFrameRenderViewLayer; }

    OptionSet<ContentsFormat> screenContentsFormats() const override;

    LayoutSize subpixelOffsetFromRenderer() const { return m_subpixelOffsetFromRenderer; }

#if ENABLE(SPATIAL_PORTAL)
    SpatialPortalController* hostingSpatialPortalController() const;
    SpatialPortalController* promotedChildPortalController() const;
    void updateIsHostedInSpatialPortalScene();
#endif

    TransformationMatrix transformMatrixForProperty(AnimatedProperty) const final;

    void dumpProperties(const GraphicsLayer*, TextStream&, OptionSet<LayerTreeAsTextOptions>) const final;

#if PLATFORM(IOS_FAMILY)
    bool needsIOSDumpRenderTreeMainFrameRenderViewLayerIsAlwaysOpaqueHack(const GraphicsLayer&) const override;
#endif

#ifndef NDEBUG
    void verifyNotPainting() override;
#endif

    WEBCORE_EXPORT LayoutRect contentsBox() const;

    // Like contentsBox(), but for video, never applies the object-view-box crop-bypass or the
    // object-fit: cover overflow — used as the fullscreen/PiP transition-anchor rect, which must
    // reflect the video's true on-screen inline box, not compositing-only crop geometry.
    WEBCORE_EXPORT LayoutRect inlineVideoContentsBox() const;

    // For informative purposes only.
    WEBCORE_EXPORT CompositingLayerType compositingLayerType() const;
    
    GraphicsLayer* layerForHorizontalScrollbar() const LIFETIME_BOUND { return m_layerForHorizontalScrollbar.get(); }
    GraphicsLayer* layerForVerticalScrollbar() const LIFETIME_BOUND { return m_layerForVerticalScrollbar.get(); }
    GraphicsLayer* layerForScrollCorner() const LIFETIME_BOUND { return m_layerForScrollCorner.get(); }
    GraphicsLayer* overflowControlsContainer() const LIFETIME_BOUND { return m_overflowControlsContainer.get(); }

    // Draws this layer outside the scroll container of its compositing ancestor, when its containing block is outside of it.
    GraphicsLayer* clipEscapeLayer() const LIFETIME_BOUND { return m_clipEscapeLayer.get(); }
    void updateClipEscapeLayer(bool needsClipEscapeLayer);
    // For a scroller, the clip escape layers of descendants that escape its scroll container.
    void setClipEscapeLayers(Vector<Ref<GraphicsLayer>>&&);

    GraphicsLayer* layerForContents() const;

    void adjustOverflowControlsPositionRelativeToAncestor(const RenderLayer&);

    bool canCompositeFilters() const { return m_canCompositeFilters; }
    bool canCompositeBackdropFilters() const { return m_canCompositeBackdropFilters; }

    // Return an estimate of the backing store area (in pixels) allocated by this object's GraphicsLayers.
    WEBCORE_EXPORT double backingStoreMemoryEstimate() const;
    
    // For testing only.
    WEBCORE_EXPORT void setUsesDisplayListDrawing(bool);
    WEBCORE_EXPORT String displayListAsText(OptionSet<DisplayList::AsTextFlag>) const;

    WEBCORE_EXPORT void setIsTrackingDisplayListReplay(bool);
    WEBCORE_EXPORT String replayDisplayListAsText(OptionSet<DisplayList::AsTextFlag>) const;

    bool shouldPaintUsingCompositeCopy() const { return m_shouldPaintUsingCompositeCopy; }

    void purgeFrontBufferForTesting();
    void purgeBackBufferForTesting();
    void markFrontBufferVolatileForTesting();
private:
    friend class PaintedContentsInfo;

    FloatRect backgroundBoxForSimpleContainerPainting() const;

    void createPrimaryGraphicsLayer();
    void destroyGraphicsLayers();

    void updateAppliesPageScale();
    
    void willDestroyLayer(const GraphicsLayer*);

    LayoutRect compositedBoundsIncludingMargin() const;
    
    Ref<GraphicsLayer> createGraphicsLayer(const String&, GraphicsLayerType = GraphicsLayerType::Normal);

    RenderLayerModelObject& renderer() const { return m_owningLayer->renderer(); }
    RenderBox* renderBox() const { return m_owningLayer->renderBox(); }
    // The owning layer owns this backing, so it outlives it.
    RenderLayerCompositor& compositor() const { SUPPRESS_UNCHECKED_ARG SUPPRESS_UNCOUNTED_ARG return m_owningLayer->compositor(); }

    void updateInternalHierarchy();
    bool updateViewportConstrainedSublayers(ViewportConstrainedSublayers);
    bool updateAncestorClipping(bool needsAncestorClip, const RenderLayer* compositingAncestor);
    bool updateDescendantClippingLayer(bool needsDescendantClip);
    bool updateOverflowControlsLayers(bool needsHorizontalScrollbarLayer, bool needsVerticalScrollbarLayer, bool needsScrollCornerLayer);
    void clearAncestorClippingStack();
    void clearOverflowControlsLayers();
    bool updateForegroundLayer(bool needsForegroundLayer);
    bool updateBackgroundLayer(bool needsBackgroundLayer);

    // SVG paint-order segmentation. Out-of-line methods are defined in RenderLayerBackingSVGAdditions.cpp.
    struct SVGPaintOrderSegment;
    bool updateSVGSegmentLayers();
    void clearSVGSegmentLayers();
    template<typename Function> void forEachSVGSegmentLayer(NOESCAPE const Function& function) const
    {
        for (auto& segment : m_svgPaintOrderSegments) {
            if (RefPtr graphicsLayer = segment.graphicsLayer)
                function(*graphicsLayer);
        }
    }
    FloatRect computeSVGSegmentBounds(const SVGPaintOrderSegment&);
    void updateSVGSegmentLayerGeometry(FloatSize foregroundLikeSize, FloatSize foregroundLikeOffset, GraphicsLayer::ShouldSetNeedsDisplay);
    bool svgSegmentHasInlineContent(const SVGPaintOrderSegment&);
    void updateSVGSegmentLayersDrawsContent(bool hasPaintedContent);
    void setSVGSegmentLayersNeedDisplayInRect(const FloatRect& pixelSnappedRectForPainting, GraphicsLayer::ShouldClipToLayer);

#if ENABLE(MODEL_PROCESS)
    bool updateContentsContainmentLayer();
#endif
#if ENABLE(SPATIAL_PORTAL)
    bool updatePortalSelectionLayers(bool needsPortalSelectionLayers);
#endif
    bool updateMaskingLayer(bool hasMask, bool hasClipPath);
    void updateReflectionLayer();
    bool updateTransformFlatteningLayer(const RenderLayer* compositingAncestor);
#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    bool updateSystemPreviewBadgeLayer(bool needsLayer);
    bool needsSystemPreviewBadgeLayer() const;
    void updateSystemPreviewBadgeLayerGeometry();
    void paintSystemPreviewBadgeLayer(GraphicsContext&, const FloatRect& clip);
#endif

    bool requiresLayerForScrollbar(Scrollbar*) const;
    bool requiresHorizontalScrollbarLayer() const;
    bool requiresVerticalScrollbarLayer() const;
    bool requiresScrollCornerLayer() const;
    bool updateScrollingLayers(bool scrollingLayers);
    
    void updateScrollOffset(ScrollOffset);
    void setLocationOfScrolledContents(ScrollOffset, ScrollingLayerPositionAction);

    void updateMaskingLayerGeometry();
    void updateRootLayerConfiguration();
    void updatePaintingPhases();

    void setBackgroundLayerPaintsFixedRootBackground(bool);

    NODELETE LayoutSize contentOffsetInCompositingLayer() const;
    LayoutSize offsetRelativeToRendererOriginForDescendantLayers() const;
    
    void ensureClippingStackLayers(LayerAncestorClippingStack&);
    void removeClippingStackLayers(LayerAncestorClippingStack&);

    void updateClippingStackLayerGeometry(LayerAncestorClippingStack&, const RenderLayer* compositedAncestor, LayoutRect& parentGraphicsLayerRect);

    void connectClippingStackLayers(LayerAncestorClippingStack&);

    void updateOpacity(const Style::ComputedStyle&);
#if ENABLE(SPATIAL_PORTAL)
    void configureSpatialPortalLayer(SpatialPortalController&);
    void updatePortalPromotedChildren(SpatialPortalController&);
#endif
    void updateTransform(const Style::ComputedStyle&);
    void updateChildrenTransformAndAnchorPoint(const LayoutRect& primaryGraphicsLayerRect, LayoutSize offsetFromParentGraphicsLayer);
    void updateFilters(const Style::ComputedStyle&);
    void updateBackdropFilters(const Style::ComputedStyle&);
    void updateBackdropFiltersGeometry();
    bool updateBackdropRoot();
    void updateScreenCaptureProtection();
    void updateBlendMode(const Style::ComputedStyle&);
#if ENABLE(VIDEO)
    void updateVideoGravity(const Style::ComputedStyle&);
#endif
    void updateContentsScalingFilters(const Style::ComputedStyle&);
#if HAVE(CORE_MATERIAL)
    void updateAppleVisualEffect(const Style::ComputedStyle&);
#endif

    // Return the opacity value that this layer should use for compositing.
    NODELETE float compositingOpacity(float rendererOpacity) const;
    Color rendererBackgroundColor() const;

    bool isMainFrameRenderViewLayer() const;
    
    bool paintsBoxDecorations() const;
    void determinePaintsContent(RenderLayer::PaintedContentRequest&) const;

    void updateDrawsContent(PaintedContentsInfo&);

    // Returns true if this compositing layer has no visible content.
    bool isSimpleContainerCompositingLayer(PaintedContentsInfo&) const;
    // Returns true if this layer has content that needs to be rendered by painting into the backing store.
    bool containsPaintedContent(PaintedContentsInfo&) const;
    // Returns true if the RenderLayer just contains an image that we can composite directly.
    bool isDirectlyCompositedImage() const;
    void updateImageContents(PaintedContentsInfo&);
    bool isUnscaledBitmapOnly() const;
    bool isBitmapOnly() const;
#if HAVE(SUPPORT_HDR_DISPLAY)
    bool rendererHasHDRContent() const;
#endif

    void updateDirectlyCompositedBoxDecorations(PaintedContentsInfo&, bool& didUpdateContentsRect);
    void updateDirectlyCompositedBackgroundColor(PaintedContentsInfo&, bool& didUpdateContentsRect);
    void updateDirectlyCompositedBackgroundImage(PaintedContentsInfo&, bool& didUpdateContentsRect);

    void resetContentsRect();
    void updateContentsRects();

    void determineNonCompositedLayerDescendantsPaintedContent(RenderLayer::PaintedContentRequest&) const;
    bool hasVisibleNonCompositedDescendants() const;

    bool shouldClipCompositedBounds() const;
    static IntOutsets intersectClipsSampledByFilters(const RenderLayer&, const RenderLayer& rootLayer, LayoutRect& clipRect);
    void updateFilterAnimationOutsets();

    bool hasTiledBackingFlatteningLayer() const { return (m_childContainmentLayer && m_isFrameLayerWithTiledBacking); }
    GraphicsLayer* tileCacheFlatteningLayer() const LIFETIME_BOUND { return m_isFrameLayerWithTiledBacking ? m_childContainmentLayer.get() : nullptr; }

    void paintIntoLayer(const GraphicsLayer*, GraphicsContext&, const IntRect& paintDirtyRect, OptionSet<PaintBehavior>, RegionContext* = nullptr);
    OptionSet<RenderLayer::PaintLayerFlag> paintFlagsForLayer(const GraphicsLayer&) const;
    
    void paintDebugOverlays(const GraphicsLayer*, GraphicsContext&);

    NODELETE static CSSPropertyID graphicsLayerToCSSProperty(AnimatedProperty);
    NODELETE static AnimatedProperty cssToGraphicsLayerProperty(CSSPropertyID);

    bool canIssueSetNeedsDisplay() const { return !paintsIntoWindow() && !paintsIntoCompositedAncestor(); }
    NODELETE float pixelSnappingScaleFactor() const;
    LayoutRect computeParentGraphicsLayerRect(const RenderLayer* compositedAncestor) const;
    LayoutRect computePrimaryGraphicsLayerRect(const RenderLayer* compositedAncestor, const LayoutRect& parentGraphicsLayerRect) const;

    bool shouldSetContentsDisplayDelegate() const;

    void setNeedsFixedContainerEdgesUpdateIfNeeded();

    InlineWeakPtr<RenderLayer> m_owningLayer;
    
    // A list other layers that paint into this backing store, later than m_owningLayer in paint order.
    InlineWeakKeyListHashSet<RenderLayer> m_backingSharingLayers;

    std::unique_ptr<LayerAncestorClippingStack> m_ancestorClippingStack; // Only used if we are clipped by an ancestor which is not a stacking context.
    std::unique_ptr<LayerAncestorClippingStack> m_overflowControlsHostLayerAncestorClippingStack; // Used when we have an overflow controls host layer which was reparented, and needs clipping by ancestors.

    RefPtr<GraphicsLayer> m_contentsContainmentLayer; // Only used if we have a background layer; takes the transform.
    RefPtr<GraphicsLayer> m_graphicsLayer;
    RefPtr<GraphicsLayer> m_foregroundLayer; // Only used in cases where we need to draw the foreground separately.
#if ENABLE(SPATIAL_PORTAL)
    RefPtr<GraphicsLayer> m_portalSelectionLayer;
    RefPtr<GraphicsLayer> m_portalSelectionMaskLayer;
#endif

    // A composited SVG child splits its container's DOM-order paint list (childrenInDOMOrderForSVG) at its
    // index. Non-composited content painting after a composited child goes into a single overlay
    // "(svg segment N)" GraphicsLayer above the composited child's layer, rather than giving each such
    // sibling its own RenderLayer. Segments cover the flat list in order: the primary segment =
    // [0, firstCompositedChild] paints into the primary graphics layer (null graphicsLayer). Each later
    // segment = (prevCompositedChild, thisCompositedChild] paints into its own overlay.
    struct SVGPaintOrderSegment {
        WTF::Range<unsigned> childIndexRange { 0, 0 }; // Half-open [begin, end) into childrenInDOMOrderForSVG().
        InlineWeakPtr<RenderLayer> precedingCompositedChild; // null for the primary segment.
        RefPtr<GraphicsLayer> graphicsLayer; // null for the primary segment (paints into the primary graphics layer).
        // Visual bounds of this segment's inline-painted content in the overlay's own (foreground-local)
        // coordinate space. Set in updateGeometry, empty if not cropped. Scopes the overlay's invalidation.
        FloatRect segmentBoundsInLayerSpace;
    };
    Vector<SVGPaintOrderSegment> m_svgPaintOrderSegments; // Only used for SVG container layers; empty unless a composited child splits the paint list.
    RefPtr<GraphicsLayer> m_backgroundLayer; // Only used in cases where we need to draw the background separately.
    RefPtr<GraphicsLayer> m_childContainmentLayer; // Only used if we have clipping on a stacking context with compositing children, or if the layer has a tile cache.
    RefPtr<GraphicsLayer> m_viewportClippingLayer; // Only used on fixed/sticky elements. Contains the viewport anchor layer.
    RefPtr<GraphicsLayer> m_viewportAnchorLayer; // Only used on fixed/sticky elements.
    RefPtr<GraphicsLayer> m_maskLayer; // Only used if we have a mask and/or clip-path.
    RefPtr<GraphicsLayer> m_transformFlatteningLayer;
#if USE(SYSTEM_PREVIEW) && ENABLE(MODEL_PROCESS)
    RefPtr<GraphicsLayer> m_systemPreviewWrapperLayer; // Outer wrapper above m_contentsContainmentLayer, parents the model subtree and the badge layer as siblings.
    RefPtr<GraphicsLayer> m_systemPreviewBadgeLayer; // Sibling of m_contentsContainmentLayer; lifts the AR badge in front of the model's separated portal on visionOS.
#endif

    RefPtr<GraphicsLayer> m_layerForHorizontalScrollbar;
    RefPtr<GraphicsLayer> m_layerForVerticalScrollbar;
    RefPtr<GraphicsLayer> m_layerForScrollCorner;
    RefPtr<GraphicsLayer> m_overflowControlsContainer;

    RefPtr<GraphicsLayer> m_scrollContainerLayer; // Only used if the layer is using composited scrolling.
    RefPtr<GraphicsLayer> m_scrolledContentsLayer; // Only used if the layer is using composited scrolling.
    RefPtr<GraphicsLayer> m_clipEscapeLayer;
    RefPtr<GraphicsLayer> m_clipEscapeLayersContainer;

    LayoutRect m_compositedBounds;
    LayoutSize m_subpixelOffsetFromRenderer; // This is the subpixel distance between the primary graphics layer and the associated renderer's bounds.
    LayoutSize m_compositedBoundsOffsetFromGraphicsLayer; // This is the subpixel distance between the primary graphics layer and the render layer bounds.

    HashMap<String, IntOutsets> m_filterAnimationOutsetsByName;
#if ENABLE(THREADED_ANIMATIONS)
    IntOutsets m_filterAnimationOutsetsFromAcceleratedEffects;
#endif
    IntOutsets m_filterAnimationOutsets;

    Markable<ScrollingNodeID> m_viewportConstrainedNodeID;
    Markable<ScrollingNodeID> m_scrollingNodeID;
    Markable<ScrollingNodeID> m_frameHostingNodeID;
    Markable<ScrollingNodeID> m_pluginHostingNodeID;
    Markable<ScrollingNodeID> m_positioningNodeID;

    bool m_artificiallyInflatedBounds { false }; // bounds had to be made non-zero to make transform-origin work
    bool m_isMainFrameRenderViewLayer { false };
    bool m_isRootFrameRenderViewLayer { false };
    bool m_isFrameLayerWithTiledBacking { false };
    bool m_requiresOwnBackingStore { true };
    bool m_canCompositeFilters { false };
    bool m_canCompositeBackdropFilters { false };
    bool m_backgroundLayerPaintsFixedRootBackground { false };
    bool m_requiresBackgroundLayer { false };
    bool m_hasSubpixelRounding { false };
#if ENABLE(ASYNC_SCROLLING)
    bool m_needsEventRegionUpdate { true };
#endif
    bool m_shouldPaintUsingCompositeCopy { false };
};

enum CanvasCompositingStrategy {
    CanvasPaintedToEnclosingLayer,
    CanvasPaintedToLayer,
    CanvasAsLayerContents
};
CanvasCompositingStrategy canvasCompositingStrategy(const RenderObject&);

WTF::TextStream& operator<<(WTF::TextStream&, const RenderLayerBacking&);

} // namespace WebCore
