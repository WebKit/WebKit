/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2013-2014 Google Inc. All rights reserved.
 * Copyright (C) 2019 Adobe. All rights reserved.
 * Copyright (c) 2020, 2021, 2022, 2026 Igalia S.L.
 *
 * Portions are Copyright (C) 1998 Netscape Communications Corporation.
 *
 * Other contributors:
 *   Robert O'Callahan <roc+@cs.cmu.edu>
 *   David Baron <dbaron@fas.harvard.edu>
 *   Christian Biesinger <cbiesinger@web.de>
 *   Randall Jesup <rjesup@wgate.com>
 *   Roland Mainz <roland.mainz@informatik.med.uni-giessen.de>
 *   Josh Soref <timeless@mac.com>
 *   Boris Zbarsky <bzbarsky@mit.edu>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Alternatively, the contents of this file may be used under the terms
 * of either the Mozilla Public License Version 1.1, found at
 * http://www.mozilla.org/MPL/ (the "MPL") or the GNU General Public
 * License Version 2.0, found at http://www.fsf.org/copyleft/gpl.html
 * (the "GPL"), in which case the provisions of the MPL or the GPL are
 * applicable instead of those above.  If you wish to allow use of your
 * version of this file only under the terms of one of those two
 * licenses (the MPL or the GPL) and not to allow others to use your
 * version of this file under the LGPL, indicate your decision by
 * deletingthe provisions above and replace them with the notice and
 * other provisions required by the MPL or the GPL, as the case may be.
 * If you do not delete the provisions above, a recipient may use your
 * version of this file under any of the LGPL, the MPL or the GPL.
 */

#include "config.h"
#include "RenderLayer.h"

#include "AccessibilityRegionContext.h"
#include "BitmapImage.h"
#include "BorderShapePainter.h"
#include "BoxHitTester.h"
#include "BoxLayoutShape.h"
#include "CSSFilterRenderer.h"
#include "CSSPropertyNames.h"
#include "Chrome.h"
#include "ContainerNodeInlines.h"
#include "DebugPageOverlays.h"
#include "DisplayIteratorBox.h"
#include "DisplayListRecorderImpl.h"
#include "Document.h"
#include "DocumentMarkerController.h"
#include "Editor.h"
#include "Element.h"
#include "ElementInlines.h"
#include "EventHandler.h"
#include "FEColorMatrix.h"
#include "FEMerge.h"
#include "FilterResults.h"
#include "FloatConversion.h"
#include "FloatPoint3D.h"
#include "FloatRect.h"
#include "FloatRoundedRect.h"
#include "FocusController.h"
#include "FrameInlines.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "FrameTree.h"
#include "Gradient.h"
#include "GraphicsContext.h"
#include "GraphicsLayer.h"
#include "HTMLCanvasElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLFrameElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLNames.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "HitTestingTransformState.h"
#include "ImageBuffer.h"
#include "ImageDocument.h"
#include "InspectorInstrumentation.h"
#include "LayoutIntegrationLineLayout.h"
#include "LegacyRenderSVGForeignObject.h"
#include "LegacyRenderSVGImage.h"
#include "LegacyRenderSVGResourceClipper.h"
#include "LegacyRenderSVGRoot.h"
#include "LineClampUpdater.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "OverlapTestRequestClient.h"
#include "Page.h"
#include "PaintClipPathScope.h"
#include "PaintDispatcher.h"
#include "PaintSelectionFillTracker.h"
#include "PaintTransformScope.h"
#include "PlatformMouseEvent.h"
#include "PositionedLayoutConstraints.h"
#include "ReferencedSVGResources.h"
#include "RenderAncestorIterator.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderFragmentContainer.h"
#include "RenderFragmentedFlow.h"
#include "RenderHTMLCanvas.h"
#include "RenderImage.h"
#include "RenderIterator.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerFilters.h"
#include "RenderLayerInlines.h"
#include "RenderLayerModelObjectInlines.h"
#include "RenderLayerSVGAdditionsInlines.h"
#include "RenderLayerScrollableArea.h"
#include "RenderMarquee.h"
#include "RenderMultiColumnFlow.h"
#include "RenderObjectInlines.h"
#include "RenderReplica.h"
#include "RenderSVGForeignObject.h"
#include "RenderSVGHiddenContainer.h"
#include "RenderSVGInline.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGResourceClipper.h"
#include "RenderSVGResourceContainer.h"
#include "RenderSVGRoot.h"
#include "RenderSVGText.h"
#include "RenderSVGViewportContainer.h"
#include "RenderScrollbar.h"
#include "RenderScrollbarPart.h"
#include "RenderTableCell.h"
#include "RenderTableRow.h"
#include "RenderText.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "RenderTreeAsText.h"
#include "RenderTreeMutationDisallowedScope.h"
#include "RenderView.h"
#include "SVGClipPathElement.h"
#include "SVGFilterElement.h"
#include "SVGNames.h"
#include "ScrollAnimator.h"
#include "ScrollSnapOffsetsInfo.h"
#include "Scrollbar.h"
#include "ScrollbarTheme.h"
#include "ScrollbarUpdateScope.h"
#include "ScrollingCoordinator.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SourceGraphic.h"
#include "SpatialPortalController.h"
#include "StyleAdjuster.h"
#include "StyleAttributeMutationScope.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StylePrimitiveNumericTypes+EvaluationMinimum.h"
#include "StyleProperties.h"
#include "StyleResolver.h"
#include "StyleScaleTransformFunction.h"
#include "StyleTransformResolver.h"
#include "StyleTranslateTransformFunction.h"
#include "Styleable.h"
#include "TransformOperationData.h"
#include "TransformationMatrix.h"
#include "ViewTransition.h"
#include "WheelEventTestMonitor.h"
#include <ranges>
#include <stdio.h>
#include <wtf/HexNumber.h>
#include <wtf/MonotonicTime.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorBackdropContext.h>
#endif

namespace WebCore {

using namespace HTMLNames;

class ClipRects : public RefCounted<ClipRects> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(ClipRects);
public:
    NODELETE static Ref<ClipRects> create()
    {
        return adoptRef(*new ClipRects);
    }

    NODELETE static Ref<ClipRects> create(const ClipRects& other)
    {
        return adoptRef(*new ClipRects(other));
    }

    NODELETE void reset()
    {
        m_overflowClipRect.reset();
        m_fixedClipRect.reset();
        m_posClipRect.reset();
        m_fixed = false;
    }

    NODELETE const ClipRect& overflowClipRect() const { return m_overflowClipRect; }
    NODELETE void setOverflowClipRect(const ClipRect& clipRect) { m_overflowClipRect = clipRect; }

    NODELETE const ClipRect& fixedClipRect() const { return m_fixedClipRect; }
    NODELETE void setFixedClipRect(const ClipRect& clipRect) { m_fixedClipRect = clipRect; }

    NODELETE const ClipRect& posClipRect() const { return m_posClipRect; }
    NODELETE void setPosClipRect(const ClipRect& clipRect) { m_posClipRect = clipRect; }

    NODELETE bool fixed() const { return m_fixed; }
    NODELETE void setFixed(bool fixed) { m_fixed = fixed; }

    NODELETE void setOverflowClipRectAffectedByRadius() { m_overflowClipRect.setAffectedByRadius(true); }

    NODELETE bool operator==(const ClipRects& other) const
    {
        return m_overflowClipRect == other.overflowClipRect()
            && m_fixedClipRect == other.fixedClipRect()
            && m_posClipRect == other.posClipRect()
            && m_fixed == other.fixed();
    }

    NODELETE ClipRects& operator=(const ClipRects& other)
    {
        m_overflowClipRect = other.overflowClipRect();
        m_fixedClipRect = other.fixedClipRect();
        m_posClipRect = other.posClipRect();
        m_fixed = other.fixed();
        return *this;
    }

private:
    ClipRects() = default;

    ClipRects(const LayoutRect& clipRect)
        : m_overflowClipRect(clipRect)
        , m_fixedClipRect(clipRect)
        , m_posClipRect(clipRect)
    {
    }

    ClipRects(const ClipRects& other)
        : RefCounted()
        , m_fixed(other.fixed())
        , m_overflowClipRect(other.overflowClipRect())
        , m_fixedClipRect(other.fixedClipRect())
        , m_posClipRect(other.posClipRect())
    {
    }

    bool m_fixed { false };
    ClipRect m_overflowClipRect;
    ClipRect m_fixedClipRect;
    ClipRect m_posClipRect;
};

class ClipRectsCache {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(ClipRectsCache);
public:
    ClipRectsCache()
    {
#if ASSERT_ENABLED
        for (int i = 0; i < NumCachedClipRectsTypes; ++i) {
            m_clipRectsRoot[i] = nullptr;
        }
#endif

    }

    NODELETE ClipRects* getClipRects(const RenderLayer::ClipRectsContext& context) const
    {
        return m_clipRects[getIndex(context.clipRectsType, context.respectOverflowClip())].get();
    }

    void setClipRects(ClipRectsType clipRectsType, bool respectOverflowClip, RefPtr<ClipRects>&& clipRects)
    {
        m_clipRects[getIndex(clipRectsType, respectOverflowClip)] = WTF::move(clipRects);
    }

#if ASSERT_ENABLED
    std::array<const RenderLayer*, NumCachedClipRectsTypes> m_clipRectsRoot;
#endif
private:
    NODELETE unsigned getIndex(ClipRectsType clipRectsType, bool respectOverflowClip) const
    {
        unsigned index = static_cast<unsigned>(clipRectsType);
        if (respectOverflowClip)
            index += static_cast<unsigned>(NumCachedClipRectsTypes);
        ASSERT_WITH_SECURITY_IMPLICATION(index < NumCachedClipRectsTypes * 2);
        return index;
    }

    std::array<RefPtr<ClipRects>, NumCachedClipRectsTypes * 2> m_clipRects;
};

void makeMatrixRenderable(TransformationMatrix& matrix, bool has3DRendering)
{
    if (!has3DRendering)
        matrix.makeAffine();
}

#if !LOG_DISABLED
static TextStream& operator<<(TextStream& ts, const ClipRects& clipRects)
{
    TextStream::GroupScope scope(ts);
    ts << indent << "ClipRects\n"_s;
    ts << indent << "  overflow  : "_s << clipRects.overflowClipRect() << '\n';
    ts << indent << "  fixed     : "_s << clipRects.fixedClipRect() << '\n';
    ts << indent << "  positioned: "_s << clipRects.posClipRect() << '\n';

    return ts;
}

#endif

NODELETE static ScrollingScope nextScrollingScope()
{
    static ScrollingScope currentScope = 0;
    return ++currentScope;
}

RenderLayer::RenderLayer(RenderLayerModelObject& renderer)
    : m_isRenderViewLayer(renderer.isRenderView())
    , m_forcedStackingContext(renderer.isRenderMedia())
    , m_isNormalFlowOnly(false)
    , m_isCSSStackingContext(false)
    , m_canBeBackdropRoot(false)
    , m_hasBackdropFilterDescendantsWithoutRoot(false)
    , m_isOpportunisticStackingContext(false)
    , m_zOrderListsDirty(false)
    , m_normalFlowListDirty(true)
    , m_hadNegativeZOrderList(false)
    , m_inResizeMode(false)
    , m_hasSelfPaintingLayerDescendant(false)
    , m_hasSelfPaintingLayerDescendantDirty(false)
    , m_hasViewportConstrainedDescendant(false)
    , m_hasViewportConstrainedDescendantStatusDirty(false)
    , m_usedTransparency(false)
    , m_paintingInsideReflection(false)
    , m_visibleContentStatusDirty(true)
    , m_hasVisibleContent(false)
    , m_visibleDescendantStatusDirty(false)
    , m_hasVisibleDescendant(false)
    , m_isFixedIntersectingViewport(false)
    , m_behavesAsFixed(false)
    , m_3DTransformedDescendantStatusDirty(true)
    , m_has3DTransformedDescendant(false)
    , m_hasCompositingDescendant(false)
    , m_hasCompositedNonContainedDescendants(false)
    , m_hasCompositedScrollingAncestor(false)
    , m_hasFixedContainingBlockAncestor(false)
    , m_hasTransformedAncestor(false)
    , m_has3DTransformedAncestor(false)
    , m_insideSVGForeignObject(false)
    , m_indirectCompositingReason(static_cast<unsigned>(IndirectCompositingReason::None))
    , m_viewportConstrainedNotCompositedReason(NoNotCompositedReason)
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    , m_layerListMutationAllowed(true)
#endif
    , m_blendMode(static_cast<unsigned>(BlendMode::Normal))
    , m_hasNotIsolatedCompositedBlendingDescendants(false)
    , m_hasNotIsolatedBlendingDescendants(false)
    , m_hasNotIsolatedBlendingDescendantsStatusDirty(false)
    , m_renderer(renderer)
{
    if (renderer.isSVGLayerAwareRenderer() && renderer.pageSettings().layerBasedSVGEngineEnabled)
        lazyInitialize(m_svgData, makeUnique<SVGData>());

    setIsNormalFlowOnly(shouldBeNormalFlowOnly());
    setIsCSSStackingContext(shouldBeCSSStackingContext());
    updateEstablishesBlendingIsolationGroup();
    setCanBeBackdropRoot(computeCanBeBackdropRoot());
    setNeedsPositionUpdate();

    m_isSelfPaintingLayer = shouldBeSelfPaintingLayer();

    if (isRenderViewLayer())
        m_boxScrollingScope = m_contentsScrollingScope = nextScrollingScope();

    auto needsVisibleContentStatusUpdate = [&]() {
        if (renderer.firstChild())
            return false;

        // Leave m_visibleContentStatusDirty = true in any case. The associated renderer needs to be inserted into the
        // render tree, before we can determine the visible content status. The visible content status of a SVG renderer
        // depends on its ancestors (all children of RenderSVGHiddenContainer are recursively invisible, no matter what).
        if (m_svgData)
            return false;

        //  We need the parent to know if we have skipped content or content-visibility root.
        if (renderer.style().isSkippedRootOrSkippedContent() && !renderer.parent())
            return false;
        return true;
    }();

    if (needsVisibleContentStatusUpdate) {
        m_visibleContentStatusDirty = false;
        m_hasVisibleContent = renderer.usedStyle().visibility() == UsedVisibility::Visible;
    }
}

RenderLayer::~RenderLayer()
{
    if (inResizeMode())
        protect(renderer().frame().eventHandler())->resizeLayerDestroyed();

    if (m_reflection)
        removeReflection();

    clearLayerScrollableArea();
    clearLayerFilters();
    clearLayerClipPath();

    // Child layers will be deleted by their corresponding render objects, so
    // we don't need to delete them ourselves.

    clearBacking({ }, true);

    removeClipperClientIfNeeded();

    // Layer and all its children should be removed from the tree before destruction.
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(renderer().renderTreeBeingDestroyed() || !parent());
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(renderer().renderTreeBeingDestroyed() || !firstChild());
}

void RenderLayer::removeClipperClientIfNeeded() const
{
    WTF::switchOn(renderer().style().clipPath(),
        [&](const Style::ReferencePath& clipPath) {
            if (CheckedPtr clipperRenderer = ReferencedSVGResources::referencedClipperRenderer(protect(renderer().treeScopeForSVGReferences()), clipPath))
                clipperRenderer->removeClientFromCache(renderer());
        },
        [](const auto&) { }
    );
}

void RenderLayer::addChild(RenderLayer& child, RenderLayer* beforeChild)
{
    CheckedPtr prevSibling = beforeChild ? beforeChild->previousSibling() : lastChild();
    if (prevSibling) {
        child.setPreviousSibling(prevSibling);
        prevSibling->setNextSibling(&child);
        ASSERT(prevSibling != &child);
    } else
        setFirstChild(&child);

    if (beforeChild) {
        beforeChild->setPreviousSibling(&child);
        child.setNextSibling(beforeChild);
        ASSERT(beforeChild != &child);
    } else
        setLastChild(&child);

    child.m_parent = this;
    child.setSelfAndDescendantsNeedPositionUpdate();

    dirtyPaintOrderListsOnChildChange(child);

    child.updateAncestorDependentState();
    dirtyAncestorChainVisibleDescendantStatus();
    child.updateDescendantDependentFlags();

    if (child.isSelfPaintingLayer() || child.hasSelfPaintingLayerDescendant())
        setAncestorChainHasSelfPaintingLayerDescendant();

    if (child.isViewportConstrained() || child.m_hasViewportConstrainedDescendant)
        setAncestorChainHasViewportConstrainedDescendant();

    if (compositor().hasContentCompositingLayers())
        setDescendantsNeedCompositingRequirementsTraversal();

    child.propagateCompositingDirtyFlagsToAncestors();

    if (child.hasBlendMode() || (child.hasNotIsolatedBlendingDescendants() && !child.isolatesBlending()))
        updateAncestorChainHasBlendingDescendants(); // Why not just dirty?

#if ENABLE(ASYNC_SCROLLING)
    if (child.hasDescendantNeedingEventRegionUpdate() || (child.isComposited() && child.backing()->needsEventRegionUpdate()))
        child.setAncestorsHaveDescendantNeedingEventRegionUpdate();
#endif
}

void RenderLayer::removeChild(RenderLayer& oldChild)
{
    if (!renderer().renderTreeBeingDestroyed() && !isReflectionLayer(oldChild))
        protect(compositor())->layerWillBeRemoved(*this, oldChild);

    // remove the child
    CheckedPtr previousSibling = oldChild.previousSibling();
    CheckedPtr nextSibling = oldChild.nextSibling();
    if (previousSibling)
        previousSibling->setNextSibling(nextSibling);
    if (nextSibling)
        nextSibling->setPreviousSibling(previousSibling);

    if (m_first == &oldChild)
        m_first = nextSibling;
    if (m_last == &oldChild)
        m_last = previousSibling;

    dirtyPaintOrderListsOnChildChange(oldChild);

    oldChild.setPreviousSibling(nullptr);
    oldChild.setNextSibling(nullptr);
    oldChild.m_parent = nullptr;

    oldChild.updateDescendantDependentFlags();
    if (oldChild.m_hasVisibleContent || oldChild.m_hasVisibleDescendant)
        dirtyAncestorChainVisibleDescendantStatus();

    if (oldChild.isSelfPaintingLayer() || oldChild.hasSelfPaintingLayerDescendant())
        dirtyAncestorChainHasSelfPaintingLayerDescendantStatus();

    if (oldChild.isViewportConstrained() || oldChild.m_hasViewportConstrainedDescendant)
        dirtyAncestorChainHasViewportConstrainedDescendantStatus();

    if (compositor().hasContentCompositingLayers())
        setDescendantsNeedCompositingRequirementsTraversal();

    if (oldChild.hasBlendMode() || (oldChild.hasNotIsolatedBlendingDescendants() && !oldChild.isolatesBlending()))
        dirtyAncestorChainHasBlendingDescendants();
    if (renderer().usedStyle().visibility() != UsedVisibility::Visible)
        dirtyVisibleContentStatus();
}

void RenderLayer::dirtyPaintOrderListsOnChildChange(RenderLayer& child)
{
    if (child.isNormalFlowOnly())
        dirtyNormalFlowList();

    if (!isReflectionLayer(child) && (!child.isNormalFlowOnly() || child.firstChild())) {
        // Dirty the z-order list in which we are contained. The stackingContext() can be null in the
        // case where we're building up generated content layers. This is ok, since the lists will start
        // off dirty in that case anyway.
        child.dirtyStackingContextZOrderLists();
    }

    // SVG layers that are not normal-flow-only still need to dirty the parent's
    // SVG children DOM order list. dirtyNormalFlowList() handles this for normal-flow
    // children, and dirtyStackingContextZOrderLists() dirties the stacking context
    // ancestor (not necessarily this layer). Without this, adding a new child layer
    // to an SVG container would leave the container's SVG children list stale.
    if (m_svgData && child.renderer().isSVGLayerAwareRenderer() && !child.isNormalFlowOnly())
        dirtyChildrenInDOMOrderForSVG();
}

void RenderLayer::insertOnlyThisLayer()
{
    if (!m_parent && renderer().parent()) {
        // We need to connect ourselves when our renderer() has a parent.
        // Find our enclosingLayer and add ourselves.
        CheckedPtr parentLayer = renderer().layerParent();
        if (!parentLayer)
            return;

        CheckedPtr beforeChild = parentLayer->reflectionLayer() != this ? renderer().layerNextSibling(*parentLayer) : nullptr;
        parentLayer->addChild(*this, beforeChild);
    }

    // Remove all descendant layers from the hierarchy and add them to the new position.
    for (CheckedRef child : childrenOfType<RenderElement>(renderer()))
        child->moveLayers(*this);

    // Clear out all the clip rects.
    clearClipRectsIncludingDescendants();
}

bool RenderLayer::removeOnlyThisLayer()
{
    if (!m_parent)
        return false;

    CheckedPtr parentLayer = parent();
    protect(compositor())->layerWillBeRemoved(*parentLayer, *this);

    // Dirty the clip rects.
    clearClipRectsIncludingDescendants();

    CheckedPtr nextSib = nextSibling();

    // Remove the child reflection layer before moving other child layers.
    // The reflection layer should not be moved to the parent.
    if (CheckedPtr reflectionLayer = this->reflectionLayer())
        removeChild(*reflectionLayer);

    // Now walk our kids and reattach them to our parent.
    CheckedPtr current = m_first.get();
    while (current) {
        CheckedPtr next = current->nextSibling();
        removeChild(*current);
        parentLayer->addChild(*current, nextSib);
        current->setRepaintStatus(RepaintStatus::NeedsFullRepaint);
        if (isComposited())
            current->updateRepaintRectsIncludingDescendants(RepaintRectsUpdate::Recompute);
        current = next;
    }

    // Remove us from the parent.
    parentLayer->removeChild(*this);
    return true;
}

static bool hasTransformRelatedPropertyForStackingContext(const RenderLayerModelObject& renderer)
{
    // RenderSVGRoot::needsHasSVGTransformFlags() also sets the flag for a viewBox, x/y, etc.
    // None of these creates a stacking context.
    if (renderer.isRenderSVGRoot())
        return renderer.style().hasTransformRelatedProperty();
    return renderer.hasTransformRelatedProperty();
}

static bool canCreateStackingContext(const RenderLayer& layer)
{
    auto& renderer = layer.renderer();
    return hasTransformRelatedPropertyForStackingContext(renderer)
        || renderer.hasClipPath()
        || renderer.hasFilter()
        || renderer.hasMask()
        || renderer.hasBackdropFilter()
#if HAVE(CORE_MATERIAL)
        || renderer.hasAppleVisualEffect()
#endif
        || renderer.hasBlendMode()
        || renderer.isTransparent()
        || renderer.requiresRenderingConsolidationForViewTransition()
        || renderer.isRenderViewTransitionCapture()
        || renderer.isPositioned() // Note that this only creates stacking context in conjunction with explicit z-index.
        || renderer.hasReflection()
        || renderer.style().isolation() != Isolation::Auto
        || renderer.shouldApplyPaintContainment()
        || !renderer.style().usedZIndex().isAuto()
        || renderer.style().willChange().canCreateStackingContext()
        || layer.establishesTopLayer()
        || (renderer.isSVGLayerAwareDescendantRenderer() && renderer.pageSettings().layerBasedSVGEngineEnabled);
}

bool RenderLayer::shouldBeNormalFlowOnly() const
{
    if (canCreateStackingContext(*this))
        return false;

    return renderer().hasNonVisibleOverflow()
        || renderer().isRenderHTMLCanvas()
        || renderer().isRenderVideo()
        || renderer().isRenderEmbeddedObject()
        || renderer().isRenderIFrame()
        || renderer().isRenderSVGRoot()
#if ENABLE(SPATIAL_SCENE_SELECTION)
        || renderer().style().prefersSpatialSceneLayer()
#endif
        || (renderer().style().specifiesColumns() && !isRenderViewLayer())
        || renderer().isRenderFragmentedFlow();
}

bool RenderLayer::shouldBeCSSStackingContext() const
{
    return !renderer().style().usedZIndex().isAuto() || shouldBeCSSStackingContextIgnoringZIndex();
}

bool RenderLayer::shouldBeCSSStackingContextIgnoringZIndex() const
{
    return renderer().shouldApplyLayoutContainment()
        || renderer().shouldApplyPaintContainment()
        || renderer().requiresRenderingConsolidationForViewTransition()
        || renderer().isRenderViewTransitionCapture()
        || renderer().isViewTransitionRoot()
        || renderer().isViewTransitionContainingBlock()
        || isRenderViewLayer();
}

bool RenderLayer::computeCanBeBackdropRoot() const
{
    if (!renderer().settings().cssUnprefixedBackdropFilterEnabled())
        return false;

    // In order to match other impls and not the spec, the document element should
    // only be a backdrop root (and be isolated from the base background color) if
    // another group rendering effect is present.
    // https://github.com/w3c/fxtf-drafts/issues/557
    return isRenderViewLayer()
        || renderer().isTransparent()
        || renderer().hasBackdropFilter()
#if HAVE(CORE_MATERIAL)
        || renderer().hasAppleVisualEffect()
#endif
        || renderer().hasClipPath()
        || renderer().hasFilter()
        || renderer().hasBlendMode()
        || renderer().hasMask()
        || (renderer().requiresRenderingConsolidationForViewTransition() && !renderer().isDocumentElementRenderer())
        || renderer().style().willChange().canBeBackdropRoot();
}

RenderLayer* RenderLayer::enclosingBackdropRoot() const
{
    // https://drafts.csswg.org/filter-effects-2/#BackdropRoot
    // Root eligibility is independent of whether descendants have been composited.
    for (auto* ancestor = parent(); ancestor; ancestor = ancestor->parent()) {
        if (ancestor->canBeBackdropRoot())
            return ancestor;
    }
    return nullptr;
}

bool RenderLayer::setIsNormalFlowOnly(bool isNormalFlowOnly)
{
    if (isNormalFlowOnly == m_isNormalFlowOnly)
        return false;

    m_isNormalFlowOnly = isNormalFlowOnly;

    if (CheckedPtr p = parent())
        p->dirtyNormalFlowList();
    dirtyStackingContextZOrderLists();
    return true;
}

void RenderLayer::isStackingContextChanged()
{
    dirtyStackingContextZOrderLists();
    setSelfAndDescendantsNeedPositionUpdate();
    if (isStackingContext())
        dirtyZOrderLists();
    else
        clearZOrderLists();
}

bool RenderLayer::setIsOpportunisticStackingContext(bool isStacking)
{
    bool wasStacking = isStackingContext();
    m_isOpportunisticStackingContext = isStacking;
    if (wasStacking == isStackingContext())
        return false;

    isStackingContextChanged();
    return true;
}

bool RenderLayer::setIsCSSStackingContext(bool isCSSStackingContext)
{
    bool wasStacking = isStackingContext();
    m_isCSSStackingContext = isCSSStackingContext;
    if (wasStacking == isStackingContext())
        return false;

    isStackingContextChanged();
    return true;
}

bool RenderLayer::setCanBeBackdropRoot(bool canBeBackdropRoot)
{
    if (m_canBeBackdropRoot == canBeBackdropRoot)
        return false;
    m_canBeBackdropRoot = canBeBackdropRoot;
    return true;
}

RenderLayer* RenderLayer::stackingContext() const
{
    auto* layer = parent();
    while (layer && !layer->isStackingContext())
        layer = layer->parent();

    ASSERT(!layer || layer->isStackingContext());
    ASSERT_IMPLIES(establishesTopLayer(), !layer || layer == renderer().view().layer());
    return layer;
}

void RenderLayer::dirtyZOrderLists()
{
    ASSERT_WITH_SECURITY_IMPLICATION(layerListMutationAllowed());
    ASSERT(isStackingContext());

    if (m_posZOrderList)
        m_posZOrderList->clear();
    if (m_negZOrderList)
        m_negZOrderList->clear();
    m_zOrderListsDirty = true;

    if (m_svgData)
        dirtyChildrenInDOMOrderForSVG();

    // FIXME: Ideally, we'd only dirty if the lists changed.
    if (hasCompositingDescendant())
        setNeedsCompositingPaintOrderChildrenUpdate();
}

void RenderLayer::dirtyStackingContextZOrderLists()
{
    if (CheckedPtr sc = stackingContext())
        sc->dirtyZOrderLists();
}

void RenderLayer::dirtyHiddenStackingContextAncestorZOrderLists()
{
    for (CheckedPtr sc = stackingContext(); sc; sc = sc->stackingContext()) {
        sc->dirtyZOrderLists();
        if (sc->hasVisibleContent())
            break;
    }
}

bool RenderLayer::willCompositeClipPath() const
{
    if (!isComposited())
        return false;

    if (!renderer().hasClipPath())
        return false;

    if (renderer().hasMask())
        return false;

    return GraphicsLayer::supportsLayerType(GraphicsLayer::Type::Shape);
}

void RenderLayer::dirtyNormalFlowList()
{
    ASSERT_WITH_SECURITY_IMPLICATION(layerListMutationAllowed());

    if (m_normalFlowList)
        m_normalFlowList->clear();
    m_normalFlowListDirty = true;

    if (m_svgData)
        dirtyChildrenInDOMOrderForSVG();

    if (hasCompositingDescendant())
        setNeedsCompositingPaintOrderChildrenUpdate();
}

void RenderLayer::updateNormalFlowList()
{
    if (!m_normalFlowListDirty)
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(layerListMutationAllowed());

    for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
        // Ignore non-overflow layers and reflections.
        if (child->isNormalFlowOnly() && !isReflectionLayer(*child)) {
            if (!m_normalFlowList)
                lazyInitialize(m_normalFlowList, makeUnique<Vector<RenderLayer*>>());
            m_normalFlowList->append(child.get());
            child->setWasIncludedInZOrderTree();
        }
    }

    if (m_normalFlowList)
        m_normalFlowList->shrinkToFit();

    m_normalFlowListDirty = false;
}

void RenderLayer::rebuildZOrderLists()
{
    ASSERT_WITH_SECURITY_IMPLICATION(layerListMutationAllowed());
    ASSERT(isDirtyStackingContext());

    OptionSet<Compositing> childDirtyFlags;
    rebuildZOrderLists(m_posZOrderList, m_negZOrderList, childDirtyFlags);
    m_zOrderListsDirty = false;

    bool hasNegativeZOrderList = m_negZOrderList && m_negZOrderList->size();
    // Having negative z-order lists affect whether a compositing layer needs a foreground layer.
    // Ideally we'd only trigger this when having z-order children changes, but we blow away the old z-order
    // lists on dirtying so we don't know the old state.
    if (hasNegativeZOrderList != m_hadNegativeZOrderList) {
        m_hadNegativeZOrderList = hasNegativeZOrderList;
        if (isComposited())
            setNeedsCompositingConfigurationUpdate();
    }

    // Building lists may have added layers with dirty flags, so make sure we propagate dirty bits up the tree.
    if (m_compositingDirtyBits.containsAll({ Compositing::DescendantsNeedRequirementsTraversal, Compositing::DescendantsNeedBackingAndHierarchyTraversal }))
        return;

    if (childDirtyFlags.containsAny(computeCompositingRequirementsFlags()))
        setDescendantsNeedCompositingRequirementsTraversal();

    if (childDirtyFlags.containsAny(updateBackingOrHierarchyFlags()))
        setDescendantsNeedUpdateBackingAndHierarchyTraversal();
}

void RenderLayer::rebuildZOrderLists(std::unique_ptr<Vector<RenderLayer*>>& posZOrderList, std::unique_ptr<Vector<RenderLayer*>>& negZOrderList, OptionSet<Compositing>& accumulatedDirtyFlags)
{
    for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
        if (!isReflectionLayer(*child))
            child->collectLayers(posZOrderList, negZOrderList, accumulatedDirtyFlags);
    }

    auto compareZIndex = [] (const RenderLayer* first, const RenderLayer* second) -> bool {
        return first->zIndex() < second->zIndex();
    };

    // Sort the two lists.
    if (posZOrderList) {
        std::stable_sort(posZOrderList->begin(), posZOrderList->end(), compareZIndex);
        posZOrderList->shrinkToFit();
    }

    if (negZOrderList) {
        std::stable_sort(negZOrderList->begin(), negZOrderList->end(), compareZIndex);
        negZOrderList->shrinkToFit();
    }

    if (isRenderViewLayer() && renderer().document().hasTopLayerElement()) {
        auto topLayerLayers = topLayerRenderLayers(protect(renderer().view()));
        if (topLayerLayers.size()) {
            if (!posZOrderList)
                posZOrderList = makeUnique<Vector<RenderLayer*>>();
            posZOrderList->appendVector(topLayerLayers);
        }
    }

    if (isRenderViewLayer() && renderer().document().hasViewTransitionPseudoElementTree()) {
        if (WeakPtr viewTransitionContainingBlock = renderer().view().viewTransitionContainingBlock(); viewTransitionContainingBlock && viewTransitionContainingBlock->hasLayer()) {
            if (!posZOrderList)
                posZOrderList = makeUnique<Vector<RenderLayer*>>();
            posZOrderList->append(viewTransitionContainingBlock->layer());
        }
    }
}

void RenderLayer::removeSelfFromCompositor()
{
    if (CheckedPtr parent = this->parent())
        protect(compositor())->layerWillBeRemoved(*parent, *this);
    clearBacking({ });
}

void RenderLayer::removeDescendantsFromCompositor()
{
    for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
        child->removeSelfFromCompositor();
        child->removeDescendantsFromCompositor();
    }
}

void RenderLayer::setWasOmittedFromZOrderTree()
{
    if (m_wasOmittedFromZOrderTree)
        return;

    ASSERT(!isNormalFlowOnly());
    removeSelfFromCompositor();
    setSelfAndDescendantsNeedPositionUpdate();

    // Omitting a stacking context removes the whole subtree, otherwise collectLayers will
    // visit and omit/include descendants separately.
    if (isStackingContext())
        removeDescendantsFromCompositor();

    if (compositor().hasContentCompositingLayers() && parent())
        parent()->setDescendantsNeedCompositingRequirementsTraversal();

    m_wasOmittedFromZOrderTree = true;
}

void RenderLayer::setWasIncludedInZOrderTree()
{
    if (!m_wasOmittedFromZOrderTree)
        return;

    m_wasOmittedFromZOrderTree = false;
    setSelfAndDescendantsNeedPositionUpdate();

    propagateCompositingDirtyFlagsToAncestors();
}

void RenderLayer::collectLayers(std::unique_ptr<Vector<RenderLayer*>>& positiveZOrderList, std::unique_ptr<Vector<RenderLayer*>>& negativeZOrderList, OptionSet<Compositing>& accumulatedDirtyFlags)
{
    ASSERT(!descendantDependentFlagsAreDirty());
    if (establishesTopLayer() || renderer().isViewTransitionContainingBlock())
        return;

    bool isStacking = isStackingContext();
    bool layerOrDescendantsAreVisible = m_hasVisibleContent || m_alwaysIncludedInZOrderLists || m_hasVisibleDescendant || m_hasAlwaysIncludedInZOrderListsDescendants;
    layerOrDescendantsAreVisible |= page().hasEverSetVisibilityAdjustment();
    // Normal flow layers are just painted by their enclosing layers, so they don't get put in zorder lists.
    if (!isNormalFlowOnly()) {
        if (layerOrDescendantsAreVisible) {
            auto& layerList = (zIndex() >= 0) ? positiveZOrderList : negativeZOrderList;
            if (!layerList)
                layerList = makeUnique<Vector<RenderLayer*>>();
            layerList->append(this);
            accumulatedDirtyFlags.add(m_compositingDirtyBits);
            setWasIncludedInZOrderTree();
        } else
            setWasOmittedFromZOrderTree();
    }

    // Recur into our children to collect more layers, but only if we don't establish
    // a stacking context/container.
    if (!isStacking) {
        for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
            // Ignore reflections.
            if (!isReflectionLayer(*child))
                child->collectLayers(positiveZOrderList, negativeZOrderList, accumulatedDirtyFlags);
        }
    }
}

void RenderLayer::setNeedsPositionUpdate()
{
    m_layerPositionDirtyBits.add(LayerPositionUpdates::NeedsPositionUpdate);
    for (auto* layer = parent(); layer; layer = layer->parent()) {
        if (layer->m_layerPositionDirtyBits.contains(LayerPositionUpdates::DescendantNeedsPositionUpdate))
            break;
        layer->m_layerPositionDirtyBits.add(LayerPositionUpdates::DescendantNeedsPositionUpdate);
    }
}

bool RenderLayer::needsPositionUpdate() const
{
    if (m_layerPositionDirtyBits.containsAny({ LayerPositionUpdates::NeedsPositionUpdate, LayerPositionUpdates::DescendantNeedsPositionUpdate }))
        return true;
    if (parent() && parent()->m_layerPositionDirtyBits.contains(LayerPositionUpdates::AllChildrenNeedPositionUpdate))
        return true;
    return false;
}

void RenderLayer::setSelfAndChildrenNeedPositionUpdate()
{
    setNeedsPositionUpdate();
    m_layerPositionDirtyBits.add({ LayerPositionUpdates::DescendantNeedsPositionUpdate, LayerPositionUpdates::AllChildrenNeedPositionUpdate });
}

void RenderLayer::setSelfAndDescendantsNeedPositionUpdate()
{
    setNeedsPositionUpdate();
    m_layerPositionDirtyBits.add({ LayerPositionUpdates::DescendantNeedsPositionUpdate, LayerPositionUpdates::AllDescendantsNeedPositionUpdate });
}

void RenderLayer::setAncestorsHaveCompositingDirtyFlag(Compositing flag)
{
    for (auto* layer = paintOrderParent(); layer; layer = layer->paintOrderParent()) {
        if (layer->m_compositingDirtyBits.contains(flag))
            break;
        layer->m_compositingDirtyBits.add(flag);
    }
}

void RenderLayer::propagateCompositingDirtyFlagsToAncestors()
{
    if (hasDescendantNeedingCompositingRequirementsTraversal() || needsCompositingRequirementsTraversal())
        setAncestorsHaveCompositingDirtyFlag(Compositing::HasDescendantNeedingRequirementsTraversal);

    if (hasDescendantNeedingUpdateBackingOrHierarchyTraversal() || needsUpdateBackingOrHierarchyTraversal())
        setAncestorsHaveCompositingDirtyFlag(Compositing::HasDescendantNeedingBackingOrHierarchyTraversal);
}

void RenderLayer::updateLayerListsIfNeeded()
{
    updateDescendantDependentFlags();
    updateZOrderLists();
    updateNormalFlowList();

    if (CheckedPtr reflectionLayer = this->reflectionLayer()) {
        reflectionLayer->updateZOrderLists();
        reflectionLayer->updateNormalFlowList();
    }
}

String RenderLayer::name() const
{
    if (!isReflection())
        return renderer().debugDescription();
    return makeString(renderer().debugDescription(), " (reflection)"_s);
}

void RenderLayer::contentChanged(ContentChangeType changeType, const std::optional<FloatRect>& dirtyRect)
{
    if (changeType == ContentChangeType::Canvas || changeType == ContentChangeType::Video || changeType == ContentChangeType::FullScreen || changeType == ContentChangeType::Model || changeType == ContentChangeType::HDRImage) {
        setNeedsPostLayoutCompositingUpdate();
        setNeedsCompositingConfigurationUpdate();
    }

    if (auto* backing = this->backing())
        backing->contentChanged(changeType, dirtyRect);
}

bool RenderLayer::canRender3DTransforms() const
{
    return compositor().canRender3DTransforms();
}

bool RenderLayer::shouldPaintWithFilters(OptionSet<PaintBehavior> paintBehavior) const
{
    return shouldPaintWithFilters(renderer().style().filter(), paintBehavior);
}

bool RenderLayer::shouldPaintWithFilters(const Style::Filter& filter, OptionSet<PaintBehavior> paintBehavior) const
{
    if (filter.isNone())
        return false;

    if (renderer().isLegacyRenderSVGRoot() && filter.isReferenceFilter())
        return false;

    if (CSSFilterRenderer::isIdentity(renderer(), filter))
        return false;

    if (paintBehavior.contains(PaintBehavior::RecordCanvasDrawable) && CSSFilterRenderer::hasFEImageTaintingOrigin(renderer(), filter))
        return false;

    if (paintBehavior & PaintBehavior::FlattenCompositingLayers)
        return true;

    if (isComposited() && m_backing->canCompositeFilters())
        return false;

    return true;
}

bool RenderLayer::requiresFullLayerImageForFilters() const
{
    return requiresFullLayerImageForFilters(renderer().style().filter());
}

bool RenderLayer::requiresFullLayerImageForFilters(const Style::Filter& filter) const
{
    if (!shouldPaintWithFilters(filter))
        return false;

    return filter.hasFilterThatMovesPixels();
}

OptionSet<RenderLayer::UpdateLayerPositionsFlag> RenderLayer::flagsForUpdateLayerPositions(RenderLayer& startingLayer)
{
    OptionSet<UpdateLayerPositionsFlag> flags = { CheckForRepaint };

    if (CheckedPtr parent = startingLayer.parent()) {
        if (parent->hasFixedContainingBlockAncestor() || (!parent->isRenderViewLayer() && parent->renderer().canContainFixedPositionObjects()))
            flags.add(SeenFixedContainingBlockLayer);

        if (parent->hasTransformedAncestor() || parent->transform())
            flags.add(SeenTransformedLayer);

        if (parent->has3DTransformedAncestor() || (parent->transform() && !parent->transform()->isAffine()))
            flags.add(Seen3DTransformedLayer);

        if (parent->behavesAsFixed() || (parent->renderer().isFixedPositioned() && !parent->hasFixedContainingBlockAncestor()))
            flags.add(SeenFixedLayer);

        if (parent->renderer().isStickilyPositioned())
            flags.add(SeenStickyLayer);

        if (parent->hasCompositedScrollingAncestor() || parent->hasCompositedScrollableOverflow())
            flags.add(SeenCompositedScrollingLayer);
    }

    return flags;
}

void RenderLayer::willUpdateLayerPositions()
{
    if (CheckedPtr markers = renderer().document().markersIfExists())
        markers->invalidateRectsForAllMarkers();
}

#if ENABLE(TREE_DEBUGGING)
static inline bool compositingLogEnabledRenderLayer()
{
    return LogCompositing.state == WTFLogChannelState::On;
}
#endif

void RenderLayer::updateLayerPositionsAfterStyleChange(bool environmentChanged)
{
    LOG(Compositing, "RenderLayer %p updateLayerPositionsAfterStyleChange - before", this);
#if ENABLE(TREE_DEBUGGING)
    if (compositingLogEnabledRenderLayer())
        showLayerPositionTree(this);
#endif

    auto updateLayerPositionFlags = [&](bool environmentChanged) {
        auto flags = flagsForUpdateLayerPositions(*this);
        if (environmentChanged)
            flags.add(RenderLayer::EnvironmentChanged);
        return flags;
    };

    if (environmentChanged)
        setSelfAndDescendantsNeedPositionUpdate();

    willUpdateLayerPositions();
    recursiveUpdateLayerPositions(updateLayerPositionFlags(environmentChanged));

    LOG(Compositing, "RenderLayer %p updateLayerPositionsAfterStyleChange - after", this);
#if ENABLE(TREE_DEBUGGING)
    if (compositingLogEnabledRenderLayer())
        showLayerPositionTree(this);
#endif
}

#if ASSERT_ENABLED
uint32_t gUpdatePositionsCount = 0;
uint32_t gVerifyPositionsCount = 0;
uint32_t gVisitedPositionsCount = 0;
#endif

void RenderLayer::updateLayerPositionsAfterLayout(bool didFullRepaint, bool environmentChanged)
{
    ASSERT(isRenderViewLayer());

    auto updateLayerPositionFlags = [&](bool didFullRepaint, bool environmentChanged) {
        auto flags = flagsForUpdateLayerPositions(*this);
        if (didFullRepaint) {
            flags.remove(RenderLayer::CheckForRepaint);
            flags.add(RenderLayer::NeedsFullRepaintInBacking);
        }
        if (environmentChanged)
            flags.add(RenderLayer::EnvironmentChanged);
        return flags;
    };

#if ASSERT_ENABLED
    gUpdatePositionsCount = 0;
    gVerifyPositionsCount = 0;
    gVisitedPositionsCount = 0;
#endif

    LOG_WITH_STREAM(Compositing, stream << "RenderLayer " << this << " updateLayerPositionsAfterLayout (environment changed " << environmentChanged << " - before");
#if ENABLE(TREE_DEBUGGING)
    if (compositingLogEnabledRenderLayer())
        showLayerPositionTree(root());
#endif

    if (environmentChanged)
        setSelfAndDescendantsNeedPositionUpdate();

    willUpdateLayerPositions();

    recursiveUpdateLayerPositions(updateLayerPositionFlags(didFullRepaint, environmentChanged));

    LOG(Compositing, "RenderLayer %p updateLayerPositionsAfterLayout - after", this);
#if ASSERT_ENABLED
    LOG_WITH_STREAM(Compositing, stream << "Visited " << gVisitedPositionsCount << ", updated " << gUpdatePositionsCount << " layers, and verified " << gVerifyPositionsCount << " layers");
#endif
#if ENABLE(TREE_DEBUGGING)
    if (compositingLogEnabledRenderLayer())
        showLayerPositionTree(root());
#endif
}

bool RenderLayer::ancestorLayerPositionStateChanged(OptionSet<UpdateLayerPositionsFlag> flags)
{
    return m_hasFixedContainingBlockAncestor != flags.contains(SeenFixedContainingBlockLayer)
        || m_hasTransformedAncestor != flags.contains(SeenTransformedLayer)
        || m_has3DTransformedAncestor != flags.contains(Seen3DTransformedLayer)
        || m_hasFixedAncestor != flags.contains(SeenFixedLayer)
        || m_hasPaginatedAncestor != flags.contains(UpdatePagination)
        || m_hasCompositedScrollingAncestor != flags.contains(SeenCompositedScrollingLayer)
        || m_hasStickyAncestor != flags.contains(SeenStickyLayer);
}

#define LAYER_POSITIONS_ASSERT_ENABLED ASSERT_ENABLED || ENABLE(CONJECTURE_ASSERT)
#if ASSERT_ENABLED
#if ENABLE(TREE_DEBUGGING)
#define LAYER_POSITIONS_ASSERT(assertion, ...) do { \
    if (!(assertion)) [[unlikely]] \
        showLayerPositionTree(root(), this); \
    ASSERT(assertion, __VA_ARGS__); \
} while (0)
#define LAYER_POSITIONS_ASSERT_IMPLIES(condition, assertion) do { \
    if (condition && !(assertion)) [[unlikely]] \
        showLayerPositionTree(root(), this); \
    ASSERT_IMPLIES(condition, assertion); \
} while (0)
#else
#define LAYER_POSITIONS_ASSERT(assertion, ...) ASSERT(assertion, __VA_ARGS__)
#define LAYER_POSITIONS_ASSERT_IMPLIES(condition, assertion) ASSERT_IMPLIES(condition, assertion)
#endif // ENABLE(TREE_DEBUGGING)
#elif ENABLE(CONJECTURE_ASSERT)
#define LAYER_POSITIONS_ASSERT(assertion, ...) CONJECTURE_ASSERT(assertion, __VAR_ARGS__)
#define LAYER_POSITIONS_ASSERT_IMPLIES(condition, assertion) CONJECTURE_ASSERT_IMPLIES(condition, assertion)
#else
#define LAYER_POSITIONS_ASSERT(assertion, ...) ((void)0)
#define LAYER_POSITIONS_ASSERT_IMPLIES(condition, assertion) ((void)0)
#endif

template<RenderLayer::UpdateLayerPositionsMode mode>
void RenderLayer::recursiveUpdateLayerPositions(OptionSet<UpdateLayerPositionsFlag> flags)
{
#if ASSERT_ENABLED
    if (mode == Write)
        gVisitedPositionsCount++;
#endif

    if (ancestorLayerPositionStateChanged(flags))
        flags.add(SubtreeNeedsUpdate);

    if (mode == Write && !needsPositionUpdate() && !flags.containsAny(invalidationLayerPositionsFlags())) {
#if LAYER_POSITIONS_ASSERT_ENABLED
        recursiveUpdateLayerPositions<Verify>(flags);
#endif
        return;
    }

    if (m_layerPositionDirtyBits.contains(LayerPositionUpdates::AllDescendantsNeedPositionUpdate)) {
        LAYER_POSITIONS_ASSERT(mode != Verify);
        flags.add(SubtreeNeedsUpdate);
    }

    if (updateLayerPosition(&flags, mode))
        flags.add(SubtreeNeedsUpdate);

#if ASSERT_ENABLED
    if (mode == Write)
        gUpdatePositionsCount++;
    else
        gVerifyPositionsCount++;
#endif

    if (CheckedPtr scrollableArea = m_scrollableArea) {
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !scrollableArea->hasPostLayoutScrollPosition());
        scrollableArea->applyPostLayoutScrollPositionIfNeeded();
    }

    // Clear our cached clip rect information.
    if (mode == Write)
        clearClipRects();
    else
        verifyClipRects();

    if (mode == Write && m_scrollableArea && m_scrollableArea->hasOverflowControls()) {
        // FIXME: It looks suspicious to call convertToLayerCoords here
        // as canUseOffsetFromAncestor may be true for an ancestor layer.
        auto offsetFromRoot = offsetFromAncestor(protect(root()));
#if LAYER_POSITIONS_ASSERT_ENABLED
        bool changed =
#endif
        protect(m_scrollableArea.get())->positionOverflowControls(roundedIntSize(offsetFromRoot));
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !changed);
    }

    if (mode == Write)
        updateLayerListsIfNeeded();
    else {
        LAYER_POSITIONS_ASSERT(!m_visibleDescendantStatusDirty);
        LAYER_POSITIONS_ASSERT(!m_hasSelfPaintingLayerDescendantDirty);
        LAYER_POSITIONS_ASSERT(!m_hasViewportConstrainedDescendantStatusDirty);
        LAYER_POSITIONS_ASSERT(!hasNotIsolatedBlendingDescendantsStatusDirty());
        LAYER_POSITIONS_ASSERT(!m_visibleContentStatusDirty);
    }

    if (flags & UpdatePagination) {
#if LAYER_POSITIONS_ASSERT_ENABLED
        CheckedPtr oldEnclosingPaginationLayer = m_enclosingPaginationLayer.get();
#endif
        updatePagination();
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, m_enclosingPaginationLayer.get() ==  oldEnclosingPaginationLayer);
    } else if (renderer().isRenderFragmentedFlow()) {
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, m_enclosingPaginationLayer.get() == this);
        m_enclosingPaginationLayer = *this;
        flags.add(UpdatePagination);
    } else {
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !m_enclosingPaginationLayer.get());
        m_enclosingPaginationLayer = nullptr;
    }

    if (m_svgData) {
        ASSERT_IMPLIES(!is<RenderSVGRoot>(renderer()), !renderer().isFixedPositioned());

        // Only the outermost <svg> and / <foreignObject> are potentially scrollable.
        // An SVG renderer reused as the document element (e.g. after replaceChild) can
        // scroll via normal block layout, so exclude that case.
        ASSERT_IMPLIES((is<RenderSVGModelObject>(renderer()) || is<RenderSVGText>(renderer()) || is<RenderSVGInline>(renderer())) && !renderer().isDocumentElementRenderer(), !m_scrollableArea);
    }

    auto repaintIfNecessary = [&](bool checkForRepaint) {
        if (mode == Verify) {
            WeakPtr repaintContainer = renderer().containerForRepaint().renderer.get();
            LAYER_POSITIONS_ASSERT(repaintRects() || (isSubtreeVisibilityHiddenOrOpacityZero() || !isSelfPaintingLayer()));
            LAYER_POSITIONS_ASSERT(m_repaintContainer == repaintContainer);
#if LAYER_POSITIONS_ASSERT_ENABLED
            // Cached repaint rects can lag an accelerated animated transform. Skip the repaint-rect verification in that case.
            auto styleable = Styleable::fromRenderer(renderer());
            bool runningAcceleratedTransformAnimation = styleable && styleable->isRunningAcceleratedTransformRelatedAnimation();
            LAYER_POSITIONS_ASSERT_IMPLIES(repaintRects() && !runningAcceleratedTransformAnimation, *repaintRects() == renderer().rectsForRepaintingAfterLayout(repaintContainer.get(), RepaintOutlineBounds::Yes));
            LAYER_POSITIONS_ASSERT_IMPLIES(m_svgData && !runningAcceleratedTransformAnimation, m_svgData->containerTransformForRepaintRects == computeContainerTransformForRepaintForSVG());
#endif
            return;
        }

        // FIXME: Paint offset cache does not work with RenderLayers as there is not a 1-to-1
        // mapping between them and the RenderObjects. It would be neat to enable
        // LayoutState outside the layout() phase and use it here.
        ASSERT(!renderer().view().frameView().layoutContext().isPaintOffsetCacheEnabled());

        CheckedPtr repaintContainer = renderer().containerForRepaint().renderer;

        auto oldRects = repaintRects();
        setNeedsFullRepaintIfSVGContainerTransformChanged(repaintContainer.get());
        computeRepaintRects(repaintContainer.get());
        auto newRects = repaintRects();

        if (checkForRepaint && shouldRepaintAfterLayout() && newRects) {
            auto needsFullRepaint = repaintStatus() == RepaintStatus::NeedsFullRepaint ? RequiresFullRepaint::Yes : RequiresFullRepaint::No;
            auto resolvedOldRects = valueOrDefault(oldRects);
            renderer().repaintAfterLayoutIfNeeded(SingleThreadWeakPtr<const RenderLayerModelObject> { repaintContainer.get() }, needsFullRepaint, resolvedOldRects, *newRects);
        }
    };

    repaintIfNecessary(flags.contains(CheckForRepaint));

#define UPDATE_OR_VERIFY_STATE_BIT(dest, source) \
    if (mode == Write) \
        dest = source; \
    else \
        LAYER_POSITIONS_ASSERT(dest == source);
    UPDATE_OR_VERIFY_STATE_BIT(this->m_repaintStatus, RepaintStatus::NeedsNormalRepaint);
    UPDATE_OR_VERIFY_STATE_BIT(m_hasFixedContainingBlockAncestor, flags.contains(SeenFixedContainingBlockLayer));
    UPDATE_OR_VERIFY_STATE_BIT(m_hasTransformedAncestor, flags.contains(SeenTransformedLayer));
    UPDATE_OR_VERIFY_STATE_BIT(m_has3DTransformedAncestor, flags.contains(Seen3DTransformedLayer));
    UPDATE_OR_VERIFY_STATE_BIT(m_hasFixedAncestor, flags.contains(SeenFixedLayer));
    UPDATE_OR_VERIFY_STATE_BIT(m_hasStickyAncestor, flags.contains(SeenStickyLayer))
    UPDATE_OR_VERIFY_STATE_BIT(m_hasPaginatedAncestor, flags.contains(UpdatePagination));
    UPDATE_OR_VERIFY_STATE_BIT(m_hasCompositedScrollingAncestor, flags.contains(SeenCompositedScrollingLayer));
#undef UPDATE_OR_VERIFY_STATE_BIT

    // Update the reflection's position and size.
    if (m_reflection) {
        if (mode == Write)
            protect(m_reflection.get())->layout();
        else
            LAYER_POSITIONS_ASSERT(!m_reflection->needsLayout());

    }

    if (!isRenderViewLayer()) {
        if (renderer().canContainFixedPositionObjects())
            flags.add(SeenFixedContainingBlockLayer);

        if (transform()) {
            flags.add(SeenTransformedLayer);
            if (!transform()->isAffine())
                flags.add(Seen3DTransformedLayer);
        }
    }

    // Fixed inside transform behaves like absolute (per spec).
    if (m_hasFixedAncestor || (renderer().isFixedPositioned() && !m_hasFixedContainingBlockAncestor)) {
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, behavesAsFixed());
        setBehavesAsFixed(true);
        flags.add(SeenFixedLayer);
    }

    if (m_hasStickyAncestor || renderer().isStickilyPositioned())
        flags.add(SeenStickyLayer);

    if (hasCompositedScrollableOverflow())
        flags.add(SeenCompositedScrollingLayer);

    if (flags.containsAny(invalidationLayerPositionsFlags()) || m_layerPositionDirtyBits.contains(LayerPositionUpdates::DescendantNeedsPositionUpdate)) {
        for (CheckedPtr child = firstChild(); child; child = child->nextSibling())
            child->recursiveUpdateLayerPositions<mode>(flags);
    } else {
#if LAYER_POSITIONS_ASSERT_ENABLED
        for (RenderLayer* child = firstChild(); child; child = child->nextSibling())
            child->recursiveUpdateLayerPositions<Verify>(flags);
#endif
    }

    // FIXME: Verify?
    if (mode == Write && m_scrollableArea)
        protect(m_scrollableArea.get())->updateMarqueePosition();

    if (renderer().isFixedPositioned() && renderer().settings().acceleratedCompositingForFixedPositionEnabled()) {
        bool intersectsViewport = protect(compositor())->fixedLayerIntersectsViewport(*this);
        LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, intersectsViewport == m_isFixedIntersectingViewport);
        if (intersectsViewport != m_isFixedIntersectingViewport) {
            m_isFixedIntersectingViewport = intersectsViewport;
            setNeedsPostLayoutCompositingUpdate();
        }
    }

    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !flags.contains(ContainingClippingLayerChangedSize));
    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !flags.contains(NeedsFullRepaintInBacking));
    if (mode == Write && isComposited())
        backing()->updateAfterLayout(flags.contains(ContainingClippingLayerChangedSize), flags.contains(NeedsFullRepaintInBacking));

    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, m_layerPositionDirtyBits.isEmpty());
    ASSERT(m_backingProviderLayer == m_backingProviderLayerAtEndOfCompositingUpdate);
    clearLayerPositionDirtyBits();
}

LayoutRect RenderLayer::repaintRectIncludingNonCompositingDescendants() const
{
    LayoutRect repaintRect;
    if (m_repaintRectsValid)
        repaintRect = m_repaintRects.clippedOverflowRect;
    for (RenderLayer* child = firstChild(); child; child = child->nextSibling()) {
        // Don't include repaint rects for composited child layers; they will paint themselves and have a different origin.
        if (child->isComposited())
            continue;

        repaintRect.uniteIfNonZero(child->repaintRectIncludingNonCompositingDescendants());
    }
    return repaintRect;
}

void RenderLayer::setRepaintStatus(RepaintStatus status)
{
    if (status != m_repaintStatus) {
        m_repaintStatus = status;
        setNeedsPositionUpdate();
    }
}

void RenderLayer::setAncestorChainHasSelfPaintingLayerDescendant()
{
    for (CheckedPtr layer = this; layer; layer = layer->parent()) {
        if (layer->renderer().shouldApplyPaintContainment()) {
            layer->m_hasSelfPaintingLayerDescendant = true;
            layer->m_hasSelfPaintingLayerDescendantDirty = false;
            break;
        }
        if (!layer->m_hasSelfPaintingLayerDescendantDirty && layer->hasSelfPaintingLayerDescendant())
            break;

        layer->m_hasSelfPaintingLayerDescendantDirty = false;
        layer->m_hasSelfPaintingLayerDescendant = true;
    }
}

void RenderLayer::dirtyAncestorChainHasSelfPaintingLayerDescendantStatus()
{
    for (RenderLayer* layer = this; layer; layer = layer->parent()) {
        if (layer->m_hasSelfPaintingLayerDescendantDirty)
            break;

        layer->m_hasSelfPaintingLayerDescendantDirty = true;
        layer->setNeedsPositionUpdate();
    }
}

void RenderLayer::setAncestorChainHasViewportConstrainedDescendant()
{
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (!layer->m_hasViewportConstrainedDescendantStatusDirty && layer->m_hasViewportConstrainedDescendant)
            break;

        layer->m_hasViewportConstrainedDescendant = true;
        layer->m_hasViewportConstrainedDescendantStatusDirty = false;
    }
}

void RenderLayer::dirtyAncestorChainHasViewportConstrainedDescendantStatus()
{
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (layer->m_hasViewportConstrainedDescendantStatusDirty)
            break;

        layer->m_hasViewportConstrainedDescendantStatusDirty = true;
    }
}

std::optional<LayoutRect> RenderLayer::cachedClippedOverflowRect() const
{
    if (!m_repaintRectsValid)
        return std::nullopt;

    return m_repaintRects.clippedOverflowRect;
}

bool RenderLayer::scheduledFullRepaintCoversContentPaintedBy(const RenderLayer& paintingLayer) const
{
    // Only NeedsFullRepaint is repainted in full after layout, and only within this layer's visual overflow.
    if (!isSelfPaintingLayer() || m_repaintStatus != RepaintStatus::NeedsFullRepaint)
        return false;
    if (&paintingLayer == this)
        return true;
    auto paintingLayerRect = paintingLayer.cachedClippedOverflowRect();
    auto layerRect = cachedClippedOverflowRect();
    return paintingLayerRect && layerRect && paintingLayer.repaintContainer() == repaintContainer() && layerRect->contains(*paintingLayerRect);
}

void RenderLayer::computeRepaintRects(const RenderLayerModelObject* repaintContainer)
{
    ASSERT(!m_visibleContentStatusDirty);

    if (isSubtreeVisibilityHiddenOrOpacityZero() || !isSelfPaintingLayer())
        clearRepaintRects();
    else
        setRepaintRects(renderer().rectsForRepaintingAfterLayout(repaintContainer, RepaintOutlineBounds::Yes));

    if (m_svgData && is<RenderSVGContainer>(renderer()))
        m_svgData->containerTransformForRepaintRects = computeContainerTransformForRepaintForSVG();

    m_repaintContainer = repaintContainer;
}

void RenderLayer::updateRepaintRectsIncludingDescendants(RepaintRectsUpdate update)
{
    // FIXME: computeRepaintRects() has to walk up the parent chain for every layer to compute the rects.
    // We should make this more efficient.
    if (update == RepaintRectsUpdate::Recompute) {
        computeRepaintRects(renderer().containerForRepaint().renderer.get());
        clearClipRects(PaintingClipRects);
    } else {
        clearRepaintRects();
        m_repaintContainer = renderer().containerForRepaint().renderer.get();
    }

    for (CheckedPtr layer = firstChild(); layer; layer = layer->nextSibling())
        layer->updateRepaintRectsIncludingDescendants(update);
}

void RenderLayer::compositingStatusChanged(LayoutUpToDate layoutUpToDate)
{
    updateDescendantDependentFlags();
    if (parent() || isRenderViewLayer())
        updateRepaintRectsIncludingDescendants(RepaintRectsUpdate::Recompute);
    if (layoutUpToDate == LayoutUpToDate::No)
        setSelfAndDescendantsNeedPositionUpdate();
}

void RenderLayer::setRepaintRects(const RenderObject::RepaintRects& rects)
{
    m_repaintRects = rects;
    m_repaintRectsValid = true;
}

void RenderLayer::clearRepaintRects()
{
    m_repaintRectsValid = false;
}

void RenderLayer::updateLayerPositionsAfterOverflowScroll()
{
    willUpdateLayerPositions();

    // FIXME: why is it OK to not check the ancestors of this layer in order to
    // initialize the HasSeenViewportConstrainedAncestor and HasSeenAncestorWithOverflowClip flags?
    recursiveUpdateLayerPositionsAfterScroll(RenderLayer::IsOverflowScroll);
}

void RenderLayer::updateLayerPositionsAfterDocumentScroll()
{
    ASSERT(isRenderViewLayer());
    LOG(Scrolling, "RenderLayer::updateLayerPositionsAfterDocumentScroll");

    willUpdateLayerPositions();

    // FIXME(rdar://188839922): Enable for all configs, not just when Site Isolation is enabled.
    OptionSet<UpdateLayerPositionsAfterScrollFlag> flags;
    if (renderer().settings().siteIsolationEnabled())
        flags.add(SkipsUnconstrainedSubtrees);

    recursiveUpdateLayerPositionsAfterScroll(flags);
}

void RenderLayer::recursiveUpdateLayerPositionsAfterScroll(OptionSet<UpdateLayerPositionsAfterScrollFlag> flags)
{
    // FIXME: This shouldn't be needed, but there are some corner cases where
    // these flags are still dirty. Update so that the check below is valid.
    updateDescendantDependentFlags();

    // If we have no visible content and no visible descendants, there is no point recomputing
    // our rectangles as they will be empty. But a scroll can still move this subtree, such as
    // a hidden sticky layer, so mark it for the next update rather than leave it stale.
    if (!m_hasVisibleDescendant && !m_hasVisibleContent) {
        if (flags.containsAny({ IsOverflowScroll, HasSeenViewportConstrainedAncestor }) || isViewportConstrained() || m_hasViewportConstrainedDescendant)
            setSelfAndDescendantsNeedPositionUpdate();
        return;
    }

    // A document scroll moves only fixed and sticky layers and their descendants, so skip subtrees
    // that contain none of these layers.
    if (flags.contains(SkipsUnconstrainedSubtrees) && !flags.containsAny({ IsOverflowScroll, HasSeenViewportConstrainedAncestor }) && !isViewportConstrained() && !m_hasViewportConstrainedDescendant) {
#if LAYER_POSITIONS_ASSERT_ENABLED
        verifySkippedLayerPositionsAfterDocumentScroll();
#endif
        return;
    }

    bool positionChanged = updateLayerPosition();
    if (positionChanged)
        flags.add(HasChangedAncestor);

    if (flags.containsAny({ HasChangedAncestor, HasSeenViewportConstrainedAncestor, IsOverflowScroll }))
        clearClipRects();

    if (renderer().style().hasViewportConstrainedPosition())
        flags.add(HasSeenViewportConstrainedAncestor);

    if (renderer().hasNonVisibleOverflow())
        flags.add(HasSeenAncestorWithOverflowClip);
    
    bool shouldComputeRepaintRects = (flags.contains(HasSeenViewportConstrainedAncestor) || flags.containsAll({ IsOverflowScroll, HasSeenAncestorWithOverflowClip })) && isSelfPaintingLayer();
    // FIXME: We could track the repaint container as we walk down the tree.
    if (shouldComputeRepaintRects)
        computeRepaintRects(renderer().containerForRepaint().renderer.get());

    for (CheckedPtr child = firstChild(); child; child = child->nextSibling())
        child->recursiveUpdateLayerPositionsAfterScroll(flags);

    // We don't update our reflection as scrolling is a translation which does not change the size()
    // of an object, thus RenderReplica will still repaint itself properly as the layer position was
    // updated above.

    if (m_scrollableArea)
        protect(m_scrollableArea)->updateMarqueePosition();
}

#if LAYER_POSITIONS_ASSERT_ENABLED
void RenderLayer::verifySkippedLayerPositionsAfterDocumentScroll()
{
    LAYER_POSITIONS_ASSERT(!isViewportConstrained());
    LAYER_POSITIONS_ASSERT(!m_hasViewportConstrainedDescendantStatusDirty);

    // recursiveUpdateLayerPositionsAfterScroll() also skips invisible subtrees.
    if (!m_hasVisibleDescendant && !m_hasVisibleContent)
        return;

    if (renderer().view().frameView().layoutContext().needsLayout())
        return;

    updateLayerPosition(nullptr, Verify);

    for (auto* child = firstChild(); child; child = child->nextSibling())
        child->verifySkippedLayerPositionsAfterDocumentScroll();
}
#endif

void RenderLayer::updateBlendMode()
{
    bool hadBlendMode = static_cast<BlendMode>(m_blendMode) != BlendMode::Normal;
    if (parent() && hadBlendMode != hasBlendMode()) {
        if (hasBlendMode())
            protect(parent())->updateAncestorChainHasBlendingDescendants();
        else
            parent()->dirtyAncestorChainHasBlendingDescendants();
    }

    BlendMode newBlendMode = renderer().style().usedBlendMode();
    if (newBlendMode != static_cast<BlendMode>(m_blendMode))
        m_blendMode = static_cast<unsigned>(newBlendMode);
}

void RenderLayer::willRemoveChildWithBlendMode()
{
    parent()->dirtyAncestorChainHasBlendingDescendants();
}

void RenderLayer::updateAncestorChainHasBlendingDescendants()
{
    for (CheckedPtr layer = this; layer; layer = layer->parent()) {
        if (!layer->hasNotIsolatedBlendingDescendantsStatusDirty() && layer->hasNotIsolatedBlendingDescendants())
            break;
        layer->m_hasNotIsolatedBlendingDescendants = true;
        layer->m_hasNotIsolatedBlendingDescendantsStatusDirty = false;

        layer->updateSelfPaintingLayer();

        if (layer->m_establishesBlendingIsolationGroup)
            break;
    }
}

bool RenderLayer::computeEstablishesBlendingIsolationGroup() const
{
    if (!isCSSStackingContext())
        return false;

    if (!m_svgData)
        return true;

    CheckedRef renderer = this->renderer();
    if (renderer->createsGroup() || renderer->isRenderSVGForeignObject() || renderer->isDocumentElementRenderer())
        return true;

    CheckedRef style = renderer->style();
    if (style->isolation() != Isolation::Auto)
        return true;

    if (renderer->isRenderSVGRoot()) {
        auto zIndexApplies = [&] {
            if (renderer->isPositioned())
                return true;
            CheckedPtr parent = renderer->parent();
            return parent && parent->style().display().isFlexibleBoxIncludingDeprecatedOrGridFormattingContextBox();
        };
        return Style::Adjuster::shouldTreatAutoZIndexAsZero(style)
            || (!style->specifiedZIndex().isAuto() && zIndexApplies())
            || shouldBeCSSStackingContextIgnoringZIndex();
    }

    return renderer->hasSVGGroupingWillChangeProperty() || renderer->hasSVG3DTransformRelatedProperty();
}

void RenderLayer::updateEstablishesBlendingIsolationGroup()
{
    bool establishesBlendingIsolationGroup = computeEstablishesBlendingIsolationGroup();
    if (establishesBlendingIsolationGroup == m_establishesBlendingIsolationGroup)
        return;

    m_establishesBlendingIsolationGroup = establishesBlendingIsolationGroup;
    if (!parent())
        return;

    // Isolation only matters for compositing if there are blending descendants.
    if (hasNotIsolatedBlendingDescendantsStatusDirty() || hasNotIsolatedBlendingDescendants()) {
        setNeedsPostLayoutCompositingUpdate();
        setChildrenNeedCompositingGeometryUpdate();
    }

    if (establishesBlendingIsolationGroup) {
        if (!hasNotIsolatedBlendingDescendantsStatusDirty() && hasNotIsolatedBlendingDescendants())
            parent()->dirtyAncestorChainHasBlendingDescendants();
    } else {
        if (hasNotIsolatedBlendingDescendantsStatusDirty())
            parent()->dirtyAncestorChainHasBlendingDescendants();
        else if (hasNotIsolatedBlendingDescendants())
            protect(parent())->updateAncestorChainHasBlendingDescendants();
    }
}

void RenderLayer::dirtyAncestorChainHasBlendingDescendants()
{
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (layer->hasNotIsolatedBlendingDescendantsStatusDirty())
            break;
        
        layer->m_hasNotIsolatedBlendingDescendantsStatusDirty = true;
        layer->setNeedsPositionUpdate();
    }
}

void RenderLayer::setIntrinsicallyComposited(bool composited)
{
    m_intrinsicallyComposited = composited;
    updateAlwaysIncludedInZOrderLists();
}

void RenderLayer::updateAlwaysIncludedInZOrderLists()
{
    bool alwaysIncludedInZOrderLists = m_intrinsicallyComposited  || renderer().hasViewTransitionName();
    if (m_alwaysIncludedInZOrderLists != alwaysIncludedInZOrderLists) {
        m_alwaysIncludedInZOrderLists = alwaysIncludedInZOrderLists;
        if (alwaysIncludedInZOrderLists)
            updateAncestorChainHasAlwaysIncludedInZOrderListsDescendants();
        else
            dirtyAncestorChainHasAlwaysIncludedInZOrderListsDescendants();
        if (!hasVisibleContent() && !isNormalFlowOnly())
            dirtyHiddenStackingContextAncestorZOrderLists();
    }
}

void RenderLayer::updateAncestorChainHasAlwaysIncludedInZOrderListsDescendants()
{
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (!layer->m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty && layer->m_hasAlwaysIncludedInZOrderListsDescendants)
            break;
        layer->m_hasAlwaysIncludedInZOrderListsDescendants = true;
        layer->m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty = false;
    }
}

void RenderLayer::dirtyAncestorChainHasAlwaysIncludedInZOrderListsDescendants()
{
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (layer->m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty)
            break;

        layer->m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty = true;
    }
}

void RenderLayer::updateTransformFromStyle(TransformationMatrix& transform, const Style::ComputedStyle& style, OptionSet<Style::TransformResolverOption> options) const
{
    // Not in the tree yet (only the RenderView is legitimately parentless): no reference box to resolve against.
    if (!renderer().parent() && !renderer().isRenderView()) {
        ASSERT(!m_anchorScrollAdjustment);
        return;
    }

    // https://drafts.csswg.org/css-anchor-position-1/#default-scroll-shift
    // > After layout has been performed for abspos, it is additionally shifted by
    // > the default scroll shift, as if affected by a transform
    // > ** (before any other transforms). **
    if (m_anchorScrollAdjustment)
        transform.translate(m_anchorScrollAdjustment->width(), m_anchorScrollAdjustment->height());

    // The canvas transform positions a canvas drawable element within its canvas,
    // so it is applied outside of the element's own CSS transforms.
    if (auto canvasTransform = renderer().canvasTransform())
        transform.multiply(*canvasTransform);

    auto referenceBoxRect = snapRectToDevicePixelsIfNeeded(renderer().transformReferenceBoxRect(style), renderer());
    renderer().applyTransform(transform, style, referenceBoxRect, options);

    makeMatrixRenderable(transform, canRender3DTransforms());
}

void RenderLayer::updateTransform()
{
    bool hasTransform = isTransformed();
    bool had3DTransform = has3DTransform();

    std::optional<TransformationMatrix> oldTransform;
    if (m_transform)
        oldTransform = *m_transform;
    if (hasTransform != !!m_transform) {
        if (hasTransform)
            m_transform = makeUnique<TransformationMatrix>();
        else
            m_transform = nullptr;

        // Layers with transforms act as clip rects roots, so clear the cached clip rects here.
        clearClipRectsIncludingDescendants();
        setSelfAndDescendantsNeedPositionUpdate();
        LOG_WITH_STREAM(Compositing, stream << "Changed transform for " << this);
    }
    
    if (hasTransform) {
        m_transform->makeIdentity();
        updateTransformFromStyle(*m_transform, protect(renderer().style()), Style::TransformResolver::allTransformOperations);
    }

    if (had3DTransform != has3DTransform()) {
        dirty3DTransformedDescendantStatus();
        // Having a 3D transform affects whether enclosing perspective and preserve-3d layers composite, so trigger an update.
        setNeedsPostLayoutCompositingUpdateOnAncestors();
    }

    if (oldTransform && m_transform && *oldTransform != *m_transform) {
        LOG_WITH_STREAM(Compositing, stream << "Changed transform value for " << this << " from " << *oldTransform << " to " << *m_transform);
        setSelfAndDescendantsNeedPositionUpdate();
    }

    if (renderer().mayHaveNonScalingStrokeInSubtree())
        renderer().invalidateNonScalingStrokeCachesInSubtreeForSVG(oldTransform ? oldTransform->toAffineTransform() : AffineTransform(), m_transform ? m_transform->toAffineTransform() : AffineTransform());
}

void RenderLayer::forceStackingContextIfNeeded()
{
    if (setIsCSSStackingContext(true))
        setIsNormalFlowOnly(false);
    updateEstablishesBlendingIsolationGroup();
}

float RenderLayer::currentOpacity() const
{
    auto styleable = Styleable::fromRenderer(renderer());
    if (styleable && styleable->isRunningAcceleratedAnimationOfProperty(CSSPropertyID::Opacity)) {
        std::unique_ptr<Style::ComputedStyle> animatedStyle = renderer().animatedStyle();
        return Style::evaluate<float>(animatedStyle->opacity());
    }

    return renderer().opacity();
}

TransformationMatrix RenderLayer::currentTransform(OptionSet<Style::TransformResolverOption> options) const
{
    if (!m_transform)
        return { };

    // m_transform includes transform-origin and is affected by the choice of the transform-box.
    // Therefore we can only use the cached m_transform, if the animation doesn't alter transform-box or excludes transform-origin.

    // Query the animatedStyle() to obtain the current transformation, when accelerated transform animations are running.
    auto styleable = Styleable::fromRenderer(renderer());
    if ((styleable && styleable->isRunningAcceleratedTransformRelatedAnimation()) || !options.contains(Style::TransformResolverOption::TransformOrigin)) {
        std::unique_ptr<Style::ComputedStyle> animatedStyle = renderer().animatedStyle();

        TransformationMatrix transform;
        updateTransformFromStyle(transform, *animatedStyle, options);
        return transform;
    }

    return *m_transform;
}

TransformationMatrix RenderLayer::currentTransform() const
{
    return currentTransform(Style::TransformResolver::allTransformOperations);
}

TransformationMatrix RenderLayer::renderableTransform(OptionSet<PaintBehavior> paintBehavior) const
{
    if (!m_transform)
        return TransformationMatrix();

    if (paintBehavior & PaintBehavior::FlattenCompositingLayers) {
        // During snapshotting (e.g., for view transitions), use currentTransform(),
        // which already handles accelerated transform animations instead of relying
        // on potentially stale m_transform values.
        TransformationMatrix matrix = (paintBehavior & PaintBehavior::Snapshotting) ? currentTransform() : *m_transform;
        makeMatrixRenderable(matrix, false /* flatten 3d */);
        return matrix;
    }

    return *m_transform;
}

RenderLayer* RenderLayer::enclosingOverflowClipLayer(IncludeSelfOrNot includeSelf) const
{
    const RenderLayer* layer = (includeSelf == IncludeSelf) ? this : parent();
    while (layer) {
        if (layer->renderer().hasPotentiallyScrollableOverflow())
            return const_cast<RenderLayer*>(layer);

        layer = layer->parent();
    }
    return nullptr;
}

RenderLayer* RenderLayer::enclosingScrollContainerLayer(IncludeSelfOrNot includeSelf, BoxAxis axis) const
{
    const RenderLayer* layer = (includeSelf == IncludeSelf) ? this : parent();
    while (layer) {
        auto& renderer = layer->renderer();
        if (renderer.hasPotentiallyScrollableOverflow() && isScrollableOverflow(axis == BoxAxis::Horizontal ? renderer.style().overflowX() : renderer.style().overflowY()))
            return const_cast<RenderLayer*>(layer);

        layer = layer->parent();
    }
    return nullptr;
}

// FIXME: This is terrible. Bring back a cached bit for this someday. This crawl is going to slow down all
// painting of content inside paginated layers.
bool RenderLayer::hasCompositedLayerInEnclosingPaginationChain() const
{
    // No enclosing layer means no compositing in the chain.
    if (!m_enclosingPaginationLayer)
        return false;
    
    // If the enclosing layer is composited, we don't have to check anything in between us and that
    // layer.
    if (m_enclosingPaginationLayer->isComposited())
        return true;

    // If we are the enclosing pagination layer, then we can't be composited or we'd have passed the
    // previous check.
    if (m_enclosingPaginationLayer == this)
        return false;

    // The enclosing paginated layer is our ancestor and is not composited, so we have to check
    // intermediate layers between us and the enclosing pagination layer. Start with our own layer.
    if (isComposited())
        return true;
    
    // For normal flow layers, we can recur up the layer tree.
    if (isNormalFlowOnly())
        return parent()->hasCompositedLayerInEnclosingPaginationChain();
    
    // Otherwise we have to go up the containing block chain. Find the first enclosing
    // containing block layer ancestor, and check that.
    for (CheckedPtr containingBlock = renderer().containingBlock(); containingBlock && !is<RenderView>(*containingBlock); containingBlock = containingBlock->containingBlock()) {
        if (containingBlock->hasLayer())
            return containingBlock->layer()->hasCompositedLayerInEnclosingPaginationChain();
    }
    return false;
}

void RenderLayer::updatePagination()
{
    m_enclosingPaginationLayer = nullptr;
    
    if (!parent())
        return;
    
    // Each layer that is inside a multicolumn flow thread has to be checked individually and
    // genuinely know if it is going to have to split itself up when painting only its contents (and not any other descendant
    // layers). We track an enclosingPaginationLayer instead of using a simple bit, since we want to be able to get back
    // to that layer easily.
    if (renderer().isRenderFragmentedFlow()) {
        m_enclosingPaginationLayer = *this;
        return;
    }

    if (isNormalFlowOnly()) {
        // Content inside a transform is not considered to be paginated, since we simply
        // paint the transform multiple times in each column, so we don't have to use
        // fragments for the transformed content.
        if (parent()->isTransformed())
            m_enclosingPaginationLayer = nullptr;
        else {
            CheckedPtr paginationLayer = protect(parent())->enclosingPaginationLayer(IncludeCompositedPaginatedLayers);
            m_enclosingPaginationLayer = paginationLayer.get();
        }
        return;
    }

    // For the new columns code, we want to walk up our containing block chain looking for an enclosing layer. Once
    // we find one, then we just check its pagination status.
    for (CheckedPtr containingBlock = renderer().containingBlock(); containingBlock && !is<RenderView>(*containingBlock); containingBlock = containingBlock->containingBlock()) {
        if (containingBlock->hasLayer()) {
            // Content inside a transform is not considered to be paginated, since we simply
            // paint the transform multiple times in each column, so we don't have to use
            // fragments for the transformed content.
            if (containingBlock->layer()->isTransformed())
                m_enclosingPaginationLayer = nullptr;
            else {
                CheckedPtr paginationLayer = protect(containingBlock->layer())->enclosingPaginationLayer(IncludeCompositedPaginatedLayers);
                m_enclosingPaginationLayer = paginationLayer.get();
            }
            return;
        }
    }
}

void RenderLayer::setBehavesAsFixed(bool behavesAsFixed)
{
    if (m_behavesAsFixed != behavesAsFixed && renderer().isFixedPositioned())
        setNeedsCompositingConfigurationUpdate();

    m_behavesAsFixed = behavesAsFixed;
}

void RenderLayer::setHasVisibleContent()
{ 
    if (m_hasVisibleContent && !m_visibleContentStatusDirty) {
        ASSERT(!parent() || parent()->m_visibleDescendantStatusDirty || parent()->hasVisibleDescendant());
        return;
    }

    m_visibleContentStatusDirty = false; 
    m_hasVisibleContent = true;
    computeRepaintRects(renderer().containerForRepaint().renderer.get());
    setNeedsPositionUpdate();
    if (!isNormalFlowOnly()) {
        // We don't collect invisible layers in z-order lists if they are not composited.
        // As we became visible, we need to dirty our stacking containers ancestors to be properly
        // collected.
        dirtyHiddenStackingContextAncestorZOrderLists();
    }

    if (parent())
        parent()->dirtyAncestorChainVisibleDescendantStatus();
}

void RenderLayer::dirtyVisibleContentStatus() 
{ 
    m_visibleContentStatusDirty = true;
    setNeedsPositionUpdate();
    if (parent())
        parent()->dirtyAncestorChainVisibleDescendantStatus();
}

void RenderLayer::dirtyVisibleContentStatusIncludingAncestors()
{
    dirtyVisibleContentStatus();

    // computeHasVisibleContent() looks past a hidden layer into the children it paints, so those
    // ancestors are stale too. That walk stops at the first self-painting layer.
    if (isSelfPaintingLayer())
        return;

    for (auto* ancestor = parent(); ancestor; ancestor = ancestor->parent()) {
        if (ancestor->renderer().usedStyle().visibility() != UsedVisibility::Visible)
            ancestor->dirtyVisibleContentStatus();
        if (ancestor->isSelfPaintingLayer())
            break;
    }
}

void RenderLayer::dirtyAncestorChainVisibleDescendantStatus()
{
    setNeedsPositionUpdate();
    for (auto* layer = this; layer; layer = layer->parent()) {
        if (layer->m_visibleDescendantStatusDirty)
            break;

        layer->m_visibleDescendantStatusDirty = true;
    }
}

void RenderLayer::updateAncestorDependentState()
{
    if (m_svgData)
        updateAncestorDependentStateForSVG();

    bool insideSVGForeignObject = false;
    bool insideDrawableCanvas = false;
    bool canvasDrawable = false;

    if (renderer().document().mayHaveRenderedSVGForeignObjects()) {
        if (ancestorsOfType<LegacyRenderSVGForeignObject>(renderer()).first())
            insideSVGForeignObject = true;
        else if (m_svgData && ancestorsOfType<RenderSVGForeignObject>(renderer()).first())
            insideSVGForeignObject = true;
    }

    if (CheckedPtr renderBox = this->renderBox(); renderBox && renderer().settings().htmlInCanvasEnabled()) {
        insideDrawableCanvas = renderBox->isInsideDrawableCanvas();
        canvasDrawable = renderBox->isCanvasDrawable();
    }

    if (insideSVGForeignObject == m_insideSVGForeignObject
        && insideDrawableCanvas == m_insideDrawableCanvas
        && canvasDrawable == m_canvasDrawable)
        return;

    m_insideSVGForeignObject = insideSVGForeignObject;
    m_insideDrawableCanvas = insideDrawableCanvas;
    m_canvasDrawable = canvasDrawable;
    updateSelfPaintingLayer();
}

// A fixed layer is not composited while it has nothing to paint (RenderLayerCompositor::requiresCompositingForPosition()).
// When it gains visible content or a visible descendant, it needs to be reevaluated; otherwise it keeps painting into
// its ancestor's backing store and does not stay fixed during rubberbanding.
void RenderLayer::updateCompositingForViewportConstrainedLayerWithNoVisibleContent()
{
    if (viewportConstrainedNotCompositedReason() == NotCompositedForNoVisibleContent)
        setNeedsPostLayoutCompositingUpdate();
}

void RenderLayer::updateDescendantDependentFlags()
{
    if (m_visibleDescendantStatusDirty || m_hasSelfPaintingLayerDescendantDirty || hasNotIsolatedBlendingDescendantsStatusDirty() || m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty || m_hasViewportConstrainedDescendantStatusDirty) {
        bool hasVisibleDescendant = false;
        bool hasSelfPaintingLayerDescendant = false;
        bool hasNotIsolatedBlendingDescendants = false;
        bool hasAlwaysIncludedInZOrderListsDescendants = false;
        bool hasViewportConstrainedDescendant = false;

        if (m_hasNotIsolatedBlendingDescendantsStatusDirty) {
            m_hasNotIsolatedBlendingDescendantsStatusDirty = false;
            updateSelfPaintingLayer();
        }

        for (CheckedPtr child = firstChild(); child; child = child->nextSibling()) {
            child->updateDescendantDependentFlags();

            hasVisibleDescendant |= child->m_hasVisibleContent || child->m_hasVisibleDescendant;
            hasSelfPaintingLayerDescendant |= child->isSelfPaintingLayer() || child->hasSelfPaintingLayerDescendant();
            hasNotIsolatedBlendingDescendants |= child->hasBlendMode() || (child->hasNotIsolatedBlendingDescendants() && !child->isolatesBlending());
            hasAlwaysIncludedInZOrderListsDescendants |= child->alwaysIncludedInZOrderLists() || child->m_hasAlwaysIncludedInZOrderListsDescendants;
            hasViewportConstrainedDescendant |= child->m_hasViewportConstrainedDescendant || child->isViewportConstrained();
        }

        if (hasVisibleDescendant != m_hasVisibleDescendant) {
            m_hasVisibleDescendant = hasVisibleDescendant;
            if (!isNormalFlowOnly())
                dirtyHiddenStackingContextAncestorZOrderLists();
            updateCompositingForViewportConstrainedLayerWithNoVisibleContent();
        }
        m_visibleDescendantStatusDirty = false;
        m_hasSelfPaintingLayerDescendant = hasSelfPaintingLayerDescendant;
        m_hasSelfPaintingLayerDescendantDirty = false;
        m_hasAlwaysIncludedInZOrderListsDescendants = hasAlwaysIncludedInZOrderListsDescendants;
        m_hasAlwaysIncludedInZOrderListsDescendantsStatusDirty = false;
        m_hasViewportConstrainedDescendant = hasViewportConstrainedDescendant;
        m_hasViewportConstrainedDescendantStatusDirty = false;

        m_hasNotIsolatedBlendingDescendants = hasNotIsolatedBlendingDescendants;
    }

    if (m_visibleContentStatusDirty) {
        //  We need the parent to know if we have skipped content or content-visibility root.
        if (renderer().style().isSkippedRootOrSkippedContent() && !renderer().parent())
            return;
        bool hasVisibleContent = computeHasVisibleContent();
        if (hasVisibleContent != m_hasVisibleContent) {
            m_hasVisibleContent = hasVisibleContent;
            if (!isNormalFlowOnly()) {
                // We don't collect invisible layers in z-order lists if they are not composited.
                // As we change visibility, we need to dirty our stacking containers ancestors to be properly
                // collected.
                dirtyHiddenStackingContextAncestorZOrderLists();
            }
            updateCompositingForViewportConstrainedLayerWithNoVisibleContent();
        }
        m_visibleContentStatusDirty = false;
    }

    ASSERT(!descendantDependentFlagsAreDirty());
}

bool RenderLayer::computeHasVisibleContent() const
{
    if (m_isHiddenByOverflowTruncation)
        return false;

    if (renderer().isSkippedContent())
        return false;

    if (renderer().usedStyle().visibility() == UsedVisibility::Visible)
        return true;

    if (m_svgData && !renderer().style().filter().isNone())
        return true;

    // Layer's renderer has visibility:hidden, but a child we paint ourselves may have visibility:visible.
    auto nextRenderer = [&] (auto& renderer) -> const RenderObject* {
        for (auto* ancestor = &renderer; ancestor && ancestor != &this->renderer(); ancestor = ancestor->parent()) {
            if (auto* sibling = ancestor->nextSibling())
                return sibling;
        }
        return { };
    };
    const auto* renderer = this->renderer().firstChild();
    while (renderer) {
        if (CheckedPtr renderElement = dynamicDowncast<RenderElement>(renderer); renderElement && !renderElement->hasSelfPaintingLayer()) {
            if (renderElement->usedStyle().visibility() == UsedVisibility::Visible)
                return true;
            if (auto* firstChild = renderElement->firstChild()) {
                renderer = firstChild;
                continue;
            }
        }
        renderer = nextRenderer(*renderer);
    }
    return false;
}

static LayoutRect computeLayerPositionAndIntegralSize(const RenderLayerModelObject& renderer)
{
    if (renderer.isInlineBox())
        return { LayoutPoint(), downcast<RenderBoxModelObject>(renderer).borderBoxRectInContainer().size() };

    if (auto* boxRenderer = dynamicDowncast<RenderBox>(renderer)) {
        const auto& borderBox = boxRenderer->borderBoxRectInContainer();
        return { boxRenderer->topLeftLocation(), snappedIntSize(borderBox.size(), borderBox.location()) };
    }

    if (auto* svgModelObjectRenderer = dynamicDowncast<RenderSVGModelObject>(renderer)) {
        const auto& frameRect = svgModelObjectRenderer->frameRectEquivalent();
        return { svgModelObjectRenderer->topLeftLocationEquivalent(), enclosingIntRect(frameRect).size() };
    }

    ASSERT_NOT_REACHED();
    return { };
}

void RenderLayer::dirty3DTransformedDescendantStatus()
{
    RenderLayer* curr = stackingContext();
    if (curr)
        curr->m_3DTransformedDescendantStatusDirty = true;
        
    // This propagates up through preserve-3d hierarchies to the enclosing flattening layer.
    // Note that preserves3D() creates stacking context, so we can just run up the stacking containers.
    while (curr && curr->preserves3D()) {
        curr->m_3DTransformedDescendantStatusDirty = true;
        curr = curr->stackingContext();
    }
}

// Return true if this layer or any preserve-3d descendants have 3d.
bool RenderLayer::update3DTransformedDescendantStatus()
{
    if (m_3DTransformedDescendantStatusDirty) {
        m_has3DTransformedDescendant = false;

        updateZOrderLists();

        // Transformed or preserve-3d descendants can only be in the z-order lists, not
        // in the normal flow list, so we only need to check those.
        for (CheckedPtr layer : positiveZOrderLayers())
            m_has3DTransformedDescendant |= layer->update3DTransformedDescendantStatus();

        // Now check our negative z-index children.
        for (CheckedPtr layer : negativeZOrderLayers())
            m_has3DTransformedDescendant |= layer->update3DTransformedDescendantStatus();
        
        m_3DTransformedDescendantStatusDirty = false;
    }
    
    // If we live in a 3d hierarchy, then the layer at the root of that hierarchy needs
    // the m_has3DTransformedDescendant set.
    if (preserves3D())
        return has3DTransform() || m_has3DTransformedDescendant;

    return has3DTransform();
}

bool RenderLayer::updateLayerPosition(OptionSet<UpdateLayerPositionsFlag>* flags, UpdateLayerPositionsMode mode)
{
    auto layerRect = computeLayerPositionAndIntegralSize(renderer());
    auto localPoint = layerRect.location();

    bool geometryChanged = false;
    bool sizeChanged = false;
    if (IntSize newSize(layerRect.width().toInt(), layerRect.height().toInt()); newSize != size()) {
        geometryChanged = true;
        sizeChanged = true;
        setSize(newSize);

#if LAYER_POSITIONS_ASSERT_ENABLED
        LAYER_POSITIONS_ASSERT(mode == Write);
#else
        UNUSED_PARAM(mode);
#endif

        if (flags && renderer().hasNonVisibleOverflow())
            flags->add(ContainingClippingLayerChangedSize);

        // Trigger RenderLayerCompositor::requiresCompositingForFrame() which depends on the contentBoxRect size.
        if (compositor().hasCompositedWidgetContents(renderer()))
            setNeedsPostLayoutCompositingUpdate();
    }

    if (!renderer().isOutOfFlowPositioned()) {
        auto* ancestor = renderer().parent();
        // We must adjust our position by walking up the render tree looking for the
        // nearest enclosing object with a layer.
        while (ancestor && !ancestor->hasLayer()) {
            if (auto* boxRenderer = dynamicDowncast<RenderBox>(ancestor))
                localPoint += boxRenderer->topLeftLocationOffset();
            else if (auto* svgModelObject = dynamicDowncast<RenderSVGModelObject>(ancestor))
                localPoint += svgModelObject->locationOffsetEquivalent();
            ancestor = ancestor->parent();
        }
    }
    
    // Subtract our parent's scroll offset.
#if LAYER_POSITIONS_ASSERT_ENABLED
    std::optional<ScrollingScope> oldBoxScrollingScope = m_boxScrollingScope;
    std::optional<ScrollingScope> oldContentsScrollingScope = m_contentsScrollingScope;
#endif
    CheckedPtr<RenderLayer> positionedParent;
    if (renderer().isOutOfFlowPositioned() && (positionedParent = enclosingAncestorForPosition(renderer().style().position()))) {
        // For positioned layers, we subtract out the enclosing positioned layer's scroll offset.
        if (positionedParent->renderer().hasNonVisibleOverflow()) {
            if (CheckedPtr positionedParentScrollableArea = positionedParent->scrollableArea())
                localPoint -= toLayoutSize(positionedParentScrollableArea->scrollPosition());
        }
        if (positionedParent->renderer().isInlineBox())
            localPoint = toLayoutPoint(downcast<RenderBox>(renderer()).offsetFromContainer(positionedParent->renderer(), { }));

        ASSERT(positionedParent->contentsScrollingScope());
        m_boxScrollingScope = positionedParent->contentsScrollingScope();
    } else if (CheckedPtr parentLayer = parent()) {
        if (parentLayer->renderer().hasNonVisibleOverflow()) {
            if (CheckedPtr parentLayerScrollableArea = parentLayer->scrollableArea())
                localPoint -= toLayoutSize(parentLayerScrollableArea->scrollPosition());
        }

        ASSERT(parentLayer->contentsScrollingScope());
        m_boxScrollingScope = parentLayer->contentsScrollingScope();
    }

    if (hasCompositedScrollableOverflow()) {
        if (!m_contentsScrollingScope || m_contentsScrollingScope == m_boxScrollingScope)
            m_contentsScrollingScope = nextScrollingScope();
    } else if (!m_contentsScrollingScope || m_contentsScrollingScope != m_boxScrollingScope)
        m_contentsScrollingScope = m_boxScrollingScope;

    auto oldLocationWithoutInFlowOffset = location() - m_offsetForPosition;
    auto newLocationWithoutInFlowOffset = localPoint;

    if (renderer().isInFlowPositioned()) {
        if (auto* boxModelObject = dynamicDowncast<RenderBoxModelObject>(renderer())) {
            auto newOffset = boxModelObject->offsetForInFlowPosition();
            geometryChanged |= newOffset != m_offsetForPosition;
            m_offsetForPosition = newOffset;
            localPoint.move(m_offsetForPosition);
        }
    }

    geometryChanged |= location() != localPoint;
    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, !geometryChanged);
    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, oldBoxScrollingScope == m_boxScrollingScope);
    LAYER_POSITIONS_ASSERT_IMPLIES(mode == Verify, oldContentsScrollingScope == m_contentsScrollingScope);
    setLocation(localPoint);
    
    if (geometryChanged && compositor().hasContentCompositingLayers()) {
        if (isComposited())
            setNeedsCompositingGeometryUpdate();
        // Scrolling only changed the sticky offset (flags is null on the scroll path).
        bool onlyStickyOffsetChanged = !flags && !sizeChanged && oldLocationWithoutInFlowOffset == newLocationWithoutInFlowOffset
            && protect(compositor())->canSkipRequirementsTraversalForStickyOffsetChange(*this);
        // This layer's footprint can affect the location of a composited descendant (which may be a sibling in z-order),
        // so trigger a descendant walk from the enclosing stacking context.
        if (auto* sc = stackingContext(); sc && !onlyStickyOffsetChanged) {
            sc->setDescendantsNeedCompositingRequirementsTraversal();
            sc->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
        }
    }

    return geometryChanged;
}

TransformationMatrix RenderLayer::perspectiveTransform() const
{
    if (!renderer().hasTransformRelatedProperty())
        return { };

    CheckedRef style = renderer().style();
    if (style->perspective().isNone())
        return { };

    auto transformReferenceBoxRect = snapRectToDevicePixelsIfNeeded(renderer().transformReferenceBoxRect(style), renderer());

    TransformationMatrix transform;
    Style::TransformResolver transformResolver { transform, style };

    auto perspectiveOrigin = transformResolver.computePerspectiveOrigin(transformReferenceBoxRect);

    // In the regular case of a non-clipped, non-scrolled GraphicsLayer, all transformations
    // (via CSS 'transform' / 'perspective') are applied with respect to a predefined anchor point,
    // which depends on the chosen CSS 'transform-box' / 'transform-origin' properties.
    //
    // A transformation given by the CSS 'transform' property is applied, by translating
    // to the 'transform origin', applying the transformation, and translating back.
    // When an element specifies a CSS 'perspective' property, the perspective transformation matrix
    // that's computed here is propagated to the GraphicsLayer by calling setChildrenTransform().
    //
    // However the GraphicsLayer platform implementations (e.g. CA on macOS) apply the children transform,
    // defined on the parent, with respect to the anchor point of the parent, when rendering child elements.
    // This is wrong, as the perspective transformation (applied to a child of the element defining the
    // 3d effect), must be independent of the chosen transform-origin (the parents transform origin
    // must not affect its children).
    //
    // To circumvent this, explicitly remove the transform-origin dependency in the perspective matrix.
    auto transformOrigin = transformOriginPixelSnappedIfNeeded();

    transformResolver.unapplyTransformOrigin(transformOrigin);
    transformResolver.applyPerspective(perspectiveOrigin);
    transformResolver.applyTransformOrigin(transformOrigin);

    return transform;
}

FloatPoint3D RenderLayer::transformOriginPixelSnappedIfNeeded() const
{
    if (!renderer().hasTransformRelatedProperty())
        return { };

    CheckedRef style = renderer().style();
    auto referenceBoxRect = renderer().transformReferenceBoxRect(style);

    auto origin = Style::TransformResolver::computeTransformOrigin(style, referenceBoxRect);
    if (rendererNeedsPixelSnapping(renderer()))
        origin.setXY(roundPointToDevicePixels(LayoutPoint(origin.xy()), renderer().documentState().deviceScaleFactor));
    return origin;
}

FloatPoint RenderLayer::perspectiveOrigin() const
{
    if (!renderer().hasTransformRelatedProperty())
        return { };

    CheckedRef style = renderer().style();
    return Style::evaluate<FloatPoint>(style->perspectiveOrigin(), renderer().transformReferenceBoxRect(style).size(), style->usedZoomForLength());
}

static inline bool isContainerForPositioned(RenderLayer& layer, Style::PositionType position, bool establishesTopLayer)
{
    if (establishesTopLayer)
        return layer.isRenderViewLayer();

    switch (position) {
    case Style::PositionType::Fixed:
        return layer.renderer().canContainFixedPositionObjects();

    case Style::PositionType::Absolute:
#if ENABLE(SPATIAL_PORTAL)
    case Style::PositionType::SpatialAbsolute:
#endif
        return layer.renderer().canContainAbsolutelyPositionedObjects();
    
    default:
        ASSERT_NOT_REACHED();
        return false;
    }
}

bool RenderLayer::ancestorLayerIsInContainingBlockChain(const RenderLayer& ancestor, const RenderLayer* checkLimit) const
{
    if (&ancestor == this)
        return true;

    for (const auto* currentBlock = renderer().containingBlock(); currentBlock && !is<RenderView>(*currentBlock); currentBlock = currentBlock->containingBlock()) {
        auto* currLayer = currentBlock->layer();
        if (currLayer == &ancestor)
            return true;
        
        if (currLayer && currLayer == checkLimit)
            return false;
    }
    
    return false;
}

RenderLayer* RenderLayer::enclosingAncestorForPosition(Style::PositionType position) const
{
    auto* curr = parent();
    while (curr && !isContainerForPositioned(*curr, position, establishesTopLayer()))
        curr = curr->parent();

    ASSERT_IMPLIES(establishesTopLayer(), !curr || curr == renderer().view().layer());
    return curr;
}

RenderLayer* RenderLayer::enclosingLayerInContainingBlockOrder() const
{
    for (CheckedPtr currentBlock = renderer().containingBlock(); currentBlock; currentBlock = currentBlock->containingBlock()) {
        if (auto* layer = currentBlock->layer())
            return layer;
    }

    return nullptr;
}

RenderLayer* RenderLayer::enclosingFrameRenderLayer() const
{
    auto* ownerElement = renderer().document().ownerElement();
    if (!ownerElement)
        return nullptr;

    auto* ownerRenderer = ownerElement->renderer();
    if (!ownerRenderer)
        return nullptr;

    return ownerRenderer->enclosingLayer();
}

RenderLayer* RenderLayer::enclosingContainingBlockLayer(CrossFrameBoundaries crossFrameBoundaries) const
{
    if (auto* ancestor = enclosingLayerInContainingBlockOrder())
        return ancestor;

    if (crossFrameBoundaries == CrossFrameBoundaries::No)
        return nullptr;

    return enclosingFrameRenderLayer();
}

RenderLayer* RenderLayer::enclosingScrollableLayer(IncludeSelfOrNot includeSelf, CrossFrameBoundaries crossFrameBoundaries) const
{
    RenderTreeMutationDisallowedScope renderTreeMutationDisallowedScope;

    auto isConsideredScrollable = [](const RenderLayer& layer) {
        auto* box = dynamicDowncast<RenderBox>(layer.renderer());
        return box && box->canBeScrolledAndHasScrollableArea();
    };

    if (includeSelf == IncludeSelfOrNot::IncludeSelf && isConsideredScrollable(*this)) {
        return const_cast<RenderLayer*>(this);
    }
    
    CheckedPtr<const RenderLayer> layer = this;
    while (CheckedPtr nextLayer = layer->enclosingContainingBlockLayer(crossFrameBoundaries)) {
        if (isConsideredScrollable(*nextLayer))
            return layer->enclosingContainingBlockLayer(crossFrameBoundaries);
        layer = WTF::move(nextLayer);
    }

    return nullptr;
}

RenderLayer* RenderLayer::enclosingTransformedAncestor() const
{
    RenderLayer* curr = parent();
    while (curr && !curr->isRenderViewLayer() && !curr->transform())
        curr = curr->parent();

    return curr;
}

bool RenderLayer::shouldRepaintAfterLayout() const
{
    if (m_svgData && shouldSkipRepaintAfterLayoutForSVG())
        return false;

    if (m_repaintStatus == RepaintStatus::NeedsNormalRepaint || m_repaintStatus == RepaintStatus::NeedsFullRepaint)
        return true;

    // Composited layers that were moved during a positioned movement only
    // layout, don't need to be repainted. They just need to be recomposited.
    ASSERT(m_repaintStatus == RepaintStatus::NeedsFullRepaintForOutOfFlowMovementLayout);
    return !isComposited() || backing()->paintsIntoCompositedAncestor();
}

void RenderLayer::setBackingProviderLayer(RenderLayer* backingProvider, OptionSet<UpdateBackingSharingFlags> flags)
{
    if (backingProvider == m_backingProviderLayer) {
        ASSERT_IMPLIES(!flags.contains(UpdateBackingSharingFlags::DuringCompositingUpdate), backingProvider == m_backingProviderLayerAtEndOfCompositingUpdate);
        return;
    }

    if (!renderer().renderTreeBeingDestroyed())
        clearClipRectsIncludingDescendants();

    m_backingProviderLayer = backingProvider;
    if (!flags.contains(UpdateBackingSharingFlags::DuringCompositingUpdate))
        m_backingProviderLayerAtEndOfCompositingUpdate = backingProvider;
}

void RenderLayer::disconnectFromBackingProviderLayer(OptionSet<UpdateBackingSharingFlags> flags)
{
    if (!m_backingProviderLayer)
        return;
    
    ASSERT(m_backingProviderLayer->isComposited());
    if (m_backingProviderLayer->isComposited())
        m_backingProviderLayer->backing()->removeBackingSharingLayer(*this, flags);
}

bool compositedWithOwnBackingStore(const RenderLayer& layer)
{
    return layer.isComposited() && !layer.backing()->paintsIntoCompositedAncestor();
}

RenderLayer* RenderLayer::enclosingCompositingLayer(IncludeSelfOrNot includeSelf) const
{
    if (includeSelf == IncludeSelf && isComposited()) {
        return const_cast<RenderLayer*>(this);
    }

    for (const RenderLayer* curr = paintOrderParent(); curr; curr = curr->paintOrderParent()) {
        if (curr->isComposited())
            return const_cast<RenderLayer*>(curr);
    }
         
    return nullptr;
}

static RenderLayer* repaintTargetForLayer(const RenderLayer& layer)
{
    if (compositedWithOwnBackingStore(layer))
        return const_cast<RenderLayer*>(&layer);

    if (layer.paintsIntoProvidedBacking())
        return layer.backingProviderLayer();

    return nullptr;
}

RenderLayer::EnclosingCompositingLayerStatus RenderLayer::enclosingCompositingLayerForRepaint(IncludeSelfOrNot includeSelf) const
{
    auto isEligibleForFullRepaintCheck = [&](const auto& layer) {
        return layer.isSelfPaintingLayer() && !layer.renderer().hasPotentiallyScrollableOverflow() && !is<RenderView>(layer.renderer());
    };

    auto fullRepaintAlreadyScheduled = isEligibleForFullRepaintCheck(*this) && scheduledFullRepaintCoversContentPaintedBy(*this);
    RenderLayer* repaintTarget = nullptr;
    if (includeSelf == IncludeSelf && (repaintTarget = repaintTargetForLayer(*this)))
        return { fullRepaintAlreadyScheduled, repaintTarget };

    for (const RenderLayer* curr = paintOrderParent(), *paintingLayer = isSelfPaintingLayer() ? this : nullptr; curr; curr = curr->paintOrderParent()) {
        if (!paintingLayer && curr->isSelfPaintingLayer())
            paintingLayer = curr;
        fullRepaintAlreadyScheduled = fullRepaintAlreadyScheduled || (paintingLayer && isEligibleForFullRepaintCheck(*curr) && curr->scheduledFullRepaintCoversContentPaintedBy(*paintingLayer));
        if ((repaintTarget = repaintTargetForLayer(*curr)))
            return { fullRepaintAlreadyScheduled, repaintTarget };
    }
         
    return { };
}

RenderLayer* RenderLayer::enclosingRepaintTargetLayer(IncludeSelfOrNot includeSelf) const
{
    if (includeSelf == IncludeSelf) {
        if (auto* repaintTarget = repaintTargetForLayer(*this))
            return repaintTarget;
    }

    for (const RenderLayer* curr = paintOrderParent(); curr; curr = curr->paintOrderParent()) {
        if (auto* repaintTarget = repaintTargetForLayer(*curr))
            return repaintTarget;
    }

    return nullptr;
}

CheckedPtr<RenderLayer> RenderLayer::enclosingPixelMovingFilterLayer(IncludeSelfOrNot includeSelf) const
{
    CheckedPtr curr = (includeSelf == IncludeSelf) ? const_cast<RenderLayer*>(this) : parent();
    for (; curr; curr = curr->parent()) {
        if (curr->requiresFullLayerImageForFilters())
            return curr;
    }
    
    return nullptr;
}

CheckedPtr<RenderLayer> RenderLayer::enclosingFilterRepaintLayer() const
{
    for (CheckedPtr curr = const_cast<RenderLayer*>(this); curr; curr = curr->parent()) {
        if ((curr != this && curr->requiresFullLayerImageForFilters()) || compositedWithOwnBackingStore(*curr) || curr->isRenderViewLayer())
            return curr;
    }
    return nullptr;
}

// FIXME: This needs a better name.
void RenderLayer::setFilterBackendNeedsRepaintingInRect(const LayoutRect& rect, UseFilterOutsets useFilterOutsets)
{
    ASSERT(requiresFullLayerImageForFilters());

    if (rect.isEmpty())
        return;
    
    LayoutRect rectForRepaint = rect;
    if (useFilterOutsets == UseFilterOutsets::Add)
        rectForRepaint.expand(toLayoutBoxExtent(filterOutsets()));

    if (m_filters)
        m_filters->expandDirtySourceRect(rectForRepaint);
    
    CheckedPtr parentLayer = enclosingFilterRepaintLayer();
    ASSERT(parentLayer);
    FloatQuad repaintQuad(rectForRepaint);
    LayoutRect parentLayerRect = renderer().localToContainerQuad(repaintQuad, &parentLayer->renderer()).enclosingBoundingBox();

    if (parentLayer->isComposited()) {
        if (!parentLayer->backing()->paintsIntoWindow()) {
            parentLayer->setBackingNeedsRepaintInRect(parentLayerRect);
            return;
        }
        // If the painting goes to window, redirect the painting to the parent RenderView.
        parentLayer = renderer().view().layer();
        parentLayerRect = renderer().localToContainerQuad(repaintQuad, &parentLayer->renderer()).enclosingBoundingBox();
    }

    if (parentLayer->shouldPaintWithFilters()) {
        parentLayer->setFilterBackendNeedsRepaintingInRect(parentLayerRect);
        return;        
    }
    
    if (parentLayer->isRenderViewLayer()) {
        downcast<RenderView>(parentLayer->renderer()).repaintViewRectangle(parentLayerRect);
        return;
    }
    
    ASSERT_NOT_REACHED();
}

bool RenderLayer::hasAncestorWithFilterOutsets() const
{
    for (CheckedPtr curr = this; curr; curr = curr->parent()) {
        if (curr->hasFilterOutsets())
            return true;
    }
    return false;
}

RenderLayer* RenderLayer::clippingRootForPainting() const
{
    if (isComposited()) {
        return const_cast<RenderLayer*>(this);
    }

    if (paintsIntoProvidedBacking())
        return backingProviderLayer();

    const RenderLayer* current = this;
    while (current) {
        if (current->isRenderViewLayer())
            return const_cast<RenderLayer*>(current);

        current = current->paintOrderParent();
        ASSERT(current);
        if (current->transform() || compositedWithOwnBackingStore(*current))
            return const_cast<RenderLayer*>(current);

        if (renderer().settings().css3DTransformBackfaceVisibilityInteroperabilityEnabled() && current->participatesInPreserve3D() && current->renderer().style().backfaceVisibility() == BackfaceVisibility::Hidden)
            return const_cast<RenderLayer*>(current);

        if (current->paintsIntoProvidedBacking())
            return current->backingProviderLayer();
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

LayoutPoint RenderLayer::absoluteToContents(const LayoutPoint& absolutePoint) const
{
    // We don't use convertToLayerCoords because it doesn't know about transforms
    return LayoutPoint(renderer().absoluteToLocal(absolutePoint, MapCoordinatesMode::UseTransforms));
}

bool RenderLayer::cannotBlitToWindow() const
{
    if (isTransparent() || hasReflection() || isTransformed())
        return true;
    if (!parent())
        return false;
    return protect(parent())->cannotBlitToWindow();
}

RenderLayer* RenderLayer::transparentPaintingAncestor(const LayerPaintingInfo& info)
{
    if (this == info.rootLayer || isComposited() || paintsIntoProvidedBacking() || isCanvasDrawable())
        return nullptr;
    for (auto* ancestor = parent(); ancestor; ancestor = ancestor->parent()) {
        if (ancestor->isStackingContext()) {
            if (ancestor->isComposited() || ancestor->paintsIntoProvidedBacking())
                return nullptr;
            if (ancestor->isTransparent())
                return ancestor;
        }
        if (ancestor == info.rootLayer || ancestor->isCanvasDrawable())
            return nullptr;
    }
    return nullptr;
}

enum TransparencyClipBoxBehavior {
    PaintingTransparencyClipBox,
    HitTestingTransparencyClipBox
};

enum TransparencyClipBoxMode {
    DescendantsOfTransparencyClipBox,
    RootOfTransparencyClipBox
};

static LayoutRect transparencyClipBox(const RenderLayer&, const RenderLayer* rootLayer, TransparencyClipBoxBehavior, TransparencyClipBoxMode, OptionSet<PaintBehavior> = { }, const LayoutRect* paintDirtyRect = nullptr);

static void expandClipRectForDescendantsAndReflection(LayoutRect& clipRect, const RenderLayer& layer, const RenderLayer* rootLayer,
    TransparencyClipBoxBehavior transparencyBehavior, OptionSet<PaintBehavior> paintBehavior, const LayoutRect* paintDirtyRect)
{
    // If we have a mask, then the clip is limited to the border box area (and there is
    // no need to examine child layers), unless a mask layer is not clipped.
    if (!layer.renderer().hasMask() || layer.renderer().maskHasNoClipLayer()) {
        // Note: we don't have to walk z-order lists since transparent elements always establish
        // a stacking container. This means we can just walk the layer tree directly.
        for (CheckedPtr curr = layer.firstChild(); curr; curr = curr->nextSibling()) {
            if (!layer.isReflectionLayer(*curr))
                clipRect.unite(transparencyClipBox(*curr, rootLayer, transparencyBehavior, DescendantsOfTransparencyClipBox, paintBehavior, paintDirtyRect));
        }
    }

    // If we have a reflection, then we need to account for that when we push the clip.  Reflect our entire
    // current transparencyClipBox to catch all child layers.
    // FIXME: Accelerated compositing will eventually want to do something smart here to avoid incorporating this
    // size into the parent layer.
    if (layer.renderer().isRenderBox() && layer.renderer().hasReflection()) {
        LayoutSize delta = layer.offsetFromAncestor(rootLayer);
        clipRect.move(-delta);
        clipRect.unite(protect(layer.renderBox())->reflectedRect(clipRect));
        clipRect.move(delta);
    }
}

static LayoutRect transparencyClipBox(const RenderLayer& layer, const RenderLayer* rootLayer, TransparencyClipBoxBehavior transparencyBehavior,
    TransparencyClipBoxMode transparencyMode, OptionSet<PaintBehavior> paintBehavior, const LayoutRect* paintDirtyRect)
{
    // FIXME: Although this function completely ignores CSS-imposed clipping, we did already intersect with the
    // paintDirtyRect, and that should cut down on the amount we have to paint.  Still it
    // would be better to respect clips.
    
    bool hasTransform = (transparencyBehavior == PaintingTransparencyClipBox && layer.paintsWithTransform(paintBehavior))
        || (transparencyBehavior == HitTestingTransparencyClipBox && layer.isTransformed());
#if ENABLE(SPATIAL_PORTAL)
    hasTransform = hasTransform || (transparencyBehavior == HitTestingTransparencyClipBox && layer.isHostedInSpatialPortalScene());
#endif
    if (rootLayer != &layer && hasTransform) {
        // The best we can do here is to use enclosed bounding boxes to establish a "fuzzy" enough clip to encompass
        // the transformed layer and all of its children.
        RenderLayer::PaginationInclusionMode mode = transparencyBehavior == HitTestingTransparencyClipBox ? RenderLayer::IncludeCompositedPaginatedLayers : RenderLayer::ExcludeCompositedPaginatedLayers;
        CheckedPtr<const RenderLayer> paginationLayer = transparencyMode == DescendantsOfTransparencyClipBox ? layer.enclosingPaginationLayer(mode) : nullptr;
        CheckedPtr<const RenderLayer> rootLayerForTransform = paginationLayer ? paginationLayer.get() : rootLayer;
        LayoutSize delta = layer.offsetFromAncestor(rootLayerForTransform);

        TransformationMatrix transform;
        transform.translate(delta.width(), delta.height());
        if (auto* layerTransform = layer.transform())
            transform.multiply(*layerTransform);
#if ENABLE(SPATIAL_PORTAL)
        if (rootLayerForTransform) {
            if (auto projection = layer.hostedPortalContentProjection(*rootLayerForTransform))
                transform = *projection * transform;
        }
#endif

        // We don't use fragment boxes when collecting a transformed layer's bounding box, since it always
        // paints unfragmented.
        LayoutRect clipRect = layer.boundingBox(&layer);
        expandClipRectForDescendantsAndReflection(clipRect, layer, &layer, transparencyBehavior, paintBehavior, paintDirtyRect);
        clipRect.expand(toLayoutBoxExtent(layer.filterOutsets()));
        LayoutRect result = transform.mapRect(clipRect);
        if (!paginationLayer) {
            if (paintDirtyRect)
                result = intersection(result, *paintDirtyRect);
            return result;
        }

        // We have to break up the transformed extent across our columns.
        // Split our box up into the actual fragment boxes that render in the columns/pages and unite those together to
        // get our true bounding box.
        auto& enclosingFragmentedFlow = downcast<RenderFragmentedFlow>(paginationLayer->renderer());
        result = enclosingFragmentedFlow.fragmentsBoundingBox(result);
        result.move(paginationLayer->offsetFromAncestor(rootLayer));
        if (paintDirtyRect)
            result = intersection(result, *paintDirtyRect);
        return result;
    }

    OptionSet<RenderLayer::CalculateLayerBoundsFlag> flags = transparencyBehavior == HitTestingTransparencyClipBox ? RenderLayer::UseFragmentBoxesIncludingCompositing : RenderLayer::UseFragmentBoxesExcludingCompositing;
    flags.add(RenderLayer::IncludeRootBackgroundPaintingArea);
    auto clipRect = layer.boundingBox(rootLayer, layer.offsetFromAncestor(rootLayer), flags);
    expandClipRectForDescendantsAndReflection(clipRect, layer, rootLayer, transparencyBehavior, paintBehavior, paintDirtyRect);
    clipRect.expand(toLayoutBoxExtent(layer.filterOutsets()));

    if (paintDirtyRect)
        clipRect = intersection(clipRect, *paintDirtyRect);

    return clipRect;
}

static FloatRect clipRectForTransparencyLayer(const LayoutRect& rect, const RenderLayerModelObject& renderer, const GraphicsContext& context)
{
    if (rendererNeedsPixelSnapping(renderer))
        return snapRectToDevicePixels(rect, renderer.documentState().deviceScaleFactor);

    if (!renderer.hasMask() && !renderer.hasClipPath())
        return rect;

    // RenderSVGResourceMasker sizes and draws its mask image over enclosingIntRect() of the mask
    // content bounds (enclosingIntRect(absoluteTransform.mapRect(decoratedBounds))) - we have to
    // perform the clip for the transparency layer in the same way to avoid losing edge pixels.
    auto absoluteTransform = context.getCTM(GraphicsContext::DefinitelyIncludeDeviceScale);
    if (auto inverseTransform = absoluteTransform.inverse())
        return inverseTransform->mapRect(FloatRect(enclosingIntRect(absoluteTransform.mapRect(FloatRect(rect)))));
    return rect;
}

bool RenderLayer::LayerPaintingInfo::reachedBackdrop() const
{
    return backdropCapture && backdropCapture->reachedTarget;
}

bool RenderLayer::LayerPaintingInfo::isBackdropRootForCapture(const RenderLayer& layer) const
{
    return backdropCapture && backdropCapture->root.ptr() == &layer;
}

void RenderLayer::beginTransparencyLayers(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, const LayoutRect& dirtyRect)
{
    if (paintingInfo.isBackdropRootForCapture(*this))
        return;

    if (context.paintingDisabled() || (paintsWithTransparency(paintingInfo.paintBehavior) && m_usedTransparency))
        return;

    if (CheckedPtr ancestor = transparentPaintingAncestor(paintingInfo))
        ancestor->beginTransparencyLayers(context, paintingInfo, dirtyRect);

    if (paintsWithTransparency(paintingInfo.paintBehavior)) {
        ASSERT(isStackingContext());
        m_usedTransparency = true;
        if (canPaintTransparencyWithSetOpacity()) {
            m_savedAlphaForTransparency = context.alpha();
            context.setAlpha(context.alpha() * opacityForPainting(paintingInfo.paintBehavior));
            return;
        }
        context.save();
        LayoutRect adjustedClipRect = transparencyClipBox(*this, protect(paintingInfo.rootLayer), PaintingTransparencyClipBox, RootOfTransparencyClipBox, paintingInfo.paintBehavior, &dirtyRect);
        adjustedClipRect.move(paintingInfo.subpixelOffset);
        context.clip(clipRectForTransparencyLayer(adjustedClipRect, renderer(), context));

        bool usesCompositeOperation = hasBlendMode() && !blendModeAppliesToSVGRootContentsOnly();
        if (usesCompositeOperation)
            context.setCompositeOperation(context.compositeOperation(), blendMode());

        context.beginTransparencyLayer(opacityForPainting(paintingInfo.paintBehavior));

        if (usesCompositeOperation)
            context.setCompositeOperation(context.compositeOperation(), BlendMode::Normal);

#ifdef REVEAL_TRANSPARENCY_LAYERS
        context.setFillColor(SRGBA<uint8_t> { 0, 0, 128, 51 });
        context.fillRect(pixelSnappedClipRect);
#endif
    }
}

bool RenderLayer::blendModeAppliesToSVGRootContentsOnly() const
{
    if (!hasBlendMode())
        return false;

    if (renderer().isLegacyRenderSVGRoot())
        return parent() && parent()->isRenderViewLayer();

    // The root background is painted into this layer and must not be blended.
    return renderer().isRenderSVGRoot() && renderer().isDocumentElementRenderer();
}

bool RenderLayer::isDescendantOf(const RenderLayer& layer) const
{
    for (auto* ancestor = this; ancestor; ancestor = ancestor->parent()) {
        if (&layer == ancestor)
            return true;
    }
    return false;
}

static RenderLayer* findCommonAncestor(const RenderLayer& firstLayer, const RenderLayer& secondLayer)
{
    if (&firstLayer == &secondLayer)
        return const_cast<RenderLayer*>(&firstLayer);

    InlineWeakKeyHashSet<const RenderLayer> ancestorChain;
    for (CheckedPtr currLayer = &firstLayer; currLayer; currLayer = currLayer->parent())
        ancestorChain.add(*currLayer);

    for (auto* currLayer = &secondLayer; currLayer; currLayer = currLayer->parent()) {
        if (ancestorChain.contains(*currLayer))
            return const_cast<RenderLayer*>(currLayer);
    }
    return nullptr;
}

RenderLayer* RenderLayer::commonAncestorWithLayer(const RenderLayer& layer) const
{
    return findCommonAncestor(*this, layer);
}

void RenderLayer::convertToPixelSnappedLayerCoords(const RenderLayer* ancestorLayer, IntPoint& roundedLocation, ColumnOffsetAdjustment adjustForColumns) const
{
    LayoutPoint location = convertToLayerCoords(ancestorLayer, roundedLocation, adjustForColumns);
    roundedLocation = roundedIntPoint(location);
}

// Returns the layer reached on the walk up towards the ancestor.
static inline const RenderLayer* accumulateOffsetTowardsAncestor(const RenderLayer* layer, const RenderLayer* ancestorLayer, LayoutPoint& location, RenderLayer::ColumnOffsetAdjustment adjustForColumns)
{
    ASSERT(ancestorLayer != layer);

    const auto& renderer = layer->renderer();
    auto position = renderer.style().position();

    if (position == Style::PositionType::Fixed && (!ancestorLayer || ancestorLayer == renderer.view().layer())) {
        // If the fixed layer's container is the root, just add in the offset of the view. We can obtain this by calling
        // localToAbsolute() on the RenderView.
        location.moveBy(LayoutPoint(renderer.localToAbsolute({ }, MapCoordinatesMode::IsFixed)));
        return ancestorLayer;
    }

    if (position == Style::PositionType::Fixed) {
        // For a fixed layers, we need to walk up to the root to see if there's a fixed position container
        // (e.g. a transformed layer). It's an error to call offsetFromAncestor() across a layer with a transform,
        // so we should always find the ancestor at or before we find the fixed position container, if
        // the container is transformed.
        RenderLayer* fixedPositionContainerLayer = nullptr;
        bool foundAncestor = false;
        for (auto* currLayer = layer->parent(); currLayer; currLayer = currLayer->parent()) {
            if (currLayer == ancestorLayer)
                foundAncestor = true;

            if (isContainerForPositioned(*currLayer, Style::PositionType::Fixed, layer->establishesTopLayer())) {
                fixedPositionContainerLayer = currLayer;
                // A layer that has a transform-related property but not a
                // transform still acts as a fixed-position container.
                // Accumulating offsets across such layers is allowed.
                if (currLayer->transform())
                    ASSERT_UNUSED(foundAncestor, foundAncestor);
                break;
            }
        }
        
        ASSERT(fixedPositionContainerLayer); // We should have hit the RenderView's layer at least.

        if (fixedPositionContainerLayer != ancestorLayer) {
            auto fixedContainerCoords = layer->offsetFromAncestor(fixedPositionContainerLayer);
            auto ancestorCoords = foundAncestor ? ancestorLayer->offsetFromAncestor(fixedPositionContainerLayer) : LayoutSize { };
            location.move(fixedContainerCoords - ancestorCoords);
            return foundAncestor ? ancestorLayer : fixedPositionContainerLayer;
        }
    }

    RenderLayer* parentLayer;
    if (isOutOfFlowPosition(position)) {
        // Do what enclosingAncestorForPosition() does, but check for ancestorLayer along the way.
        parentLayer = layer->parent();
        bool foundAncestorFirst = false;
        while (parentLayer) {
            if (isContainerForPositioned(*parentLayer, position, layer->establishesTopLayer()))
                break;

            if (parentLayer == ancestorLayer) {
                foundAncestorFirst = true;
                break;
            }

            parentLayer = parentLayer->parent();
        }

        // enclosingFragmentedFlow() follows the containing block chain, so a box inside a fragmented flow
        // has its containing block inside the flow, and the walk stops before the RenderView layer.
        if (renderer.enclosingFragmentedFlow())
            ASSERT(parentLayer != renderer.view().layer());

        if (foundAncestorFirst) {
            // Found ancestorLayer before the abs. positioned container, so compute offset of both relative
            // to enclosingAncestorForPosition and subtract.
            CheckedPtr positionedAncestor = parentLayer->enclosingAncestorForPosition(position);
            auto thisCoords = layer->offsetFromAncestor(positionedAncestor);
            auto ancestorCoords = ancestorLayer->offsetFromAncestor(positionedAncestor);
            location.move(thisCoords - ancestorCoords);
            return ancestorLayer;
        }
    } else
        parentLayer = layer->parent();
    
    if (!parentLayer)
        return nullptr;

    location.moveBy(layer->location());

    if (adjustForColumns == RenderLayer::AdjustForColumns && layer->parent() && layer->parent() != ancestorLayer) {
        if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(layer->parent()->renderer())) {
            if (CheckedPtr fragment = multiColumnFlow->physicalTranslationFromFlowToFragment(location))
                location.move(fragment->topLeftLocation() - protect(layer->parent()->renderBox())->topLeftLocation());
        }
    }

    return parentLayer;
}

LayoutPoint RenderLayer::convertToLayerCoords(const RenderLayer* ancestorLayer, const LayoutPoint& location, ColumnOffsetAdjustment adjustForColumns) const
{
    if (ancestorLayer == this)
        return location;

    const auto* currLayer = this;
    auto locationInLayerCoords = location;
    while (currLayer && currLayer != ancestorLayer)
        currLayer = accumulateOffsetTowardsAncestor(currLayer, ancestorLayer, locationInLayerCoords, adjustForColumns);

    // Pixel snap the whole SVG subtree as one "block" -- not individual layers down the SVG render tree.
    if (m_svgData && renderer().isRenderSVGRoot())
        return LayoutPoint(roundPointToDevicePixels(locationInLayerCoords, renderer().documentState().deviceScaleFactor));

    return locationInLayerCoords;
}

LayoutSize RenderLayer::offsetFromAncestor(const RenderLayer* ancestorLayer, ColumnOffsetAdjustment adjustForColumns) const
{
    return toLayoutSize(convertToLayerCoords(ancestorLayer, LayoutPoint(), adjustForColumns));
}

bool RenderLayer::shouldTryToScrollForScrollIntoView(const ScrollRectToVisibleOptions& options) const
{
    if (!renderer().isRenderBox() || !renderer().hasNonVisibleOverflow())
        return false;

    if (options.allowScrollingOverflowHidden == AllowScrollingOverflowHidden::No) {
        if (renderer().style().overflowX() == Overflow::Hidden && renderer().style().overflowY() == Overflow::Hidden)
            return false;
    }

    // Don't scroll to reveal an overflow layer that is restricted by the -webkit-line-clamp property.
    // FIXME: Is this still needed? It used to be relevant for Safari RSS.
    if (renderer().parent() && renderer().parent()->style().hasLegacyLineClamp())
        return false;

    CheckedRef box = *renderBox();

    if (box->frame().eventHandler().autoscrollInProgress()) {
        // The "programmatically" here is misleading; this asks whether the box has scrollable overflow,
        // or is a special case like a form control.
        return box->canBeProgramaticallyScrolled();
    }

    // Programmatic scrolls can scroll overflow: hidden but not overflow: clip.
    return box->hasPotentiallyScrollableOverflow() && (box->hasHorizontalOverflow() || box->hasVerticalOverflow());
}

void RenderLayer::autoscroll(const IntPoint& positionInWindow)
{
    IntPoint currentDocumentPosition = protect(renderer().view().frameView())->windowToContents(positionInWindow);
    LocalFrameView::scrollRectToVisible(LayoutRect(currentDocumentPosition, LayoutSize(1, 1)), renderer(), false, { SelectionRevealMode::Reveal, ScrollAlignment::alignToEdgeIfNeeded, ScrollAlignment::alignToEdgeIfNeeded, ShouldAllowCrossOriginScrolling::Yes });
}

bool RenderLayer::canResize() const
{
    // We need a special case for <iframe> because they never have
    // hasNonVisibleOverflow(). However, they do "implicitly" clip their contents, so
    // we want to allow resizing them also.
    return (renderer().hasNonVisibleOverflow() || renderer().isRenderIFrame()) && renderer().style().resize() != Style::Resize::None;
}

LayoutSize RenderLayer::minimumSizeForResizing(float zoomFactor) const
{
    // Use the resizer size as the strict minimum size
    auto resizerRect = overflowControlsRects().resizer;
    CheckedRef rendererStyle = renderer().style();
    auto containingBlockSize = protect(renderer().containingBlock())->borderBoundingBox().size();
    auto minWidth = Style::evaluateMinimum<LayoutUnit>(rendererStyle->minWidth(), containingBlockSize.width(), rendererStyle->usedZoomForLength());
    auto minHeight = Style::evaluateMinimum<LayoutUnit>(rendererStyle->minHeight(), containingBlockSize.height(), rendererStyle->usedZoomForLength());
    minWidth = std::max(LayoutUnit(minWidth / zoomFactor), LayoutUnit(resizerRect.width()));
    minHeight = std::max(LayoutUnit(minHeight / zoomFactor), LayoutUnit(resizerRect.height()));
    return LayoutSize(minWidth, minHeight);
}

void RenderLayer::resize(const PlatformMouseEvent& evt, const LayoutSize& oldOffset)
{
    // FIXME: This should be possible on generated content but is not right now.
    if (!inResizeMode() || !canResize())
        return;

    // FIXME: This should be possible on all elements but is not right now.
    RefPtr styledElement = dynamicDowncast<StyledElement>(renderer().element());
    if (!styledElement)
        return;

    // FIXME: The only case where renderer->element()->renderer() != renderer is with continuations. Do they matter here?
    // If they do it would still be better to deal with them explicitly.
    CheckedPtr renderer = downcast<RenderBox>(styledElement->renderer());

    Ref document = styledElement->document();
    if (!document->frame()->eventHandler().mousePressed())
        return;

    float zoomFactor = renderer->style().usedZoom();

    auto absolutePoint = protect(document->view())->windowToContents(evt.position());
    auto localPoint = roundedIntPoint(absoluteToContents(LayoutPoint(absolutePoint)));

    LayoutSize newOffset = offsetFromResizeCorner(localPoint);
    newOffset.setWidth(newOffset.width() / zoomFactor);
    newOffset.setHeight(newOffset.height() / zoomFactor);

    LayoutSize currentSize = LayoutSize(renderer->borderBoxWidth() / zoomFactor, renderer->borderBoxHeight() / zoomFactor);

    LayoutSize adjustedOldOffset = LayoutSize(oldOffset.width() / zoomFactor, oldOffset.height() / zoomFactor);
    if (renderer->shouldPlaceVerticalScrollbarOnLeft()) {
        newOffset.setWidth(-newOffset.width());
        adjustedOldOffset.setWidth(-adjustedOldOffset.width());
    }

    LayoutSize difference = (currentSize + newOffset - adjustedOldOffset).expandedTo(minimumSizeForResizing(zoomFactor)) - currentSize;

    StyleAttributeMutationScope mutationScope { styledElement.get() };
    bool isBoxSizingBorder = renderer->style().boxSizing() == BoxSizing::BorderBox;

    auto resize = renderer->style().resize();
    bool canResizeWidth = resize == Style::Resize::Horizontal || resize == Style::Resize::Both
        || (renderer->isHorizontalWritingMode() ? resize == Style::Resize::Inline : resize == Style::Resize::Block);
    if (canResizeWidth && difference.width()) {
        if (is<HTMLFormControlElement>(*styledElement)) {
            // Make implicit margins from the theme explicit (see <http://bugs.webkit.org/show_bug.cgi?id=9547>).
            styledElement->setInlineStyleProperty(CSSPropertyID::MarginLeft, renderer->marginLeft() / zoomFactor, CSSUnitType::Px);
            styledElement->setInlineStyleProperty(CSSPropertyID::MarginRight, renderer->marginRight() / zoomFactor, CSSUnitType::Px);
        }
        LayoutUnit baseWidth = renderer->borderBoxWidth() - (isBoxSizingBorder ? 0_lu : renderer->horizontalBorderAndPaddingExtent());
        baseWidth = baseWidth / zoomFactor;
        styledElement->setInlineStyleProperty(CSSPropertyID::Width, roundToInt(baseWidth + difference.width()), CSSUnitType::Px);

        mutationScope.enqueueMutationRecord();
    }

    bool canResizeHeight = resize == Style::Resize::Vertical || resize == Style::Resize::Both
        || (renderer->isHorizontalWritingMode() ? resize == Style::Resize::Block : resize == Style::Resize::Inline);
    if (canResizeHeight && difference.height()) {
        if (is<HTMLFormControlElement>(*styledElement)) {
            // Make implicit margins from the theme explicit (see <http://bugs.webkit.org/show_bug.cgi?id=9547>).
            styledElement->setInlineStyleProperty(CSSPropertyID::MarginTop, renderer->marginTop() / zoomFactor, CSSUnitType::Px);
            styledElement->setInlineStyleProperty(CSSPropertyID::MarginBottom, renderer->marginBottom() / zoomFactor, CSSUnitType::Px);
        }
        LayoutUnit baseHeight = renderer->borderBoxHeight() - (isBoxSizingBorder ? 0_lu : renderer->verticalBorderAndPaddingExtent());
        baseHeight = baseHeight / zoomFactor;
        styledElement->setInlineStyleProperty(CSSPropertyID::Height, roundToInt(baseHeight + difference.height()), CSSUnitType::Px);

        mutationScope.enqueueMutationRecord();
    }

    document->updateLayout();

    // FIXME (Radar 4118564): We should also autoscroll the window as necessary to keep the point under the cursor in view.
}

IntSize RenderLayer::visibleSize() const
{
    CheckedPtr box = renderBox();
    if (!box)
        return IntSize();

    return IntSize(roundToInt(box->paddingBoxWidth()), roundToInt(box->paddingBoxHeight()));
}

RenderLayer::OverflowControlRects RenderLayer::overflowControlsRects() const
{
    if (m_scrollableArea)
        return protect(m_scrollableArea)->overflowControlsRects();

    auto& renderBox = downcast<RenderBox>(renderer());
    // Scrollbars sit inside the border box.
    auto overflowControlsPositioningRect = snappedIntRect(renderBox.paddingBoxRectIncludingScrollbar());

    bool placeVerticalScrollbarOnTheLeft = renderBox.shouldPlaceVerticalScrollbarOnLeft();
    bool haveResizer = renderer().style().resize() != Style::Resize::None && !renderer().style().pseudoElementType();

    OverflowControlRects result;
    auto cornerRect = [&](IntSize cornerSize) {
        if (placeVerticalScrollbarOnTheLeft) {
            auto bottomLeftCorner = overflowControlsPositioningRect.minXMaxYCorner();
            return IntRect { { bottomLeftCorner.x(), bottomLeftCorner.y() - cornerSize.height(), }, cornerSize };
        }
        return IntRect { overflowControlsPositioningRect.maxXMaxYCorner() - cornerSize, cornerSize };
    };

    if (haveResizer) {
        auto scrollbarThickness = ScrollbarTheme::theme().scrollbarThickness(protect(page())->scrollbarStyle());
        result.resizer = cornerRect({ scrollbarThickness, scrollbarThickness });
    }

    return result;
}

String RenderLayer::debugDescription() const
{
    String compositedDescription;
    if (isComposited()) {
        TextStream stream;
        stream << " " << *backing();
        compositedDescription = stream.release();
    }

    return makeString("RenderLayer 0x"_s, hex(reinterpret_cast<uintptr_t>(this), Lowercase),
        ' ', size().width(), 'x', size().height(),
        transform() ? " has transform"_s : ""_s,
        hasFilter() ? " has filter"_s : ""_s,
        hasBackdropFilter() ? " has backdrop filter"_s : ""_s,
#if HAVE(CORE_MATERIAL)
        hasAppleVisualEffect() ? " has apple visual effect"_s : ""_s,
#endif
        hasBlendMode() ? " has blend mode"_s : ""_s,
        isolatesBlending() ? " isolates blending"_s : ""_s,
        compositedDescription);
}

IntSize RenderLayer::offsetFromResizeCorner(const IntPoint& localPoint) const
{
    auto resizerRect = overflowControlsRects().resizer;
    auto resizeCorner = renderer().shouldPlaceVerticalScrollbarOnLeft() ? resizerRect.minXMaxYCorner() : resizerRect.maxXMaxYCorner();
    return localPoint - resizeCorner;
}

int RenderLayer::scrollWidth() const
{
    if (m_scrollableArea)
        return protect(m_scrollableArea)->scrollWidth();

    CheckedPtr box = renderBox();
    ASSERT(box);
    LayoutRect overflowRect(box->layoutOverflowRect());
    box->blockStartRelativeToPhysical(overflowRect);
    return roundToInt(overflowRect.maxX() - overflowRect.x());
}

int RenderLayer::scrollHeight() const
{
    if (m_scrollableArea)
        return protect(m_scrollableArea)->scrollHeight();

    CheckedPtr box = renderBox();
    ASSERT(box);
    LayoutRect overflowRect(box->layoutOverflowRect());
    box->blockStartRelativeToPhysical(overflowRect);
    return roundToInt(overflowRect.maxY() - overflowRect.y());
}

std::optional<ScrollbarUpdateScope> RenderLayer::updateScrollInfoAfterLayout()
{
    updateLayerScrollableArea();
    if (m_scrollableArea)
        return protect(m_scrollableArea)->updateScrollInfoAfterLayout();
    return { };
}

void RenderLayer::updateScrollbarSteps()
{
    if (m_scrollableArea)
        protect(m_scrollableArea)->updateScrollbarSteps();
}

bool RenderLayer::canUseCompositedScrolling() const
{
    if (m_scrollableArea)
        return m_scrollableArea->canUseCompositedScrolling();
    return false;
}

bool RenderLayer::hasCompositedScrollableOverflow() const
{
    if (m_scrollableArea)
        return m_scrollableArea->hasCompositedScrollableOverflow();
    return false;
}

void RenderLayer::computeHasCompositedScrollableOverflow(LayoutUpToDate layoutUpToDate)
{
    if (m_scrollableArea)
        protect(m_scrollableArea)->computeHasCompositedScrollableOverflow(layoutUpToDate);
}

bool RenderLayer::hasOverlayScrollbars() const
{
    if (m_scrollableArea)
        return protect(m_scrollableArea)->hasOverlayScrollbars();
    return false;
}

bool RenderLayer::usesCompositedScrolling() const
{
    if (m_scrollableArea)
        return m_scrollableArea->usesCompositedScrolling();
    return false;
}

bool RenderLayer::isPointInResizeControl(IntPoint localPoint) const
{
    if (!canResize())
        return false;

    return overflowControlsRects().resizer.contains(localPoint);
}

void RenderLayer::paint(GraphicsContext& context, const LayoutRect& damageRect, const LayoutSize& subpixelOffset, OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRoot, OptionSet<PaintLayerFlag> paintFlags, SecurityOriginPaintPolicy paintPolicy, RegionContext* regionContext)
{
    OverlapTestRequestMap overlapTestRequests;
    Paint::SelectionFillTracker selectionFillTracker;

    LayerPaintingInfo paintingInfo(this, enclosingIntRect(damageRect), paintBehavior, subpixelOffset, subtreePaintRoot, &overlapTestRequests, paintPolicy == SecurityOriginPaintPolicy::AccessibleOriginOnly);
    if (renderer().pageSettings().selectionPaintWithoutOverlapEnabled && renderer().view().selection().start())
        paintingInfo.selectionFillTracker = &selectionFillTracker;
    if (regionContext) {
        paintingInfo.regionContext = regionContext;
        if (is<EventRegionContext>(regionContext))
            paintFlags.add(RenderLayer::PaintLayerFlag::CollectingEventRegion);
    }
    paintLayer(context, paintingInfo, paintFlags);

    for (auto& widget : overlapTestRequests.keys())
        widget->setOverlapTestResult(false);
}

void RenderLayer::clipToRect(GraphicsContext& context, GraphicsContextStateSaver& stateSaver, RegionContextStateSaver& regionContextStateSaver, const LayerPaintingInfo& paintingInfo, OptionSet<PaintBehavior> paintBehavior, const ClipRect& clipRect, BorderRadiusClippingRule rule)
{
    bool needsClipping = !clipRect.isInfinite() && clipRect.rect() != paintingInfo.paintDirtyRect;
    if (needsClipping || clipRect.affectedByRadius())
        stateSaver.save();

    if (needsClipping) {
        LayoutRect adjustedClipRect = clipRect.rect();
        adjustedClipRect.move(paintingInfo.subpixelOffset);
        auto snappedClipRect = snapRectToDevicePixelsIfNeeded(adjustedClipRect, renderer());
        context.clip(snappedClipRect);
        regionContextStateSaver.pushClip(enclosingIntRect(snappedClipRect));
    }

    if (clipRect.affectedByRadius())
        applyAncestorClippingForBorderRadius(context, paintingInfo, paintBehavior, rule);
}

void RenderLayer::applyAncestorClippingForBorderRadius(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintBehavior> paintBehavior, BorderRadiusClippingRule rule)
{
    float snappingScaleFactor = renderer().documentState().pixelSnappingScaleFactor;

    // If the clip rect has been tainted by a border radius, then we have to walk up our layer chain applying the clips from
    // any layers with overflow. The condition for being able to apply these clips is that the overflow object be in our
    // containing block chain so we check that also.
    for (CheckedPtr layer = rule == IncludeSelfForBorderRadius ? this : parent(); layer; layer = layer->parent()) {
        if (paintBehavior.contains(PaintBehavior::CompositedOverflowScrollContent) && layer->usesCompositedScrolling())
            break;

        if (layer->renderer().hasNonVisibleOverflow() && layer->renderer().usedStyle().hasBorderRadiusOrBorderShape() && ancestorLayerIsInContainingBlockChain(*layer)) {
            auto adjustedClipRect = LayoutRect { LayoutPoint { layer->offsetFromAncestor(protect(paintingInfo.rootLayer), AdjustForColumns) }, layer->rendererBorderBoxRect().size() };
            adjustedClipRect.move(paintingInfo.subpixelOffset);
            auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(layer->renderer().usedStyle(), adjustedClipRect);
            if (borderShape.innerShapeContains(paintingInfo.paintDirtyRect))
                context.clip(snapRectToDevicePixels(intersection(paintingInfo.paintDirtyRect, adjustedClipRect), snappingScaleFactor));
            else
                borderShape.clipToInnerShape(context, snappingScaleFactor);
        }

        if (layer == paintingInfo.rootLayer)
            break;
    }
}

static void performOverlapTests(OverlapTestRequestMap& overlapTestRequests, const RenderLayer* rootLayer, const RenderLayer* layer)
{
    if (overlapTestRequests.isEmpty())
        return;

    LayoutRect boundingBox = layer->boundingBox(rootLayer, layer->offsetFromAncestor(rootLayer));
    overlapTestRequests.removeIf([&](auto& request) {
        if (!boundingBox.intersects(request.value))
            return false;

        request.key->setOverlapTestResult(true);
        return true;
    });
}

NODELETE static inline bool shouldDoSoftwarePaint(const RenderLayer* layer, bool paintingReflection)
{
    return paintingReflection && !layer->has3DTransform();
}

// A reflection is not clipped by the rounded corners of the box it reflects.
NODELETE static inline BorderRadiusClippingRule parentBorderRadiusClippingRule(const RenderLayer& layer)
{
    return layer.isReflection() ? DoNotIncludeSelfForBorderRadius : IncludeSelfForBorderRadius;
}

NODELETE static inline bool shouldSuppressPaintingLayer(RenderLayer* layer)
{
    // Avoid painting all layers if the document is in a state where visual updates aren't allowed.
    // A full repaint will occur in Document::setVisualUpdatesAllowed(bool) if painting is suppressed here.
    if (!layer->renderer().document().visualUpdatesAllowed())
        return true;

    return false;
}

NODELETE static inline bool paintForFixedRootBackground(const RenderLayer* layer, OptionSet<RenderLayer::PaintLayerFlag> paintFlags)
{
    return layer->renderer().isDocumentElementRenderer() && (paintFlags & RenderLayer::PaintLayerFlag::PaintingRootBackgroundOnly);
}

static inline RefPtr<DisplayList::RecorderImpl> canvasDrawableRecorder(const RenderLayer& layer, GraphicsContext& context, const RenderLayer::LayerPaintingInfo& paintingInfo)
{
    CheckedPtr renderBox = layer.renderBox();
    if (!renderBox || !renderBox->isCanvasDrawable())
        return nullptr;

    CheckedPtr canvasRender = renderBox->drawableCanvas();
    if (!canvasRender)
        return nullptr;

    auto boundingRect = renderBox->absoluteBoundingBoxRect();
    auto inverseCanvasTransform = renderBox->inverseCanvasTransform();

    // Get the boundingRect in logical coordinates.
    if (inverseCanvasTransform)
        boundingRect = inverseCanvasTransform->mapRect(boundingRect);

    auto snapshotSize = boundingRect.size();
    RefPtr recorder = canvasRender->canvasDrawableRecorder(*renderBox, context, snapshotSize);
    if (!recorder)
        return nullptr;

    // Remove all transforms (the canvasTransform and the drawing offset) so the
    // element is recorded in its own logical coordinates.
    if (inverseCanvasTransform)
        recorder->concatCTM(inverseCanvasTransform->toAffineTransform());

    auto offset = FloatPoint { layer.offsetFromAncestor(protect(paintingInfo.rootLayer)) };
    recorder->translate(-offset.x(), -offset.y());
    return recorder;
}

void RenderLayer::paintLayer(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags)
{
    if (auto* capture = paintingInfo.backdropCapture) {
        if (capture->target.ptr() == this)
            capture->reachedTarget = true;
        if (capture->reachedTarget)
            return;
    }

    auto shouldContinuePaint = [&] () {
        return backing()->paintsIntoWindow()
            || backing()->paintsIntoCompositedAncestor()
            || shouldDoSoftwarePaint(this, paintFlags.contains(PaintLayerFlag::PaintingReflection))
            || paintForFixedRootBackground(this, paintFlags);
    };

    auto paintsIntoDifferentCompositedDestination = [&]() {
        if (paintsIntoProvidedBacking())
            return true;
    
        if (isComposited() && !shouldContinuePaint())
            return true;

        return false;
    };
    
    if (paintsIntoDifferentCompositedDestination()) {
        if (!context.performingPaintInvalidation() && !(paintingInfo.paintBehavior & PaintBehavior::FlattenCompositingLayers))
            return;

        paintFlags.add(PaintLayerFlag::TemporaryClipRects);
    }

    if (viewportConstrainedNotCompositedReason() == NotCompositedForBoundsOutOfView && !(paintingInfo.paintBehavior & PaintBehavior::Snapshotting)) {
        // Don't paint out-of-view viewport constrained layers (when doing prepainting) because they will never be visible
        // unless their position or viewport size is changed.
        ASSERT(renderer().isFixedPositioned());
        return;
    }

    if (RefPtr recorder = canvasDrawableRecorder(*this, context, paintingInfo)) {
        auto localPaintingInfo = paintingInfo;
        // FIXME: Using an infinite dirty rect works around the DisplayList partial-repaint problem for now.
        localPaintingInfo.paintDirtyRect = LayoutRect::infiniteRect();
        localPaintingInfo.paintBehavior.add(PaintBehavior::RecordCanvasDrawable);
        paintLayerWithEffects(*recorder, localPaintingInfo, paintFlags);
        return;
    }

    paintLayerWithEffects(context, paintingInfo, paintFlags);
}

void RenderLayer::paintLayerWithEffects(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags)
{
    // Non self-painting leaf layers don't need to be painted as their renderer() should properly paint itself.
    if (!isSelfPaintingLayer() && !hasSelfPaintingLayerDescendant())
        return;

    if (shouldSuppressPaintingLayer(this))
        return;

    // If this layer is totally invisible then there is nothing to paint.
    if (!opacityForPainting(paintingInfo.paintBehavior)
        && !is<AccessibilityRegionContext>(paintingInfo.regionContext)
        && !paintFlags.contains(PaintLayerFlag::CollectingEventRegion)) {
        // However, we do want to continue painting for accessibility paints, as we still need accurate
        // geometry for opacity:0 things. It's very common to make form controls "screenreader-only" via
        // CSS, often involving opacity:0, while positioning some other visual-only / mouse-only control in
        // its place. Having the correct geometry is vital for ensuring VoiceOver can still press these
        // controls. We need to paint if we are collecting event regions as well to ensure that elements
        // with opacity:0 are included.
        return;
    }

    if (paintsWithTransparency(paintingInfo.paintBehavior))
        paintFlags.add(PaintLayerFlag::HaveTransparency);

    // PaintLayerFlag::AppliedTransform is used in RenderReplica, to avoid applying the transform twice.
    if (paintsWithTransform(paintingInfo.paintBehavior) && !(paintFlags & PaintLayerFlag::AppliedTransform)) {
#if ENABLE(SPATIAL_PORTAL)
        if (isHostedInSpatialPortalScene()) {
            if (!effectiveTransformForPainting(paintingInfo))
                return;
        } else
#endif
        {
            TransformationMatrix layerTransform = renderableTransform(paintingInfo.paintBehavior);
            // If the transform can't be inverted, then don't paint anything.
            if (!layerTransform.isInvertible())
                return;
        }

        // If we have a transparency layer enclosing us and we are the root of a transform, then we need to establish the transparency
        // layer from the parent now, assuming there is a parent
        if ((paintFlags & PaintLayerFlag::HaveTransparency) && !isCanvasDrawable()) {
            if (this != paintingInfo.rootLayer && parent())
                protect(parent())->beginTransparencyLayers(context, paintingInfo, paintingInfo.paintDirtyRect);
            else
                beginTransparencyLayers(context, paintingInfo, paintingInfo.paintDirtyRect);
        }

        if (enclosingPaginationLayer(ExcludeCompositedPaginatedLayers)) {
            paintTransformedLayerIntoFragments(context, paintingInfo, paintFlags);
            return;
        }

        // Make sure the parent's clip rects have been calculated.
        ClipRect clipRect = paintingInfo.paintDirtyRect;
        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(paintingInfo.regionContext);
        if (parent()) {
            auto options = paintFlags.contains(PaintLayerFlag::PaintingOverflowContents) ? clipRectOptionsForPaintingOverflowContents : clipRectDefaultOptions;
            if (shouldHaveFiltersForPainting(context, paintFlags, paintingInfo.paintBehavior))
                options.add(ClipRectsOption::OutsideFilter);
            if (paintFlags & PaintLayerFlag::TemporaryClipRects)
                options.add(ClipRectsOption::Temporary);
            auto clipRectsContext = ClipRectsContext(paintingInfo.rootLayer, PaintingClipRects, options);
            clipRect = backgroundClipRect(clipRectsContext);
            clipRect.intersect(paintingInfo.paintDirtyRect);
        
            OptionSet<PaintBehavior> paintBehavior = PaintBehavior::Normal;
            if (paintFlags.contains(PaintLayerFlag::PaintingOverflowContents))
                paintBehavior.add(PaintBehavior::CompositedOverflowScrollContent);

            // Push the parent coordinate space's clip.
            protect(parent())->clipToRect(context, stateSaver, regionContextStateSaver, paintingInfo, paintBehavior, clipRect, parentBorderRadiusClippingRule(*this));
        }

        paintLayerByApplyingTransform(context, paintingInfo, paintFlags);
        return;
    }
    
    paintLayerContentsAndReflection(context, paintingInfo, paintFlags);
}

void RenderLayer::paintLayerContentsAndReflection(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags)
{
    ASSERT(isSelfPaintingLayer() || hasSelfPaintingLayerDescendant());

    auto localPaintFlags = paintFlags - OptionSet<PaintLayerFlag> { PaintLayerFlag::AppliedTransform, PaintLayerFlag::PaintingOverflowContentsRoot };

    // Paint the reflection first if we have one.
    if (m_reflection && !m_paintingInsideReflection) {
        // Mark that we are now inside replica painting.
        m_paintingInsideReflection = true;
        protect(reflectionLayer())->paintLayer(context, paintingInfo, localPaintFlags | PaintLayerFlag::PaintingReflection);
        m_paintingInsideReflection = false;
    }

    localPaintFlags.add(paintLayerPaintingCompositingAllPhasesFlags());
    paintLayerContents(context, paintingInfo, localPaintFlags);
}

bool RenderLayer::setupFontSubpixelQuantization(GraphicsContext& context, bool& didQuantizeFonts)
{
    if (context.paintingDisabled())
        return false;

    CheckedPtr box = dynamicDowncast<RenderBox>(renderer());
    if (!box)
        return false;

    bool documentScrollsOnMainThread = [&]() {
        CheckedRef frameView = renderer().view().frameView();
#if ENABLE(ASYNC_SCROLLING)
        if (RefPtr scrollingCoordinator = protect(page())->scrollingCoordinator())
            return scrollingCoordinator->shouldUpdateScrollLayerPositionSynchronously(frameView);
#endif
        if (frameView->isScrollableOrRubberbandable())
            return true;

        return false;
    }();

    bool contentScrollsByPainting = box->hasScrollableOverflow() && !usesCompositedScrolling();
    bool isZooming = !page().chrome().client().hasStablePageScaleFactor();
    if (documentScrollsOnMainThread || contentScrollsByPainting || isZooming) {
        didQuantizeFonts = context.shouldSubpixelQuantizeFonts();
        context.setShouldSubpixelQuantizeFonts(false);
        return true;
    }
    return false;
}

void RenderLayer::setupClipPath(std::optional<Paint::ClipPathScope>& clipPathScope, GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag>& paintFlags, const LayoutSize& offsetFromRoot)
{
    bool isCollectingEventRegion = paintFlags.contains(PaintLayerFlag::CollectingEventRegion);
    if (!renderer().hasClipPath() || (context.paintingDisabled() && !isCollectingEventRegion) || paintingInfo.paintDirtyRect.isEmpty())
        return;

    if (m_svgData && setupClipPathIfNeededForSVG(paintFlags))
        return;

    auto clippedContentBounds = calculateLayerBounds(protect(paintingInfo.rootLayer), offsetFromRoot, { UseLocalClipRectIfPossible });
    clipPathScope.emplace(context, paintingInfo.regionContext, renderer(), offsetFromRoot, paintingInfo.subpixelOffset, clippedContentBounds, isCollectingEventRegion, Paint::ClipPathScope::CoordinateMode::LayerPaint);
}

void RenderLayer::clearLayerClipPath()
{
    if (CheckedPtr svgClipper = renderer().legacySVGClipperResourceFromStyle())
        svgClipper->removeClientFromCache(renderer());
}

bool RenderLayer::shouldHaveFiltersForPainting(GraphicsContext& context, OptionSet<PaintLayerFlag> paintFlags, OptionSet<PaintBehavior> paintBehavior) const
{
    if (context.paintingDisabled())
        return false;

    if (paintFlags & PaintLayerFlag::PaintingOverlayScrollbars)
        return false;

    if (!shouldPaintWithFilters(paintBehavior))
        return false;

    return true;
}

RenderLayerFilters* RenderLayer::filtersForPainting(GraphicsContext& context, OptionSet<PaintLayerFlag> paintFlags, OptionSet<PaintBehavior> paintBehavior)
{
    if (!shouldHaveFiltersForPainting(context, paintFlags, paintBehavior))
        return nullptr;

    return &ensureLayerFilters();
}

GraphicsContext* RenderLayer::setupFilters(GraphicsContext& destinationContext, LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag>& paintFlags, const LayoutSize& offsetFromRoot, const ClipRect& backgroundRect)
{
    RefPtr paintingFilters = filtersForPainting(destinationContext, paintFlags, paintingInfo.paintBehavior);
    if (!paintingFilters)
        return nullptr;

    LayoutRect filterRepaintRect = paintingFilters->dirtySourceRect();
    filterRepaintRect.move(offsetFromRoot);

    // The ink overflow bounds of the element and its descendants. This sizes the filter's source image and
    // output, so that overflowing content isn't clipped for filter functions like blur() and drop-shadow().
    auto layerBounds = calculateLayerBounds(protect(paintingInfo.rootLayer), offsetFromRoot, { RenderLayer::PreserveAncestorFlags, RenderLayer::IncludeDescendantTransforms });

    // The reference box for SVG reference filters is the border box (the bounding client rects for split inlines),
    // for both filterUnits="userSpaceOnUse" and filterUnits="objectBoundingBox". For SVG elements, it's the object bounding box.
    // https://github.com/w3c/csswg-drafts/issues/13964
    auto referenceBox = layerBounds;
    if (CheckedPtr boxModelObject = dynamicDowncast<RenderBoxModelObject>(renderer())) {
        // The border box of a box, or the union of the fragments (bounding client rects) of a split inline.
        // These are in the coordinate space of the renderer's layer, whose origin is the containing block's for an inline.
        FloatRect borderBoxRects;
        for (auto& rect : boxModelObject->localBorderBoxRects())
            borderBoxRects.unite(rect);
        referenceBox = LayoutRect { borderBoxRects };
        // Inline fragments are block-start relative to the containing block, like localBoundingBox() in calculateLayerBounds().
        // A box's own border box is the same rect in both coordinate spaces.
        if (!renderer().isRenderBox() && renderer().view().frameView().hasFlippedBlockRenderers())
            renderer().containingBlock()->blockStartRelativeToPhysical(referenceBox);
        referenceBox.move(offsetFromRoot);
    }

    LOG_WITH_STREAM(Filters, stream << "RenderLayer " << this << " setupFilters: objectBoundingBox " << renderer().objectBoundingBox()
        << " offsetFromRoot " << offsetFromRoot
        << " referenceBox " << referenceBox
        << " layerBounds " << layerBounds
        << " paintDirtyRect " << paintingInfo.paintDirtyRect
        << " backgroundRect " << backgroundRect.rect());

    // When the filter is applied via a transparency layer directly on the destination context (e.g. CG drop-shadow),
    // the switcher doesn't consult applyFilters's clipToRect path, so the ancestor border-radius clip would be lost.
    // Provide a callback that applies that rounded clip on the destination before the transparency layer begins.
    Function<void(GraphicsContext&)> applyAdditionalDestinationClip;
    if (backgroundRect.affectedByRadius()) {
        applyAdditionalDestinationClip = [checkedThis = CheckedPtr { this }, &paintingInfo](GraphicsContext& context) {
            checkedThis->applyAncestorClippingForBorderRadius(context, paintingInfo, paintingInfo.paintBehavior, DoNotIncludeSelfForBorderRadius);
        };
    }

    GraphicsContext* filterContext = paintingFilters->beginFilterEffect(renderer(), destinationContext, paintingInfo.paintBehavior, enclosingIntRect(referenceBox), enclosingIntRect(layerBounds), enclosingIntRect(paintingInfo.paintDirtyRect), enclosingIntRect(filterRepaintRect),
        backgroundRect.rect(), applyAdditionalDestinationClip);
    if (!filterContext)
        return nullptr;

    paintingInfo.paintDirtyRect = paintingFilters->repaintRect();
    if (paintingFilters->hasFilterThatMovesPixels()) {
        m_suppressAncestorClippingInsideFilter = true;
        paintFlags.add(PaintLayerFlag::TemporaryClipRects);
    }
    paintingInfo.requireSecurityOriginAccessForWidgets |= paintingFilters->hasFilterThatShouldBeRestrictedBySecurityOrigin();

    return filterContext;
}

void RenderLayer::applyFilters(GraphicsContext& originalContext, const LayerPaintingInfo& paintingInfo, OptionSet<PaintBehavior> behavior, const ClipRect& backgroundRect)
{
    GraphicsContextStateSaver stateSaver(originalContext, false);
    bool needsClipping = protect(m_filters)->hasSourceImage();

    m_suppressAncestorClippingInsideFilter = false;

    if (needsClipping) {
        RegionContextStateSaver regionContextStateSaver(paintingInfo.regionContext);

        clipToRect(originalContext, stateSaver, regionContextStateSaver, paintingInfo, behavior, backgroundRect, DoNotIncludeSelfForBorderRadius); // The filter output includes our own border, so only clip to ancestors.
    }

    protect(m_filters)->applyFilterEffect(originalContext);
}

void RenderLayer::paintLayerContents(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags, std::optional<WTF::Range<unsigned>> svgPaintOrderItemRange)
{
    ASSERT(isSelfPaintingLayer() || hasSelfPaintingLayerDescendant());

    if (context.detectingContentfulPaint() && context.contentfulPaintDetected())
        return;

    auto localPaintFlags = paintFlags - PaintLayerFlag::AppliedTransform;

    bool haveTransparency = localPaintFlags.contains(PaintLayerFlag::HaveTransparency);
    bool isPaintingOverlayScrollbars = localPaintFlags.contains(PaintLayerFlag::PaintingOverlayScrollbars);
    bool isPaintingCompositedForeground = localPaintFlags.contains(PaintLayerFlag::PaintingCompositingForegroundPhase);
    bool isPaintingCompositedBackground = localPaintFlags.contains(PaintLayerFlag::PaintingCompositingBackgroundPhase);
    // This SVG container layer is painting an overlay paint-order segment, so it paints only its
    // flat-list slice. The container's own foreground and outline belong to the primary segment (the primary layer).
    bool isPaintingOverlaySVGSegment = svgPaintOrderItemRange && paintingInfo.rootLayer == this && svgPaintOrderItemRange->begin();
    bool isPaintingOverflowContents = localPaintFlags.contains(PaintLayerFlag::PaintingOverflowContents);
    bool isCollectingEventRegion = localPaintFlags.contains(PaintLayerFlag::CollectingEventRegion);
    bool isCollectingAccessibilityRegion = is<AccessibilityRegionContext>(paintingInfo.regionContext);
#if ENABLE(ADAPTIVE_DARK_MODE)
    bool isCollectingAXCustomColorBackdrops = is<AXCustomColorBackdropContext>(paintingInfo.regionContext);
#endif

    bool isSelfPaintingLayer = this->isSelfPaintingLayer();
    bool isInsideSkippedSubtree = renderer().isSkippedContent();

    auto shouldSkipNonFixedTopDocumentContent = [&] {
        if (!paintingInfo.paintBehavior.contains(PaintBehavior::FixedAndStickyLayersOnly))
            return false;

        if (hasFixedAncestor() || m_hasStickyAncestor)
            return false;

        if (isViewportConstrained())
            return false;

        if (!m_renderer->frame().isMainFrame())
            return false;

        return true;
    };

    bool shouldPaintContent = !isInsideSkippedSubtree
        && hasVisibleContentForPainting()
        && isSelfPaintingLayer
        && !isPaintingOverlayScrollbars
        && !isCollectingEventRegion
        && !isCollectingAccessibilityRegion
        && !shouldSkipNonFixedTopDocumentContent();

    bool shouldPaintNegativeZIndexChildren = [&]() {
        if (localPaintFlags.contains(PaintLayerFlag::PaintingOverflowContainer))
            return false;

        if (localPaintFlags.contains(PaintLayerFlag::PaintingOverflowContents)) {
            // Overflow contents has the "PaintingCompositingForegroundPhase" phase,
            // but we need to paint negative z-index layers here so they scroll with the content.
            return true;
        }

        return isPaintingCompositedBackground;
    }();

    auto shouldExcludeBasedOnContainingBlock = [&]() {
        if (CheckedPtr rootAsBlock = dynamicDowncast<RenderBlock>(paintingInfo.subtreePaintRoot))
            return !rootAsBlock->isContainingBlockAncestorFor(renderer());
        return false;
    };

    if (paintingInfo.paintBehavior.contains(PaintBehavior::DraggableSnapshot) && paintingInfo.subtreePaintRoot) {
        if (paintingInfo.subtreePaintRoot->hasLayer()) {
            CheckedPtr subtreeRootLayer = paintingInfo.subtreePaintRoot->enclosingLayer();
            bool isLayerInSubtree = (this == subtreeRootLayer) || isDescendantOf(*subtreeRootLayer);

            if (!isLayerInSubtree || (paintingInfo.subtreePaintRoot != &renderer() && shouldExcludeBasedOnContainingBlock()))
                shouldPaintContent = false;
        } else if (renderer().isAbsolutelyPositioned() && paintingInfo.subtreePaintRoot != &renderer() && shouldExcludeBasedOnContainingBlock()) {
            shouldPaintContent = false;
        }
    }

    if (localPaintFlags.contains(PaintLayerFlag::PaintingRootBackgroundOnly) && !renderer().isRenderView() && !renderer().isDocumentElementRenderer()) {
        // If beginTransparencyLayers was called prior to this, ensure the transparency state is cleaned up before returning.
        if (haveTransparency && m_usedTransparency && !m_paintingInsideReflection) {
            if (m_savedAlphaForTransparency) {
                context.setAlpha(*m_savedAlphaForTransparency);
                m_savedAlphaForTransparency = std::nullopt;
            } else {
                context.endTransparencyLayer();
                context.restore();
            }
            m_usedTransparency = false;
        }

        return;
    }

    updateLayerListsIfNeeded();

    CheckedPtr rootLayer = paintingInfo.rootLayer;
    LayoutSize offsetFromRoot = offsetFromAncestor(rootLayer.get());

    // FIXME: We shouldn't have to disable subpixel quantization for overflow clips or subframes once we scroll those
    // things on the scrolling thread.
    bool didQuantizeFonts = true;
    bool needToAdjustSubpixelQuantization = setupFontSubpixelQuantization(context, didQuantizeFonts);

    // Apply clip-path to context.
    LayoutSize columnAwareOffsetFromRoot = offsetFromRoot;
    if (renderer().enclosingFragmentedFlow() && (renderer().hasClipPath() || shouldHaveFiltersForPainting(context, paintFlags, paintingInfo.paintBehavior)))
        columnAwareOffsetFromRoot = toLayoutSize(convertToLayerCoords(rootLayer.get(), LayoutPoint(), AdjustForColumns));

    std::optional<Paint::ClipPathScope> clipPathScope;
    // The backdrop root's group effects apply once, after its descendants have painted.
    bool paintingBackdropRoot = paintingInfo.isBackdropRootForCapture(*this);
    if (!paintingBackdropRoot && shouldApplyClipPath(paintingInfo.paintBehavior, localPaintFlags))
        setupClipPath(clipPathScope, context, paintingInfo, localPaintFlags, columnAwareOffsetFromRoot);

    // The clip-path set up a path clip (held by clipPathScope) or asked for a mask. The mask request
    // comes from clipPathScope (clip can't be a path) or from setupClipPathIfNeededForSVG (clip-path on
    // a <clipPath> element), which sets the flag.
    bool applySVGClippingMask = localPaintFlags.contains(PaintLayerFlag::PaintingSVGClippingMask) || (clipPathScope && clipPathScope->needsMaskClipping());
    localPaintFlags.remove(PaintLayerFlag::PaintingSVGClippingMask);

    bool selectionAndBackgroundsOnly = paintingInfo.paintBehavior.contains(PaintBehavior::SelectionAndBackgroundsOnly);
    bool selectionOnly = paintingInfo.paintBehavior.contains(PaintBehavior::SelectionOnly);

    m_paintFrequencyTracker.track(page().lastRenderingUpdateTimestamp());

    LayerFragments layerFragments;
    RenderObject* subtreePaintRootForRenderer = nullptr;

    auto paintBehavior = [&]() {
        static constexpr OptionSet flagsToCopy {
            PaintBehavior::FlattenCompositingLayers,
            PaintBehavior::Snapshotting,
            PaintBehavior::DontShowVisitedLinks,
            PaintBehavior::ExcludeSelection,
            PaintBehavior::ExcludeReplacedContentExceptForIFrames,
            PaintBehavior::ExcludeText,
            PaintBehavior::FixedAndStickyLayersOnly,
            PaintBehavior::DrawsHDRContent,
            PaintBehavior::RecordCanvasDrawable,
            PaintBehavior::IncludeDocumentMarkers,
        };
        OptionSet<PaintBehavior> paintBehavior = paintingInfo.paintBehavior & flagsToCopy;

        if (localPaintFlags.contains(PaintLayerFlag::PaintingSkipRootBackground))
            paintBehavior.add(PaintBehavior::SkipRootBackground);
        else if (localPaintFlags.contains(PaintLayerFlag::PaintingRootBackgroundOnly))
            paintBehavior.add(PaintBehavior::RootBackgroundOnly);

        // FIXME: This seems wrong. We should retain the DefaultAsynchronousImageDecode flag for all RenderLayers painted into the root tile cache.
        if ((paintingInfo.paintBehavior & PaintBehavior::DefaultAsynchronousImageDecode) && isRenderViewLayer())
            paintBehavior.add(PaintBehavior::DefaultAsynchronousImageDecode);

        if (isPaintingOverflowContents)
            paintBehavior.add(PaintBehavior::CompositedOverflowScrollContent);

        if (isCollectingEventRegion) {
            paintBehavior = paintBehavior & PaintBehavior::CompositedOverflowScrollContent;
            if (isPaintingCompositedForeground)
                paintBehavior.add(PaintBehavior::EventRegionIncludeForeground);
            if (isPaintingCompositedBackground)
                paintBehavior.add(PaintBehavior::EventRegionIncludeBackground);
        }

        return paintBehavior;
    }();

    { // Scope for filter-related state changes.
        ClipRect backgroundRect;

        if (!paintingBackdropRoot && shouldHaveFiltersForPainting(context, paintFlags, paintBehavior)) {
            // When we called collectFragments() last time, paintDirtyRect was reset to represent the filter bounds.
            // Now we need to compute the backgroundRect uncontaminated by filters, in order to clip the filtered result.
            // Note that we also use paintingInfo here, not localPaintingInfo which filters also contaminated.
            LayerFragments layerFragments;
            auto clipRectOptions = isPaintingOverflowContents ? clipRectOptionsForPaintingOverflowContents : clipRectDefaultOptions;
            clipRectOptions.add(ClipRectsOption::OutsideFilter);
            if (localPaintFlags & PaintLayerFlag::TemporaryClipRects)
                clipRectOptions.add(ClipRectsOption::Temporary);
            collectFragments(layerFragments, rootLayer.get(), paintingInfo.paintDirtyRect, ExcludeCompositedPaginatedLayers, PaintingClipRects, clipRectOptions, offsetFromRoot);
            updatePaintingInfoForFragments(layerFragments, paintingInfo, localPaintFlags, shouldPaintContent, offsetFromRoot);

            // FIXME: Handle more than one fragment.
            backgroundRect = layerFragments.isEmpty() ? ClipRect() : layerFragments[0].backgroundRect();

            if (haveTransparency) {
                // If we have a filter and transparency, we have to eagerly start a transparency layer here, rather than risk a child layer lazily starts one with the wrong context.
                beginTransparencyLayers(context, paintingInfo, paintingInfo.paintDirtyRect);
            }
        }

        LayerPaintingInfo localPaintingInfo(paintingInfo);

        // The outermost <svg> is a replaced element in the CSS box tree, so its filter is set up in
        // CSS box coordinates (see RenderLayerFilters::beginFilterEffect) and none of the SVG user
        // space corrections in this scope apply to it.
        bool filtersInSVGUserSpace = renderer().isSVGLayerAwareRenderer() && !renderer().isRenderSVGRoot();

        // Position the filter buffer and composite its result at the element's
        // nominalSVGLayoutLocation, independent of intermediate force-layers that perturb offsetFromRoot.
        auto svgFilterOffset = columnAwareOffsetFromRoot;
        if (renderer().isSVGLayerAwareRenderer() && shouldHaveFiltersForPainting(context, paintFlags, paintBehavior)) {
            if (auto* svgModel = dynamicDowncast<RenderSVGModelObject>(renderer()))
                svgFilterOffset = toLayoutSize(svgModel->nominalSVGLayoutLocation());
            else if (auto* svgBlock = dynamicDowncast<RenderSVGBlock>(renderer()))
                svgFilterOffset = toLayoutSize(svgBlock->nominalSVGLayoutLocation());
        }

        auto* filterContext = paintingBackdropRoot ? nullptr : setupFilters(context, localPaintingInfo, localPaintFlags, svgFilterOffset, backgroundRect);

        auto svgFilterContentOffset = svgFilterOffset;
        if (filterContext && filtersInSVGUserSpace)
            svgFilterContentOffset += renderer().objectBoundingBoxLocation() - renderer().nominalSVGLayoutLocation();

        // A failed filter does not paint its descendants, so a rootLayer with hasFilter() set up a buffer.
        CheckedPtr currentRootLayer = localPaintingInfo.rootLayer;
        bool rootLayerShiftedFilterBuffer = currentRootLayer && currentRootLayer != this
            && currentRootLayer->hasFilter() && currentRootLayer->renderer().isSVGLayerAwareRenderer()
            && !currentRootLayer->renderer().isRenderSVGRoot();

        // This applies to this layer's immediate child layers only, and a nested filter re-derives its own.
        LayoutSize svgFilterChildLayerCorrection;
        if (filterContext && filtersInSVGUserSpace)
            svgFilterChildLayerCorrection = rootLayerShiftedFilterBuffer ? svgFilterOffset : svgFilterOffset - columnAwareOffsetFromRoot;

        // Per the SVG spec a referenced but unappliable filter (missing reference, empty filter)
        // produces transparent black, so the element is not rendered. CSS Filter Effects instead
        // treats a failed filter as no effect (painted normally), so SVG renderers follow the SVG
        // rule here.
        bool shouldFailedFilterProduceTransparentBlackForSVG = !!m_svgData;
        bool hasFailedFilterForSVG = shouldFailedFilterProduceTransparentBlackForSVG && !filterContext && shouldHaveFiltersForPainting(context, localPaintFlags, localPaintingInfo.paintBehavior);
        if (hasFailedFilterForSVG)
            hasFailedFilterForSVG = this->hasFailedFilterForSVG();

        GraphicsContext& currentContext = filterContext ? *filterContext : context;

        if (filterContext) {
            localPaintingInfo.paintBehavior.add(PaintBehavior::DontShowVisitedLinks);
            paintBehavior.add(PaintBehavior::DontShowVisitedLinks);
        } else if (hasFailedFilterForSVG) {
            shouldPaintContent = false;
            isPaintingCompositedForeground = false;
        }

        bool shouldPaintOutline = [&]() {
            if (!isSelfPaintingLayer)
                return false;

            if (!shouldPaintContent)
                return false;

            if (isPaintingOverlayScrollbars || isCollectingEventRegion || isCollectingAccessibilityRegion)
                return false;

            // For the current layer, the outline has been painted by the primary GraphicsLayer.
            if (localPaintFlags.contains(PaintLayerFlag::PaintingOverflowContentsRoot))
                return false;

            // An overlay SVG paint-order segment paints only its child slice. The container's own
            // outline is painted once by the primary graphics layer (the primary segment).
            if (isPaintingOverlaySVGSegment)
                return false;

            // Paint outlines in the background phase for a scroll container so that they don't scroll with the content.
            // FIXME: inset outlines will have the wrong z-ordering with scrolled content. See also webkit.org/b/249457.
            if (localPaintFlags.contains(PaintLayerFlag::PaintingOverflowContainer))
                return isPaintingCompositedBackground;

            return isPaintingCompositedForeground;
        }();

        // If this layer's renderer is a child of the subtreePaintRoot, we render unconditionally, which
        // is done by passing a nil subtreePaintRoot down to our renderer (as if no subtreePaintRoot was ever set).
        // Otherwise, our renderer tree may or may not contain the subtreePaintRoot root, so we pass that root along
        // so it will be tested against as we descend through the renderers.
        if (localPaintingInfo.subtreePaintRoot && !renderer().isDescendantOf(localPaintingInfo.subtreePaintRoot))
            subtreePaintRootForRenderer = localPaintingInfo.subtreePaintRoot;

        if (localPaintingInfo.overlapTestRequests && isSelfPaintingLayer)
            performOverlapTests(*localPaintingInfo.overlapTestRequests, currentRootLayer.get(), this);

        LayoutRect paintDirtyRect = localPaintingInfo.paintDirtyRect;
        bool needsFragments = shouldPaintContent || shouldPaintOutline || isPaintingOverlayScrollbars || isCollectingEventRegion || isCollectingAccessibilityRegion;
#if ENABLE(ADAPTIVE_DARK_MODE)
        needsFragments = needsFragments || isCollectingAXCustomColorBackdrops;
#endif
        if (needsFragments) {
            // Collect the fragments. This will compute the clip rectangles and paint offsets for each layer fragment, as well as whether or not the content of each
            // fragment should paint.
            auto clipRectOptions = isPaintingOverflowContents ? clipRectOptionsForPaintingOverflowContents : clipRectDefaultOptions;
            if (localPaintFlags & PaintLayerFlag::TemporaryClipRects)
                clipRectOptions.add(ClipRectsOption::Temporary);
            // Inside a filter buffer, collect fragments at svgFilterContentOffset (computed above) so
            // in-buffer content matches the buffer's transform-aware coordinate system.
            auto fragmentOffset = filterContext ? svgFilterContentOffset : offsetFromRoot;
            collectFragments(layerFragments, currentRootLayer.get(), paintDirtyRect, ExcludeCompositedPaginatedLayers, PaintingClipRects, clipRectOptions, fragmentOffset);
            updatePaintingInfoForFragments(layerFragments, localPaintingInfo, localPaintFlags, shouldPaintContent, fragmentOffset);
        }
        
        if (isPaintingCompositedBackground) {
            // Paint only the backgrounds for all of the fragments of the layer.
            if (shouldPaintContent && !selectionOnly) {
                paintBackgroundForFragments(layerFragments, currentContext, context, paintingInfo.paintDirtyRect, haveTransparency,
                    localPaintingInfo, paintBehavior, subtreePaintRootForRenderer);
            }
        }

        if (shouldPaintNegativeZIndexChildren) {
            if (m_svgData)
                paintNegativeZOrderChildrenForSVG(currentContext, localPaintingInfo, localPaintFlags);
            else {
                // Now walk the sorted list of children with negative z-indices.
                paintList(negativeZOrderLayers(), currentContext, localPaintingInfo, localPaintFlags);
            }
        }

        if (isPaintingCompositedForeground && shouldPaintContent && !isPaintingOverlaySVGSegment && !paintingInfo.reachedBackdrop())
            paintForegroundForFragments(layerFragments, currentContext, context, paintingInfo.paintDirtyRect, haveTransparency, localPaintingInfo, paintBehavior, subtreePaintRootForRenderer);

        if (isCollectingEventRegion && !isInsideSkippedSubtree)
            collectEventRegionForFragments(layerFragments, currentContext, localPaintingInfo, paintBehavior);

        if (isCollectingAccessibilityRegion)
            collectAccessibilityRegionsForFragments(layerFragments, currentContext, localPaintingInfo, paintBehavior);

#if ENABLE(ADAPTIVE_DARK_MODE)
        if (isCollectingAXCustomColorBackdrops && !isInsideSkippedSubtree) {
            collectAXCustomColorBackdropsForFragments(PaintPhase::AXCustomColorCollectBackgrounds, layerFragments, currentContext, localPaintingInfo, paintBehavior);
            collectAXCustomColorBackdropsForFragments(PaintPhase::AXCustomColorComputeBackdrops, layerFragments, currentContext, localPaintingInfo, paintBehavior);
        }
#endif

        if (shouldPaintOutline && !paintingInfo.reachedBackdrop())
            paintOutlineForFragments(layerFragments, currentContext, localPaintingInfo, paintBehavior, subtreePaintRootForRenderer);

        if (isPaintingCompositedForeground && !paintingInfo.reachedBackdrop()) {
            if (m_svgData)
                paintForegroundChildrenForSVG(currentContext, paintingInfo, localPaintingInfo, localPaintFlags, layerFragments, paintBehavior, subtreePaintRootForRenderer, svgPaintOrderItemRange, svgFilterChildLayerCorrection);
            else {
                // Paint any child layers that have overflow.
                paintList(normalFlowLayers(), currentContext, paintingInfo, localPaintFlags);

                // Now walk the sorted list of children with positive z-indices.
                paintList(positiveZOrderLayers(), currentContext, localPaintingInfo, localPaintFlags);
            }
        }

        if (m_scrollableArea) {
            if (isPaintingOverlayScrollbars && protect(m_scrollableArea.get())->hasScrollbars())
                paintOverflowControlsForFragments(layerFragments, currentContext, localPaintingInfo);
        }

        if (filterContext) {
            // The filter buffer sits at the nominal SVG position (svgFilterOffset), but its result
            // must composite where the unfiltered content lands, at the offset from rootLayer, so
            // translate by the delta. This is nonzero only when the position is baked into the CTM (the
            // element is its own rootLayer, or a force-created ancestor layer baked it in). In the plain
            // non-layer case offsetFromRoot equals the nominal position and isZero() skips.
            GraphicsContextStateSaver filterCompensationSaver(context, false);
            if (filtersInSVGUserSpace) {
                auto svgFilterCompensation = columnAwareOffsetFromRoot - svgFilterOffset;
                if (!svgFilterCompensation.isZero()) {
                    filterCompensationSaver.save();
                    context.translate(svgFilterCompensation);
                }
            }
            applyFilters(context, paintingInfo, paintBehavior, backgroundRect);
            // Painting a snapshot might have temporarily overriden the filter painting strategy,
            // make sure it gets reset.
            updateFilterPaintingStrategy();
        }
    }
    
    if (!paintingBackdropRoot && shouldPaintContent && !(selectionOnly || selectionAndBackgroundsOnly)) {
        if (shouldPaintMask(paintingInfo.paintBehavior, localPaintFlags)) {
            // Paint the mask for the fragments.
            paintMaskForFragments(layerFragments, context, paintingInfo, paintBehavior, subtreePaintRootForRenderer);
        }

        if (applySVGClippingMask || (!(paintFlags & PaintLayerFlag::PaintingCompositingMaskPhase) && (paintFlags & PaintLayerFlag::PaintingCompositingClipPathPhase))) {
            // Re-use paintChildClippingMaskForFragments to paint black for the compositing clipping mask.
            paintChildClippingMaskForFragments(layerFragments, context, paintingInfo, paintBehavior, subtreePaintRootForRenderer);
        }

        if (localPaintFlags & PaintLayerFlag::PaintingChildClippingMaskPhase) {
            // Paint the border radius mask for the fragments.
            paintChildClippingMaskForFragments(layerFragments, context, paintingInfo, paintBehavior, subtreePaintRootForRenderer);
        }
    }

    // End our transparency layer
    if (haveTransparency && m_usedTransparency && !m_paintingInsideReflection) {
        if (m_savedAlphaForTransparency) {
            context.setAlpha(*m_savedAlphaForTransparency);
            m_savedAlphaForTransparency = std::nullopt;
        } else {
            context.endTransparencyLayer();
            context.restore();
        }
        m_usedTransparency = false;
    }

    // Re-set this to whatever it was before we painted the layer.
    if (needToAdjustSubpixelQuantization)
        context.setShouldSubpixelQuantizeFonts(didQuantizeFonts);
}

std::optional<TransformationMatrix> RenderLayer::effectiveTransformForPainting(const LayerPaintingInfo& paintingInfo, const LayoutSize& translationOffset, LayoutSize* adjustedSubpixelOffset) const
{
    // This involves subtracting out the position of the layer in our current coordinate space, but preserving
    // the accumulated error for sub-pixel layout.
    // Note: The pixel-snapping logic is disabled for the whole SVG render tree, except the outermost <svg>.
    float snappingScaleFactor = renderer().documentState().pixelSnappingScaleFactor;
    LayoutSize offsetFromParent = offsetFromAncestor(protect(paintingInfo.rootLayer)) + translationOffset;
    // Add the subpixel accumulation to the current layer's offset so that we can always snap the translateRight value to where the renderer() is supposed to be painting.
    LayoutSize offsetForThisLayer = offsetFromParent + paintingInfo.subpixelOffset;
    FloatSize alignedOffsetForThisLayer = rendererNeedsPixelSnapping(renderer()) ? toFloatSize(roundPointToDevicePixels(toLayoutPoint(offsetForThisLayer), snappingScaleFactor)) : offsetForThisLayer;
    // Only propagate the subpixel offsets to the descendant layers, if we're not the root
    // of a SVG subtree, where no pixel snapping is applied -- only the outermost <svg> layer
    // is pixel-snapped "as whole", if it's part of a compound document, e.g. inline SVG in HTML.
    if (adjustedSubpixelOffset) {
        *adjustedSubpixelOffset = { };
        if (rendererNeedsPixelSnapping(renderer()) && !renderer().isRenderSVGRoot())
            *adjustedSubpixelOffset = offsetForThisLayer - LayoutSize(alignedOffsetForThisLayer);
    }

#if ENABLE(SPATIAL_PORTAL)
    if (CheckedPtr rootLayer = paintingInfo.rootLayer; rootLayer && rootLayer != this && isHostedInSpatialPortalScene()) {
        if (auto projection = hostedPortalContentProjection(*rootLayer))
            return hostedPortalTransformForPainting(*projection, paintingInfo, alignedOffsetForThisLayer);
    }
#endif

    TransformationMatrix transform(renderableTransform(paintingInfo.paintBehavior));
    if (!transform.isInvertible())
        return std::nullopt;
    // We handle accumulated subpixels through nested layers here. Since the context gets translated to device pixels,
    // all we need to do is add the delta to the accumulated pixels coming from ancestor layers.
    // Translate the graphics context to the snapping position to avoid off-device-pixel positing.
    transform.translateRight(alignedOffsetForThisLayer.width(), alignedOffsetForThisLayer.height());
    return transform;
}

void RenderLayer::paintLayerByApplyingTransform(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags, const LayoutSize& translationOffset)
{
    float snappingScaleFactor = renderer().documentState().pixelSnappingScaleFactor;
    LayoutSize adjustedSubpixelOffset;
    auto transform = effectiveTransformForPainting(paintingInfo, translationOffset, &adjustedSubpixelOffset);
    if (!transform)
        return;

    Paint::TransformScope scope(context, paintingInfo, *transform, snappingScaleFactor, adjustedSubpixelOffset, this);

    paintFlags.remove(PaintLayerFlag::PaintingOverflowContents);
    paintLayerContentsAndReflection(context, scope.transformedPaintingInfo(), paintFlags);
}

// A LayerList only views the Vector backing one of our paint order lists, so it is invalid once
// dirtyZOrderLists() clears that Vector. Painting should not mutate the render tree, but resolving a
// ::highlight() style can complete a font load whose promise runs script that removes a layer.
// Walking a snapshot of weak pointers keeps the walk on storage it owns and skips destroyed layers.
auto RenderLayer::snapshotLayerList(const LayerList& list) -> LayerListSnapshot
{
    return WTF::map<layerListSnapshotInlineCapacity>(list, [](RenderLayer* layer) {
        return InlineWeakPtr<RenderLayer> { layer };
    });
}

void RenderLayer::paintList(LayerList layerIterator, GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags)
{
    if (layerIterator.begin() == layerIterator.end())
        return;

    if (!hasSelfPaintingLayerDescendant())
        return;

    for (auto& weakChildLayer : snapshotLayerList(layerIterator)) {
        if (paintingInfo.reachedBackdrop())
            break;
        CheckedPtr childLayer = weakChildLayer.get();
        if (!childLayer)
            continue;
        if (paintFlags.contains(PaintLayerFlag::PaintingSkipDescendantViewTransition)) {
            if (childLayer->renderer().effectiveCapturedInViewTransition())
                continue;
            if (childLayer->renderer().isViewTransitionPseudo())
                continue;
        }
        childLayer->paintLayer(context, paintingInfo, paintFlags);
    }
}

RenderLayer* RenderLayer::enclosingPaginationLayerInSubtree(const RenderLayer* rootLayer, PaginationInclusionMode mode) const
{
    // If we don't have an enclosing layer, or if the root layer is the same as the enclosing layer,
    // then just return the enclosing pagination layer (it will be 0 in the former case and the rootLayer in the latter case).
    if (!enclosingPaginationLayer(mode))
        return nullptr;
    if (rootLayer == m_enclosingPaginationLayer.get())
        return m_enclosingPaginationLayer.get();
    
    // Walk up the layer tree and see which layer we hit first. If it's the root, then the enclosing pagination
    // layer isn't in our subtree and we return nullptr. If we hit the enclosing pagination layer first, then
    // we can return it.
    for (const RenderLayer* layer = this; layer; layer = layer->parent()) {
        if (layer == rootLayer)
            return nullptr;
        if (layer == m_enclosingPaginationLayer.get())
            return m_enclosingPaginationLayer.get();
    }
    
    // This should never be reached, since an enclosing layer should always either be the rootLayer or be
    // our enclosing pagination layer.
    ASSERT_NOT_REACHED();
    return nullptr;
}

void RenderLayer::collectFragments(LayerFragments& fragments, const RenderLayer* rootLayer, const LayoutRect& dirtyRect, PaginationInclusionMode inclusionMode,
    ClipRectsType clipRectsType, OptionSet<ClipRectsOption> clipRectOptions, const LayoutSize& offsetFromRoot,
    const LayoutRect* layerBoundingBox, ShouldApplyRootOffsetToFragments applyRootOffsetToFragments)
{
    CheckedPtr paginationLayer = enclosingPaginationLayerInSubtree(rootLayer, inclusionMode);
    if (!paginationLayer || isTransformed()) {
        // For unpaginated layers, there is only one fragment.
        ClipRectsContext clipRectsContext(rootLayer, clipRectsType, clipRectOptions);
        fragments.append(LayerFragment { calculateRects(clipRectsContext, offsetFromRoot, dirtyRect) });
        return;
    }
    
    // Compute our offset within the enclosing pagination layer.
    LayoutSize offsetWithinPaginatedLayer = offsetFromAncestor(paginationLayer);
    
    // Calculate clip rects relative to the enclosingPaginationLayer. The purpose of this call is to determine our bounds clipped to intermediate
    // layers between us and the pagination context. It's important to minimize the number of fragments we need to create and this helps with that.
    clipRectOptions.add(ClipRectsOption::Temporary);
    ClipRectsContext paginationClipRectsContext(paginationLayer, PaintingClipRects, clipRectOptions);
    auto rectsInFragmentedFlow = calculateRects(paginationClipRectsContext, offsetWithinPaginatedLayer);
    
    // Take our bounding box within the flow thread and clip it.
    LayoutRect layerBoundingBoxInFragmentedFlow = layerBoundingBox ? *layerBoundingBox : boundingBox(paginationLayer, offsetWithinPaginatedLayer);
    layerBoundingBoxInFragmentedFlow.intersect(rectsInFragmentedFlow.dirtyBackgroundRect().rect());

    auto& enclosingFragmentedFlow = downcast<RenderFragmentedFlow>(paginationLayer->renderer());
    CheckedPtr parentPaginationLayer = protect(paginationLayer->parent())->enclosingPaginationLayerInSubtree(rootLayer, inclusionMode);
    LayerFragments ancestorFragments;
    if (parentPaginationLayer) {
        // Compute a bounding box accounting for fragments.
        LayoutRect layerFragmentBoundingBoxInParentPaginationLayer = enclosingFragmentedFlow.fragmentsBoundingBox(layerBoundingBoxInFragmentedFlow);
        
        // Convert to be in the ancestor pagination context's coordinate space.
        LayoutSize offsetWithinParentPaginatedLayer = paginationLayer->offsetFromAncestor(parentPaginationLayer);
        layerFragmentBoundingBoxInParentPaginationLayer.move(offsetWithinParentPaginatedLayer);
        
        // Now collect ancestor fragments.
        parentPaginationLayer->collectFragments(ancestorFragments, rootLayer, dirtyRect, inclusionMode, clipRectsType, clipRectOptions,
            offsetFromAncestor(rootLayer), &layerFragmentBoundingBoxInParentPaginationLayer, ApplyRootOffsetToFragments);
        
        if (ancestorFragments.isEmpty())
            return;
        
        for (auto& ancestorFragment : ancestorFragments) {
            // Shift the dirty rect into flow thread coordinates.
            LayoutRect dirtyRectInFragmentedFlow(dirtyRect);
            dirtyRectInFragmentedFlow.move(-offsetWithinParentPaginatedLayer - ancestorFragment.paginationOffset);
            
            size_t oldSize = fragments.size();
            
            // Tell the flow thread to collect the fragments. We pass enough information to create a minimal number of fragments based off the pages/columns
            // that intersect the actual dirtyRect as well as the pages/columns that intersect our layer's bounding box.
            enclosingFragmentedFlow.collectLayerFragments(fragments, layerBoundingBoxInFragmentedFlow, dirtyRectInFragmentedFlow);
            
            size_t newSize = fragments.size();
            
            if (oldSize == newSize)
                continue;

            for (size_t i = oldSize; i < newSize; ++i) {
                LayerFragment& fragment = fragments.at(i);

                // Set our four rects with all clipping applied that was internal to the flow thread.
                fragment.rects = { rectsInFragmentedFlow, layerBoundingBoxInFragmentedFlow };

                // Shift to the root-relative physical position used when painting the flow thread in this fragment.
                fragment.moveBy(toLayoutPoint(ancestorFragment.paginationOffset + fragment.paginationOffset + offsetWithinParentPaginatedLayer));

                // Intersect the fragment with our ancestor's background clip so that e.g., columns in an overflow:hidden block are
                // properly clipped by the overflow.
                fragment.intersect(ancestorFragment.paginationClip);

                // Now intersect with our pagination clip. This will typically mean we're just intersecting the dirty rect with the column
                // clip, so the column clip ends up being all we apply.
                fragment.intersect(fragment.paginationClip);

                if (applyRootOffsetToFragments == ApplyRootOffsetToFragments) {
                    fragment.paginationOffset = ancestorFragment.paginationOffset + fragment.paginationOffset + offsetWithinParentPaginatedLayer;
                    fragment.paginationClip.intersect(ancestorFragment.paginationClip);
                }
            }
        }
        
        return;
    }
    
    // Shift the dirty rect into flow thread coordinates.
    LayoutSize offsetOfPaginationLayerFromRoot = paginationLayer->offsetFromAncestor(rootLayer);
    LayoutRect dirtyRectInFragmentedFlow(dirtyRect);
    dirtyRectInFragmentedFlow.move(-offsetOfPaginationLayerFromRoot);

    // Tell the flow thread to collect the fragments. We pass enough information to create a minimal number of fragments based off the pages/columns
    // that intersect the actual dirtyRect as well as the pages/columns that intersect our layer's bounding box.
    enclosingFragmentedFlow.collectLayerFragments(fragments, layerBoundingBoxInFragmentedFlow, dirtyRectInFragmentedFlow);
    
    if (fragments.isEmpty())
        return;
    
    // Get the parent clip rects of the pagination layer, since we need to intersect with that when painting column contents.
    ClipRect ancestorClipRect = dirtyRect;
    if (paginationLayer->parent()) {
        ClipRectsContext clipRectsContext(rootLayer, clipRectsType, clipRectOptions);
        ancestorClipRect = paginationLayer->backgroundClipRect(clipRectsContext);
        ancestorClipRect.intersect(dirtyRect);
    }

    for (auto& fragment : fragments) {
        // Set our four rects with all clipping applied that was internal to the flow thread.
        fragment.rects = { rectsInFragmentedFlow, layerBoundingBoxInFragmentedFlow };

        // Shift to the root-relative physical position used when painting the flow thread in this fragment.
        fragment.moveBy(toLayoutPoint(fragment.paginationOffset + offsetOfPaginationLayerFromRoot));

        // Intersect the fragment with our ancestor's background clip so that e.g., columns in an overflow:hidden block are
        // properly clipped by the overflow.
        fragment.intersect(ancestorClipRect);

        // Now intersect with our pagination clip. This will typically mean we're just intersecting the dirty rect with the column
        // clip, so the column clip ends up being all we apply.
        fragment.intersect(fragment.paginationClip);

        if (applyRootOffsetToFragments == ApplyRootOffsetToFragments)
            fragment.paginationOffset = fragment.paginationOffset + offsetOfPaginationLayerFromRoot;
    }
}

void RenderLayer::updatePaintingInfoForFragments(LayerFragments& fragments, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintLayerFlag> localPaintFlags,
    bool shouldPaintContent, const LayoutSize& offsetFromRoot)
{
    for (auto& fragment : fragments) {
        fragment.shouldPaintContent = shouldPaintContent;
        if (this != localPaintingInfo.rootLayer || !(localPaintFlags & PaintLayerFlag::PaintingOverflowContents)) {
            LayoutSize newOffsetFromRoot = offsetFromRoot + fragment.paginationOffset;
            fragment.shouldPaintContent &= intersectsDamageRect(fragment.layerBounds(), fragment.dirtyBackgroundRect().rect(), protect(localPaintingInfo.rootLayer), newOffsetFromRoot, fragment.boundingBox());
        }
    }
}

void RenderLayer::paintTransformedLayerIntoFragments(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, OptionSet<PaintLayerFlag> paintFlags)
{
    LayerFragments enclosingPaginationFragments;
    LayoutSize offsetOfPaginationLayerFromRoot;
    CheckedPtr paginatedLayer = enclosingPaginationLayer(ExcludeCompositedPaginatedLayers);
    LayoutRect transformedExtent = transparencyClipBox(*this, paginatedLayer, PaintingTransparencyClipBox, RootOfTransparencyClipBox, paintingInfo.paintBehavior);

    auto clipRectOptions = paintFlags.contains(PaintLayerFlag::PaintingOverflowContents) ? clipRectOptionsForPaintingOverflowContents : clipRectDefaultOptions;
    if (shouldHaveFiltersForPainting(context, paintFlags, paintingInfo.paintBehavior))
        clipRectOptions.add(ClipRectsOption::OutsideFilter);
    if (paintFlags & PaintLayerFlag::TemporaryClipRects)
        clipRectOptions.add(ClipRectsOption::Temporary);
    CheckedPtr rootLayer = paintingInfo.rootLayer;
    paginatedLayer->collectFragments(enclosingPaginationFragments, rootLayer, paintingInfo.paintDirtyRect, ExcludeCompositedPaginatedLayers, PaintingClipRects, clipRectOptions, offsetOfPaginationLayerFromRoot, &transformedExtent);

    for (const auto& fragment : enclosingPaginationFragments) {
        // Apply the page/column clip for this fragment, as well as any clips established by layers in between us and
        // the enclosing pagination layer.
        LayoutRect clipRect = fragment.dirtyBackgroundRect().rect();
        
        // Now compute the clips within a given fragment
        if (parent() != paginatedLayer) {
            offsetOfPaginationLayerFromRoot = toLayoutSize(paginatedLayer->convertToLayerCoords(rootLayer, toLayoutPoint(offsetOfPaginationLayerFromRoot)));

            auto clipRectsContext = ClipRectsContext(paginatedLayer, PaintingClipRects, clipRectOptions);
            LayoutRect parentClipRect = backgroundClipRect(clipRectsContext).rect();
            parentClipRect.move(fragment.paginationOffset + offsetOfPaginationLayerFromRoot);
            clipRect.intersect(parentClipRect);
        }

        OptionSet<PaintBehavior> paintBehavior = PaintBehavior::Normal;
        if (paintFlags.contains(PaintLayerFlag::PaintingOverflowContents))
            paintBehavior.add(PaintBehavior::CompositedOverflowScrollContent);

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(paintingInfo.regionContext);

        protect(parent())->clipToRect(context, stateSaver, regionContextStateSaver, paintingInfo, paintBehavior, clipRect, parentBorderRadiusClippingRule(*this));
        paintLayerByApplyingTransform(context, paintingInfo, paintFlags, fragment.paginationOffset);
    }
}

void RenderLayer::paintContentForRenderer(PaintInfo& paintInfo, const LayerFragment& fragment, const LayerPaintingInfo& paintingInfo)
{
    if (renderer().isInlineBox()) {
        // An inline box has no box of its own to paint. Its fragments are part of the containing block's inline content.
        CheckedRef inlineBox = downcast<RenderBoxModelObject>(renderer());
        if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(inlineBox.get()))
            lineLayout->paint(paintInfo, paintOffsetForRenderer(fragment, paintingInfo), inlineBox.ptr());
        return;
    }

    paintRenderer(paintInfo, fragment, paintingInfo);
}

void RenderLayer::paintRenderer(PaintInfo& paintInfo, const LayerFragment& fragment, const LayerPaintingInfo& paintingInfo)
{
    if (Paint::isBoxTreeBox(renderer())) {
        Paint::paint(*DisplayIterator::rootBoxFor(downcast<RenderBox>(renderer())), paintInfo, rendererOrigin(fragment, paintingInfo));
        return;
    }
    Paint::paintSVG(renderer(), paintInfo, paintOffsetForRenderer(fragment, paintingInfo));
}

RefPtr<ImageBuffer> RenderLayer::BackdropFilterCapture::captureSource(GraphicsContext& context, OptionSet<PaintBehavior> behavior, const FilterGeometry& geometry)
{
    // Map the full border quad, even on a partial repaint. A displacement can sample
    // a pixel elsewhere in the box. Only the final draw uses the fragment's dirty clip.
    auto& localRect = geometry.referenceBox;
    auto quad = target->renderer().localToContainerQuad(localRect, &root->renderer());
    if (!quad.p1().isFinite() || !quad.p2().isFinite() || !quad.p3().isFinite() || !quad.p4().isFinite())
        return nullptr;
    auto xAxis = quad.p2() - quad.p1();
    auto yAxis = quad.p4() - quad.p1();
    AffineTransform toRoot { xAxis.width() / localRect.width(), xAxis.height() / localRect.width(),
        yAxis.width() / localRect.height(), yAxis.height() / localRect.height(), quad.p1().x(), quad.p1().y() };
    auto inverse = toRoot.inverse();
    if (!inverse)
        return nullptr;

    RefPtr source = context.createScaledImageBuffer(localRect, geometry.scale, ColorSpace::SRGB(), RenderingMode::Unaccelerated);
    if (!source)
        return nullptr;

    // https://drafts.csswg.org/filter-effects-2/#BackdropRoot
    // "Paint all content, in painting order, between (and including) the ancestor Backdrop Root element and element E."
    auto& sourceContext = source->context();
    GraphicsContextStateSaver sourceState(sourceContext);
    sourceContext.clip(localRect);
    sourceContext.concatCTM(*inverse);
    behavior.add({ PaintBehavior::FlattenCompositingLayers, PaintBehavior::Snapshotting, PaintBehavior::DontShowVisitedLinks });
    LayerPaintingInfo captureInfo(root.ptr(), quad.enclosingBoundingBox(), behavior, { });
    captureInfo.backdropCapture = this;
    captureInfo.requireSecurityOriginAccessForWidgets = true;
    root->paintLayerContents(sourceContext, captureInfo, paintLayerPaintingCompositingAllPhasesFlags() | PaintLayerFlag::TemporaryClipRects);
    if (!reachedTarget || cache.failed)
        return nullptr;
    return source;
}

void RenderLayer::paintBackdropFilter(GraphicsContext& context, const LayerPaintingInfo& paintingInfo, const LayerFragment& fragment)
{
    if (context.paintingDisabled() || context.performingPaintInvalidation() || context.detectingContentfulPaint() || paintingInfo.regionContext || paintingInfo.subtreePaintRoot)
        return;
    if (paintingInfo.paintBehavior.containsAny({ PaintBehavior::SelectionOnly, PaintBehavior::SelectionAndBackgroundsOnly, PaintBehavior::RenderingSVGClipOrMask, PaintBehavior::RootBackgroundOnly, PaintBehavior::RecordCanvasDrawable }))
        return;

    CheckedPtr box = dynamicDowncast<RenderBox>(renderer());
    if (!box || isInsideFragmentedFlow() || has3DTransformedAncestor() || (transform() && !transform()->isAffine()))
        return;

    auto borderBox = box->borderBoxRect();
    auto offset = fragment.layerBounds().location() + paintingInfo.subpixelOffset;
    if (borderBox.isEmpty() || !LayoutRect { offset, borderBox.size() }.intersects(fragment.dirtyBackgroundRect().rect()))
        return;

    CheckedPtr root = enclosingBackdropRoot();
    if (!root)
        return;

    FloatRect localRect = borderBox;
    auto deviceScaleFactor = renderer().documentState().deviceScaleFactor;
    FloatSize scale { deviceScaleFactor, deviceScaleFactor };
    if (ImageBuffer::sizeNeedsClamping(localRect.size(), scale))
        return;

    BackdropFilterCapture::Cache localCache;
    auto& cache = paintingInfo.backdropCapture ? paintingInfo.backdropCapture->cache : localCache;
    if (cache.failed)
        return;

    GraphicsContextStateSaver state(context);
    context.translate(FloatPoint(offset));
    Paint::BorderShapePainter::shapeForBorderRect(box->usedStyle(), borderBox).clipToOuterShape(context, deviceScaleFactor);

    CheckedRef layer { *this };
    if (auto it = cache.images.find(layer); it != cache.images.end()) {
        // A null entry is still being painted.
        if (RefPtr image = it->value)
            context.drawImageBuffer(*image, localRect);
        else
            cache.failed = true;
        return;
    }

    FilterGeometry geometry { .referenceBox = localRect, .filterRegion = localRect, .userSpaceOffset = { }, .scale = scale };
    RefPtr filter = CSSFilterRenderer::create(renderer(), renderer().style().backdropFilter(), geometry, FilterRenderingMode::Software, FilterRenderingOption::ApplyToBackdrop, context);
    if (!filter)
        return;

    // Limit both recursion and the area of retained buffers for overlapping backdrops.
    auto pixels = (localRect.size() * scale).area();
    if (cache.images.size() >= maximumBackdropFilterCaptures || pixels > cache.remainingPixels) {
        cache.failed = true;
        return;
    }
    cache.remainingPixels -= pixels;
    cache.images.add(layer, nullptr);
    BackdropFilterCapture capture { *root, *this, cache };
    RefPtr source = capture.captureSource(context, paintingInfo.paintBehavior, geometry);
    if (!source) {
        cache.failed = true;
        return;
    }

    FilterResults results;
    if (!paintingInfo.backdropCapture) {
        context.drawFilteredImageBuffer(source.get(), localRect, *filter, results);
        return;
    }

    RefPtr image = context.createScaledImageBuffer(localRect, scale, ColorSpace::SRGB(), RenderingMode::Unaccelerated);
    if (!image) {
        cache.failed = true;
        return;
    }
    image->context().drawFilteredImageBuffer(source.get(), localRect, *filter, results);
    cache.images.set(layer, image);
    context.drawImageBuffer(*image, localRect);
}

void RenderLayer::paintBackgroundForFragments(const LayerFragments& layerFragments, GraphicsContext& context, GraphicsContext& contextForTransparencyLayer,
    const LayoutRect& transparencyPaintDirtyRect, bool haveTransparency, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior,
    RenderObject* subtreePaintRootForRenderer)
{
    for (const auto& fragment : layerFragments) {
        if (!fragment.shouldPaintContent)
            continue;

        // Begin transparency layers lazily now that we know we have to paint something.
        if (haveTransparency)
            beginTransparencyLayers(contextForTransparencyLayer, localPaintingInfo, transparencyPaintDirtyRect);
    
        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        // Paint our background first, before painting any child layers.
        // Establish the clip used to paint our background.
        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, paintBehavior, fragment.dirtyBackgroundRect(), DoNotIncludeSelfForBorderRadius); // Background painting will handle clipping to self.

        if (hasBackdropFilter() && !localPaintingInfo.isBackdropRootForCapture(*this)
            && (localPaintingInfo.backdropCapture || renderer().style().backdropFilter().hasReferenceFilter()))
            paintBackdropFilter(context, localPaintingInfo, fragment);

        // Paint the background.
        PaintInfo paintInfo(context, fragment.dirtyBackgroundRect().rect(), PaintPhase::BlockBackground, paintBehavior, subtreePaintRootForRenderer, nullptr, nullptr, &localPaintingInfo.rootLayer->renderer(), this);
        paintInfo.selectionFillTracker = localPaintingInfo.selectionFillTracker;
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

void RenderLayer::paintForegroundForFragments(const LayerFragments& layerFragments, GraphicsContext& context, GraphicsContext& contextForTransparencyLayer,
    const LayoutRect& transparencyPaintDirtyRect, bool haveTransparency, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior,
    RenderObject* subtreePaintRootForRenderer)
{
    // Begin transparency if we have something to paint.
    if (haveTransparency) {
        for (const auto& fragment : layerFragments) {
            if (fragment.shouldPaintContent && !fragment.dirtyForegroundRect().isEmpty()) {
                beginTransparencyLayers(contextForTransparencyLayer, localPaintingInfo, transparencyPaintDirtyRect);
                break;
            }
        }
    }

    OptionSet<PaintBehavior> localPaintBehavior;
    if (localPaintingInfo.paintBehavior & PaintBehavior::ForceBlackText)
        localPaintBehavior = PaintBehavior::ForceBlackText;
    else if (localPaintingInfo.paintBehavior & PaintBehavior::ForceWhiteText)
        localPaintBehavior = PaintBehavior::ForceWhiteText;
    else
        localPaintBehavior = paintBehavior;

    // FIXME: It's unclear if this flag copying is necessary.
    static constexpr OptionSet flagsToCopy {
        PaintBehavior::ExcludeSelection,
        PaintBehavior::Snapshotting,
        PaintBehavior::DontShowVisitedLinks,
        PaintBehavior::DefaultAsynchronousImageDecode,
        PaintBehavior::CompositedOverflowScrollContent,
        PaintBehavior::ForceSynchronousImageDecode,
        PaintBehavior::ExcludeReplacedContentExceptForIFrames,
        PaintBehavior::ExcludeText,
        PaintBehavior::FixedAndStickyLayersOnly,
        PaintBehavior::DontShowVisitedLinks,
        PaintBehavior::DrawsHDRContent,
        PaintBehavior::RecordCanvasDrawable,
    };
    localPaintBehavior.add(localPaintingInfo.paintBehavior & flagsToCopy);

    GraphicsContextStateSaver stateSaver(context, false);
    RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

    // Optimize clipping for the single fragment case.
    bool shouldClip = layerFragments.size() == 1 && layerFragments[0].shouldPaintContent && !layerFragments[0].dirtyForegroundRect().isEmpty();
    if (shouldClip)
        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, localPaintBehavior, layerFragments[0].dirtyForegroundRect());

    // We have to loop through every fragment multiple times, since we have to repaint in each specific phase in order for
    // interleaving of the fragments to work properly.
    bool selectionOnly = localPaintingInfo.paintBehavior.contains(PaintBehavior::SelectionOnly);
    bool selectionAndBackgroundsOnly = localPaintingInfo.paintBehavior.contains(PaintBehavior::SelectionAndBackgroundsOnly);

    if (m_svgData && paintForegroundForFragmentsForSVG(layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer))
        return;

    if (!selectionOnly)
        paintForegroundForFragmentsWithPhase(PaintPhase::ChildBlockBackgrounds, layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer);

    if (selectionOnly || selectionAndBackgroundsOnly)
        paintForegroundForFragmentsWithPhase(PaintPhase::Selection, layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer);
    else {
        paintForegroundForFragmentsWithPhase(PaintPhase::Float, layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer);
        paintForegroundForFragmentsWithPhase(PaintPhase::Foreground, layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer);
        paintForegroundForFragmentsWithPhase(PaintPhase::ChildOutlines, layerFragments, context, localPaintingInfo, localPaintBehavior, subtreePaintRootForRenderer);
    }
}

void RenderLayer::paintForegroundForFragmentsWithPhase(PaintPhase phase, const LayerFragments& layerFragments, GraphicsContext& context,
    const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRootForRenderer)
{
    bool shouldClip = layerFragments.size() > 1;

    for (const auto& fragment : layerFragments) {
        if (!fragment.shouldPaintContent || fragment.dirtyForegroundRect().isEmpty())
            continue;

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        if (shouldClip)
            clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, paintBehavior, fragment.dirtyForegroundRect());

        PaintInfo paintInfo(context, fragment.dirtyForegroundRect().rect(), phase, paintBehavior, subtreePaintRootForRenderer, nullptr, nullptr, &localPaintingInfo.rootLayer->renderer(), this, localPaintingInfo.requireSecurityOriginAccessForWidgets);
        paintInfo.selectionFillTracker = localPaintingInfo.selectionFillTracker;
        if (phase == PaintPhase::Foreground)
            paintInfo.overlapTestRequests = localPaintingInfo.overlapTestRequests;
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

void RenderLayer::paintOutlineForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo,
    OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRootForRenderer)
{
    for (const auto& fragment : layerFragments) {
        if (fragment.dirtyBackgroundRect().isEmpty())
            continue;

        // Paint our own outline
        PaintInfo paintInfo(context, fragment.dirtyBackgroundRect().rect(), PaintPhase::SelfOutline, paintBehavior, subtreePaintRootForRenderer, nullptr, nullptr, &localPaintingInfo.rootLayer->renderer(), this);

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, paintBehavior, fragment.dirtyBackgroundRect(), DoNotIncludeSelfForBorderRadius);
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

void RenderLayer::paintMaskForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo,
    OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRootForRenderer)
{
    for (const auto& fragment : layerFragments) {
        if (!fragment.shouldPaintContent)
            continue;

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, paintBehavior, fragment.dirtyBackgroundRect(), DoNotIncludeSelfForBorderRadius); // Mask painting will handle clipping to self.

        // A no-clip mask layer is painted over the whole dirty rect, so replace an infinite dirty rect with this layer's bounds.
        auto dirtyRect = fragment.dirtyBackgroundRect().rect();
        if (dirtyRect.isInfinite() && renderer().maskHasNoClipLayer()) {
            CheckedPtr rootLayer = localPaintingInfo.rootLayer;
            dirtyRect = calculateLayerBounds(rootLayer.get(), offsetFromAncestor(rootLayer.get()), defaultCalculateLayerBoundsFlags() | IncludeCompositedDescendants);
        }

        // Paint the mask.
        PaintInfo paintInfo(context, dirtyRect, PaintPhase::Mask, paintBehavior, subtreePaintRootForRenderer, nullptr, nullptr, &localPaintingInfo.rootLayer->renderer(), this);
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

void RenderLayer::paintChildClippingMaskForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRootForRenderer)
{
    for (const auto& fragment : layerFragments) {
        if (!fragment.shouldPaintContent)
            continue;

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, paintBehavior, fragment.dirtyForegroundRect(), IncludeSelfForBorderRadius); // Child clipping mask painting will handle clipping to self.

        // Paint the clipped mask.
        PaintInfo paintInfo(context, fragment.dirtyBackgroundRect().rect(), PaintPhase::ClippingMask, paintBehavior, subtreePaintRootForRenderer, nullptr, nullptr, &localPaintingInfo.rootLayer->renderer(), this);
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

void RenderLayer::paintOverflowControlsForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo)
{
    ASSERT(m_scrollableArea);

    for (const auto& fragment : layerFragments) {
        if (fragment.dirtyBackgroundRect().isEmpty())
            continue;

        GraphicsContextStateSaver stateSaver(context, false);
        RegionContextStateSaver regionContextStateSaver(localPaintingInfo.regionContext);

        clipToRect(context, stateSaver, regionContextStateSaver, localPaintingInfo, { }, fragment.dirtyBackgroundRect());
        protect(m_scrollableArea)->paintOverflowControls(context, localPaintingInfo.paintBehavior, roundedIntPoint(paintOffsetForRenderer(fragment, localPaintingInfo)), snappedIntRect(fragment.dirtyBackgroundRect().rect()), true);
    }
}

void RenderLayer::collectEventRegionForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior)
{
    ASSERT(is<EventRegionContext>(localPaintingInfo.regionContext));
    for (const auto& fragment : layerFragments) {
        PaintInfo paintInfo(context, fragment.dirtyForegroundRect().rect(), PaintPhase::EventRegion, paintBehavior);
        paintInfo.regionContext = localPaintingInfo.regionContext;
        protect(paintInfo.regionContext)->pushClip(enclosingIntRect(fragment.dirtyBackgroundRect().rect()));

        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
        paintInfo.regionContext->popClip();
    }
}

void RenderLayer::collectAccessibilityRegionsForFragments(const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior)
{
    ASSERT(is<AccessibilityRegionContext>(localPaintingInfo.regionContext));
    for (const auto& fragment : layerFragments) {
        PaintInfo paintInfo(context, fragment.dirtyForegroundRect().rect(), PaintPhase::Accessibility, paintBehavior);
        paintInfo.regionContext = localPaintingInfo.regionContext;
        paintContentForRenderer(paintInfo, fragment, localPaintingInfo);
    }
}

#if ENABLE(ADAPTIVE_DARK_MODE)

void RenderLayer::collectAXCustomColorBackdropsForFragments(PaintPhase phase, const LayerFragments& layerFragments, GraphicsContext& context, const LayerPaintingInfo& localPaintingInfo, OptionSet<PaintBehavior> paintBehavior)
{
    ASSERT(is<AXCustomColorBackdropContext>(localPaintingInfo.regionContext));
    ASSERT(phase == PaintPhase::AXCustomColorCollectBackgrounds || phase == PaintPhase::AXCustomColorComputeBackdrops);

    for (const auto& fragment : layerFragments) {
        if (!fragment.shouldPaintContent || fragment.dirtyForegroundRect().isEmpty())
            continue;

        PaintInfo paintInfo(context, fragment.dirtyForegroundRect().rect(), phase, paintBehavior);
        paintInfo.regionContext = localPaintingInfo.regionContext;
        paintInfo.regionContext->pushClip(enclosingIntRect(fragment.dirtyBackgroundRect().rect()));

        paintRenderer(paintInfo, fragment, localPaintingInfo);
        paintInfo.regionContext->popClip();
    }
}

#endif // ENABLE(ADAPTIVE_DARK_MODE)

bool RenderLayer::hitTest(const HitTestRequest& request, HitTestResult& result)
{
    return hitTest(request, result.hitTestLocation(), result);
}

bool RenderLayer::hitTest(const HitTestRequest& request, const HitTestLocation& hitTestLocation, HitTestResult& result)
{
    ASSERT(isSelfPaintingLayer() || hasSelfPaintingLayerDescendant());
    ASSERT(!renderer().view().needsLayout());
    
    ASSERT(!isRenderFragmentedFlow());
    LayoutRect hitTestArea = protect(renderer().view())->documentRect();
    if (!request.ignoreClipping()) {
        Ref settings = renderer().settings();
        CheckedRef frameView = renderer().view().frameView();
        if (settings->visualViewportEnabled() && settings->clientCoordinatesRelativeToLayoutViewport()) {
            LayoutRect absoluteLayoutViewportRect = frameView->layoutViewportRect();
            auto scaleFactor = protect(frameView->frame())->frameScaleFactor();
            if (scaleFactor > 1)
                absoluteLayoutViewportRect.scale(scaleFactor);
            hitTestArea.intersect(absoluteLayoutViewportRect);
        } else
            hitTestArea.intersect(frameView->visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect));
    }

    auto insideLayer = hitTestLayer(this, nullptr, request, result, hitTestArea, hitTestLocation, false);
    if (!insideLayer.layer) {
        // We didn't hit any layer. If we are the root layer and the mouse is -- or just was -- down,
        // return ourselves. We do this so mouse events continue getting delivered after a drag has 
        // exited the WebView, and so hit testing over a scrollbar hits the content document.
        // In addtion, it is possible for the mouse to stay in the document but there is no element.
        // At that time, the events of the mouse should be fired.
        LayoutPoint hitPoint = hitTestLocation.point();
        bool moveRequestIsOverDocument = request.move() && hitTestArea.contains(hitPoint);
        if (!request.isChildFrameHitTest() && (request.active() || request.release() || moveRequestIsOverDocument) && isRenderViewLayer()) {
            renderer().updateHitTestResult(result, downcast<RenderView>(renderer()).physicalToBlockStartRelative(hitTestLocation.point()));
            insideLayer = { this };
        }
    }

    // Now determine if the result is inside an anchor - if the urlElement isn't already set.
    RefPtr node = result.innerNode();
    if (node && !result.URLElement())
        result.setURLElement(protect(node->enclosingLinkEventParentOrSelf()).get());

    // Now return whether we were inside this layer (this will always be true for the root
    // layer).
    return insideLayer.layer;
}

Element* RenderLayer::enclosingElement() const
{
    for (RenderElement* r = &renderer(); r; r = r->parent()) {
        if (Element* e = r->element())
            return e;
    }
    return nullptr;
}

Vector<RenderLayer*> RenderLayer::topLayerRenderLayers(const RenderView& renderView)
{
    Vector<RenderLayer*> layers;
    for (auto& element : renderView.document().topLayerElements()) {
        CheckedPtr renderer = element->renderer();
        if (!renderer)
            continue;

        auto backdropRenderer = renderer->pseudoElementRenderer(PseudoElementType::Backdrop);
        if (backdropRenderer && backdropRenderer->hasLayer() && backdropRenderer->layer()->parent())
            layers.append(backdropRenderer->layer());

        if (renderer->hasLayer()) {
            CheckedRef modelObject = downcast<RenderLayerModelObject>(*renderer);
            if (modelObject->layer()->parent())
                layers.append(modelObject->layer());
        }
    }
    return layers;
}

bool RenderLayer::establishesTopLayer() const
{
    return isInTopLayerOrBackdrop(renderer().style(), renderer().element());
}

void RenderLayer::establishesTopLayerWillChange()
{
    protect(compositor())->establishesTopLayerWillChangeForLayer(*this);

    if (CheckedPtr parentLayer = parent())
        parentLayer->removeChild(*this);
}

void RenderLayer::establishesTopLayerDidChange()
{
    if (CheckedPtr parentLayer = renderer().layerParent()) {
        setIsNormalFlowOnly(shouldBeNormalFlowOnly());
        CheckedPtr beforeChild = renderer().layerNextSibling(*parentLayer);
        parentLayer->addChild(*this, beforeChild.get());
    }
}

RenderLayer* RenderLayer::enclosingFragmentedFlowAncestor() const
{
    RenderLayer* curr = parent();
    for (; curr && !curr->isRenderFragmentedFlow(); curr = curr->parent()) {
        if (curr->isStackingContext() && curr->isComposited()) {
            // We only adjust the position of the first level of layers.
            return nullptr;
        }
    }
    return curr;
}

// Compute the z-offset of the point in the transformState.
// This is effectively projecting a ray normal to the plane of ancestor, finding where that
// ray intersects target, and computing the z delta between those two points.
static double computeZOffset(const HitTestingTransformState& transformState)
{
    // We got an affine transform, so no z-offset
    if (transformState.m_accumulatedTransform.isAffine())
        return 0;

    // Flatten the point into the target plane
    FloatPoint targetPoint = transformState.mappedPoint();
    
    // Now map the point back through the transform, which computes Z.
    FloatPoint3D backmappedPoint = transformState.m_accumulatedTransform.mapPoint(FloatPoint3D(targetPoint));
    return backmappedPoint.z();
}

Ref<HitTestingTransformState> RenderLayer::createLocalTransformState(RenderLayer* rootLayer, RenderLayer* containerLayer,
                                        const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation,
                                        const HitTestingTransformState* containerTransformState,
                                        const LayoutSize& translationOffset) const
{
    RefPtr<HitTestingTransformState> transformState;
    LayoutSize offset;
    if (containerTransformState) {
        // If we're already computing transform state, then it's relative to the container (which we know is non-null).
        transformState = HitTestingTransformState::create(*containerTransformState);
        offset = offsetFromAncestor(containerLayer);
    } else {
        // If this is the first time we need to make transform state, then base it off of hitTestLocation,
        // which is relative to rootLayer.
        transformState = HitTestingTransformState::create(hitTestLocation.transformedPoint(), hitTestLocation.transformedRect(), FloatQuad(hitTestRect));
        offset = offsetFromAncestor(rootLayer);
    }
    offset += translationOffset;

#if ENABLE(SPATIAL_PORTAL)
    if (auto projection = hostedPortalContentProjection(containerTransformState ? *containerLayer : *rootLayer))
        transformState->applyTransform(*projection);
#endif

    if (renderer().shouldUseTransformFromContainer(containerLayer ? &containerLayer->renderer() : nullptr)) {
        TransformationMatrix containerTransform;
        auto includePerspective = RenderObject::IncludePerspective::Yes;
#if ENABLE(SPATIAL_PORTAL)
        if (ignoresParentPerspectiveInSpatialPortalScene())
            includePerspective = RenderObject::IncludePerspective::No;
#endif
        renderer().getTransformFromContainer(offset, containerTransform, includePerspective);
        transformState->applyTransform(containerTransform);
    } else {
        transformState->translate(offset.width(), offset.height());
    }
    
    return transformState.releaseNonNull();
}

#if ENABLE(SPATIAL_PORTAL)
bool RenderLayer::isHostedInSpatialPortalScene() const
{
    return m_backing && m_backing->hostingSpatialPortalController();
}

bool RenderLayer::depthSortsSpatialPortalScene() const
{
    if (preserves3D() || !renderer().settings().spatialPortalEnabled())
        return false;

    CheckedPtr portalLayer = RenderLayerCompositor::spatialPortalReachableFrom(*this);
    RefPtr portalElement = portalLayer ? portalLayer->renderer().element() : nullptr;
    CheckedPtr controller = portalElement ? portalElement->spatialPortalController() : nullptr;
    return controller && controller->hasPromotedChildren();
}

bool RenderLayer::ignoresParentPerspectiveInSpatialPortalScene() const
{
    if (isHostedInSpatialPortalScene())
        return true;

    for (CheckedPtr current = this; current->participatesInPreserve3D(); current = current->parent()) {
        if (current->parent()->isHostedInSpatialPortalScene())
            return true;
    }
    return false;
}

RenderLayer* RenderLayer::enclosingHostedSpatialPortalChildLayer() const
{
    auto* promotedChild = RenderLayerCompositor::promotedSpatialPortalChildForLayer(const_cast<RenderLayer&>(*this));
    if (!promotedChild || !CheckedPtr { promotedChild }->isHostedInSpatialPortalScene())
        return nullptr;
    return promotedChild;
}

RenderLayer* RenderLayer::enclosingSpatialPortalLayerIfHosted() const
{
    CheckedPtr promotedChild = enclosingHostedSpatialPortalChildLayer();
    if (!promotedChild)
        return nullptr;
    return const_cast<RenderLayer*>(RenderLayerCompositor::spatialPortalForPromotedChild(*promotedChild));
}

static LayoutSize rendererOffsetInPortal(const RenderLayerModelObject& childRenderer, const RenderLayerModelObject& portalRenderer)
{
    CheckedPtr childContainer = childRenderer.container();
    if (!childContainer)
        return { };
    LayoutSize offset = childRenderer.offsetFromContainer(*childContainer, LayoutPoint());
    if (childContainer == &portalRenderer)
        return offset;
    if (portalRenderer.isDescendantOf(childContainer.get()))
        return offset - portalRenderer.offsetFromAncestorContainer(*childContainer);
    if (childContainer->isDescendantOf(&portalRenderer))
        return offset + childContainer->offsetFromAncestorContainer(portalRenderer);
    return offset;
}

std::optional<TransformationMatrix> RenderLayer::hostedPortalTransformForPainting(const TransformationMatrix& projection, const LayerPaintingInfo& paintingInfo, FloatSize alignedOffsetForThisLayer) const
{
    TransformationMatrix transform;
    if (m_transform)
        transform = (paintingInfo.paintBehavior & PaintBehavior::Snapshotting) ? currentTransform() : *m_transform;
    transform.translateRight(alignedOffsetForThisLayer.width(), alignedOffsetForThisLayer.height());
    transform = projection * transform;

    FloatPoint referencePoint = FloatRect(rendererBorderBoxRect()).center();
    if (!transform.isAffine() && !paintingInfo.paintDirtyRect.isInfinite()) {
        if (auto inverse = transform.inverse()) {
            bool clamped = false;
            auto projected = inverse->projectPoint(FloatRect(paintingInfo.paintDirtyRect).center(), &clamped);
            if (!clamped)
                referencePoint = projected;
        }
    }

    auto affine = transform.affineApproximation(referencePoint);
    if (!affine || !affine->isInvertible())
        return std::nullopt;
    return affine->toTransformationMatrix();
}

std::optional<TransformationMatrix> RenderLayer::hostedPortalContentProjection(const RenderLayer& space) const
{
    CheckedPtr controller = m_backing ? m_backing->hostingSpatialPortalController() : nullptr;
    CheckedPtr portalLayer = RenderLayerCompositor::spatialPortalForPromotedChild(*this);
    if (!controller || !portalLayer)
        return std::nullopt;

    CheckedRef portalRenderer = portalLayer->renderer();
    CheckedRef spaceRenderer = space.renderer();
    LayoutSize portalOffset;
    if (&space != portalLayer) {
        if (portalRenderer->isDescendantOf(spaceRenderer.ptr()))
            portalOffset = portalRenderer->offsetFromAncestorContainer(spaceRenderer);
        else if (spaceRenderer->isDescendantOf(portalRenderer.ptr()))
            portalOffset = -spaceRenderer->offsetFromAncestorContainer(portalRenderer);
    }
    TransformationMatrix projection;
    projection.translate(portalOffset.width(), portalOffset.height());

    RefPtr element = renderer().element();
    if (auto anchoredProjection = element ? controller->anchoredPromotedChildProjection(element->nodeIdentifier()) : std::nullopt) {
        projection.multiply(*anchoredProjection);
        auto offsetInPortal = rendererOffsetInPortal(renderer(), portalRenderer);
        projection.translate(-offsetInPortal.width(), -offsetInPortal.height());
    } else
        projection.multiply(controller->hostedContentProjection());

    projection.translate(-portalOffset.width(), -portalOffset.height());
    return projection;
}
#endif

static RefPtr<Element> flattenedParent(Element* element)
{
    if (!element)
        return nullptr;
    RefPtr parent = element->parentElementInComposedTree();
    while (parent) {
        if (!parent->isConnected() || parent->computedStyle()->display() != Style::DisplayType::Contents)
            break;
        parent = parent->parentElementInComposedTree();
    }
    return parent;
}

bool RenderLayer::ancestorLayerIsDOMParent(const RenderLayer* ancestor) const
{
    if (!ancestor)
        return false;
    RefPtr element = renderer().element();
    auto parent = flattenedParent(element.get());
    if (parent && ancestor->renderer().element() == parent)
        return true;
    if (renderer().style().pseudoElementType()) {
        auto parentPseudoId = parentPseudoElement(*renderer().style().pseudoElementType());
        return parentPseudoId && *parentPseudoId == ancestor->renderer().style().pseudoElementType();
    }
    return false;
}

bool RenderLayer::participatesInPreserve3D() const
{
    return parent() && parent()->preserves3D() && ancestorLayerIsDOMParent(protect(parent())) && (transform() || renderer().style().backfaceVisibility() == BackfaceVisibility::Hidden || preserves3D());
}

bool RenderLayer::setAnchorScrollAdjustment(LayoutSize offset)
{
    if (m_anchorScrollAdjustment == offset)
        return false;

    if (renderer().renderTreeBeingDestroyed())
        return false;

    // FIXME: Scroll offset should be adjusted in the scrolling tree so layers stay exactly in sync.
    m_anchorScrollAdjustment = offset;
    updateTransform();

    if (isComposited())
        setNeedsCompositingGeometryUpdate();

    return true;
}

void RenderLayer::clearAnchorScrollAdjustment()
{
    if (!m_anchorScrollAdjustment)
        return;

    if (renderer().renderTreeBeingDestroyed())
        return;

    m_anchorScrollAdjustment = { };
    updateTransform();

    if (isComposited())
        setNeedsCompositingGeometryUpdate();
}

// hitTestLocation and hitTestRect are relative to rootLayer.
// A 'flattening' layer is one preserves3D() == false.
// transformState.m_accumulatedTransform holds the transform from the containing flattening layer.
// transformState.m_lastPlanarPoint is the hitTestLocation in the plane of the containing flattening layer.
// transformState.m_lastPlanarQuad is the hitTestRect as a quad in the plane of the containing flattening layer.
// 
// If zOffset is non-null (which indicates that the caller wants z offset information), 
//  *zOffset on return is the z offset of the hit point relative to the containing flattening layer.
RenderLayer::HitLayer RenderLayer::hitTestLayer(RenderLayer* rootLayer, RenderLayer* containerLayer, const HitTestRequest& request, HitTestResult& result,
    const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, bool appliedTransform,
    const HitTestingTransformState* transformState, double* zOffset)
{
    updateLayerListsIfNeeded();

    if (!isSelfPaintingLayer() && !hasSelfPaintingLayerDescendant())
        return { };

    // Renderers that are captured in a view transition are not hit tested.
    if (renderer().effectiveCapturedInViewTransition())
        return { };

    // If we're hit testing 'SVG clip content' (aka. RenderSVGResourceClipper) do not early exit.
    if (m_svgData && !request.svgClipContent() && shouldSkipHitTestForSVG())
        return { };

    bool skipLayerForFixedContainerSampling = [&] {
        if (!request.isForFixedContainerSampling())
            return false;

        if (!m_hasViewportConstrainedDescendant && !isViewportConstrained() && !hasFixedAncestor() && !m_hasStickyAncestor)
            return true;

        if (hasCompositedScrollableOverflow() && !renderer().hasBackground())
            return true;

        return false;
    }();

    if (skipLayerForFixedContainerSampling)
        return { };

    // The natural thing would be to keep HitTestingTransformState on the stack, but it's big, so we heap-allocate.

    bool hasTransform = transform();
#if ENABLE(SPATIAL_PORTAL)
    hasTransform = hasTransform || isHostedInSpatialPortalScene();
#endif

    // Apply a transform if we have one.
    if (hasTransform && !appliedTransform) {
        if (enclosingPaginationLayer(IncludeCompositedPaginatedLayers))
            return hitTestTransformedLayerInFragments(rootLayer, containerLayer, request, result, hitTestRect, hitTestLocation, transformState, zOffset);

        // Make sure the parent's clip rects have been calculated.
        if (parent()) {
            ClipRectsContext clipRectsContext(rootLayer, RootRelativeClipRects, { ClipRectsOption::RespectOverflowClip });
            ClipRect clipRect = backgroundClipRect(clipRectsContext);
            // Test the enclosing clip now.
            if (!clipRect.intersects(hitTestLocation))
                return { };
        }

        return hitTestLayerByApplyingTransform(rootLayer, containerLayer, request, result, hitTestRect, hitTestLocation, transformState, zOffset);
    }

    // Ensure our lists and 3d status are up-to-date.
    update3DTransformedDescendantStatus();

    bool depthSortsSpatialPortalScene = false;
#if ENABLE(SPATIAL_PORTAL)
    depthSortsSpatialPortalScene = this->depthSortsSpatialPortalScene();
#endif

    RefPtr<HitTestingTransformState> localTransformState;
    if (appliedTransform) {
        // We computed the correct state in the caller (above code), so just reference it.
        ASSERT(transformState);
        localTransformState = const_cast<HitTestingTransformState*>(transformState);
    } else if (transformState || has3DTransformedDescendant() || preserves3D() || depthSortsSpatialPortalScene) {
        // We need transform state for the first time, or to offset the container state, so create it here.
        localTransformState = createLocalTransformState(rootLayer, containerLayer, hitTestRect, hitTestLocation, transformState);
    }

    // Check for hit test on backface if backface-visibility is 'hidden'
    if (localTransformState && renderer().style().backfaceVisibility() == BackfaceVisibility::Hidden) {
        std::optional<TransformationMatrix> invertedMatrix = localTransformState->m_accumulatedTransform.inverse();
        // If the z-vector of the matrix is negative, the back is facing towards the viewer.
        if (invertedMatrix && invertedMatrix.value().m33() < 0)
            return { };
    }

    // The following are used for keeping track of the z-depth of the hit point of 3d-transformed
    // descendants.
    double localZOffset = -std::numeric_limits<double>::infinity();
    double* zOffsetForDescendantsPtr = nullptr;

    bool depthSortDescendants = false;
    if (preserves3D() || depthSortsSpatialPortalScene) {
        depthSortDescendants = true;
        // Our layers can depth-test with our container, so share the z depth pointer with the container, if it passed one down.
        zOffsetForDescendantsPtr = zOffset ? zOffset : &localZOffset;
    } else if (zOffset)
        zOffsetForDescendantsPtr = nullptr;

    double selfZOffset = localTransformState ? computeZOffset(*localTransformState) : 0;

    // This variable tracks which layer the mouse ends up being inside.
    auto candidateLayer = HitLayer { nullptr, -std::numeric_limits<double>::infinity() };
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    LayerListMutationDetector mutationChecker(*this);
#endif

    auto offsetFromRoot = offsetFromAncestor(rootLayer);
    // FIXME: We need to correctly hit test the clip-path when we have an inline box too.
    if (CheckedPtr rendererBox = this->renderBox(); rendererBox && !Paint::BoxHitTester::hitTestClipPath(*DisplayIterator::rootBoxFor(*rendererBox), hitTestLocation, toLayoutPoint(offsetFromRoot)))
        return { };

    // Collect the fragments. This will compute the clip rectangles for each layer fragment.
    LayerFragments layerFragments;
    collectFragments(layerFragments, rootLayer, hitTestRect, IncludeCompositedPaginatedLayers, RootRelativeClipRects, { ClipRectsOption::RespectOverflowClip }, offsetFromRoot);

    // The resize control is painted on top of all content, so hit-test it first.
    LayoutPoint localPoint;
    if (canResize() && m_scrollableArea && protect(m_scrollableArea)->hitTestResizerInFragments(layerFragments, hitTestLocation, localPoint)) {
        renderer().updateHitTestResult(result, localPoint);
        return { this, selfZOffset };
    }

    {
        // foreignObject hosts HTML content, so use the standard z-order hit-test path.
        auto hitLayer = (m_svgData && !renderer().isRenderSVGForeignObject())
            ? hitTestChildrenForSVG(rootLayer, request, result, hitTestRect, hitTestLocation, localTransformState.get(), zOffsetForDescendantsPtr)
            : hitTestPositiveAndNormalFlowLists(rootLayer, request, result, hitTestRect, hitTestLocation, localTransformState.get(), zOffsetForDescendantsPtr, depthSortDescendants, candidateLayer);
        if (hitLayer.layer) {
            if (!depthSortDescendants)
                return hitLayer;
            if (hitLayer.zOffset > candidateLayer.zOffset)
                candidateLayer = hitLayer;
        }
    }

    auto isHitCandidate = [&](HitTestFilter filter) {
#if ENABLE(SPATIAL_PORTAL)
        if (filter == HitTestFilter::Self && depthSortDescendants && candidateLayer.layer && RenderLayerCompositor::isSpatialPortal(renderer()))
            return false;
#else
        UNUSED_PARAM(filter);
#endif
        return !depthSortDescendants || selfZOffset > candidateLayer.zOffset;
    };

    // Next we want to see if the mouse pos is inside the child RenderObjects of the layer. Check
    // every fragment in reverse order.
    if (isSelfPaintingLayer()) {
        // Hit test with a temporary HitTestResult, because we only want to commit to 'result' if we know we're frontmost.
        HitTestResult tempResult(result.hitTestLocation());
        bool insideFragmentForegroundRect = false;
        if (hitTestContentsForFragments(layerFragments, request, tempResult, hitTestLocation, HitTestFilter::Descendants, insideFragmentForegroundRect) && isHitCandidate(HitTestFilter::Descendants)) {
            if (request.resultIsElementList())
                result.append(tempResult, request);
            else
                result = tempResult;

            if (!depthSortDescendants)
                return { this, selfZOffset };

            // Foreground can depth-sort with descendant layers, so keep this as a candidate.
            candidateLayer = { this, selfZOffset };
        } else if (insideFragmentForegroundRect && request.resultIsElementList())
            result.append(tempResult, request);
    }

    // Now check our negative z-index children. Non-foreignObject SVG layers interleave
    // their negative-z children in DOM order; those were already tested via
    // hitTestChildrenForSVG() above, so skip the standard negative-z-order list here.
    if (!m_svgData || renderer().isRenderSVGForeignObject()) {
        auto hitLayer = hitTestLayerListAndMergeWithCandidate(negativeZOrderLayers(), rootLayer, request, result, hitTestRect, hitTestLocation, localTransformState.get(), zOffsetForDescendantsPtr, depthSortDescendants, candidateLayer);
        if (hitLayer.layer) {
            if (!depthSortDescendants)
                return hitLayer;
            if (hitLayer.zOffset > candidateLayer.zOffset)
                candidateLayer = hitLayer;
        }
    }

    // If we found a layer, return. Child layers, and foreground always render in front of background.
    if (candidateLayer.layer && !depthSortDescendants)
        return candidateLayer;

    if (isSelfPaintingLayer()) {
        HitTestResult tempResult(result.hitTestLocation());
        bool insideFragmentBackgroundRect = false;
        if (hitTestContentsForFragments(layerFragments, request, tempResult, hitTestLocation, HitTestFilter::Self, insideFragmentBackgroundRect) && isHitCandidate(HitTestFilter::Self)) {
            if (request.resultIsElementList())
                result.append(tempResult, request);
            else
                result = tempResult;

            if (!depthSortDescendants)
                return { this, selfZOffset };

            candidateLayer = { this, selfZOffset };
        }

        if (insideFragmentBackgroundRect && request.resultIsElementList())
            result.append(tempResult, request);
    }

    return candidateLayer;
}

bool RenderLayer::hitTestContentsForFragments(const LayerFragments& layerFragments, const HitTestRequest& request, HitTestResult& result,
    const HitTestLocation& hitTestLocation, HitTestFilter hitTestFilter, bool& insideClipRect) const
{
    if (layerFragments.isEmpty())
        return false;

    for (auto& fragment : std::views::reverse(layerFragments)) {
        if ((hitTestFilter == HitTestFilter::Self && !fragment.dirtyBackgroundRect().intersects(hitTestLocation))
            || (hitTestFilter == HitTestFilter::Descendants && !fragment.dirtyForegroundRect().intersects(hitTestLocation)))
            continue;
        insideClipRect = true;
        if (hitTestContents(request, result, fragment.layerBounds(), hitTestLocation, hitTestFilter))
            return true;
    }
    
    return false;
}

RenderLayer::HitLayer RenderLayer::hitTestTransformedLayerInFragments(RenderLayer* rootLayer, RenderLayer* containerLayer, const HitTestRequest& request, HitTestResult& result,
    const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, const HitTestingTransformState* transformState, double* zOffset)
{
    LayerFragments enclosingPaginationFragments;
    LayoutSize offsetOfPaginationLayerFromRoot;
    CheckedPtr paginatedLayer = enclosingPaginationLayer(IncludeCompositedPaginatedLayers);
    LayoutRect transformedExtent = transparencyClipBox(*this, paginatedLayer, HitTestingTransparencyClipBox, RootOfTransparencyClipBox);
    paginatedLayer->collectFragments(enclosingPaginationFragments, rootLayer, hitTestRect, IncludeCompositedPaginatedLayers,
        RootRelativeClipRects, { ClipRectsOption::RespectOverflowClip }, offsetOfPaginationLayerFromRoot, &transformedExtent);

    for (auto& fragment : std::views::reverse(enclosingPaginationFragments)) {
        
        // Apply the page/column clip for this fragment, as well as any clips established by layers in between us and
        // the enclosing pagination layer.
        LayoutRect clipRect = fragment.dirtyBackgroundRect().rect();

        // Now compute the clips within a given fragment
        if (parent() != paginatedLayer) {
            offsetOfPaginationLayerFromRoot = toLayoutSize(paginatedLayer->convertToLayerCoords(rootLayer, toLayoutPoint(offsetOfPaginationLayerFromRoot)));
    
            ClipRectsContext clipRectsContext(paginatedLayer, RootRelativeClipRects, { ClipRectsOption::RespectOverflowClip });
            LayoutRect parentClipRect = backgroundClipRect(clipRectsContext).rect();
            parentClipRect.move(fragment.paginationOffset + offsetOfPaginationLayerFromRoot);
            clipRect.intersect(parentClipRect);
        }
        
        if (!hitTestLocation.intersects(clipRect))
            continue;

        auto hitLayer = hitTestLayerByApplyingTransform(rootLayer, containerLayer, request, result, hitTestRect, hitTestLocation,
            transformState, zOffset, fragment.paginationOffset);
        if (hitLayer.layer)
            return hitLayer;
    }
    
    return { };
}

RenderLayer::HitLayer RenderLayer::hitTestLayerByApplyingTransform(RenderLayer* rootLayer, RenderLayer* containerLayer, const HitTestRequest& request, HitTestResult& result,
    const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, const HitTestingTransformState* transformState, double* zOffset, const LayoutSize& translationOffset)
{
    // Create a transform state to accumulate this transform.
    Ref<HitTestingTransformState> newTransformState = createLocalTransformState(rootLayer, containerLayer, hitTestRect, hitTestLocation, transformState, translationOffset);

    // If the transform can't be inverted, then don't hit test this layer at all.
    if (!newTransformState->m_accumulatedTransform.isInvertible())
        return { };

    // Compute the point and the hit test rect in the coords of this layer by using the values
    // from the transformState, which store the point and quad in the coords of the last flattened
    // layer, and the accumulated transform which lets up map through preserve-3d layers.
    //
    // We can't just map hitTestLocation and hitTestRect because they may have been flattened (losing z)
    // by our container.
    auto localPoint = newTransformState->mappedPoint();
    auto localHitTestRect = newTransformState->boundsOfMappedArea();
    HitTestLocation newHitTestLocation;
    if (hitTestLocation.isRectBasedTest()) {
        auto localPointQuad = newTransformState->mappedQuad();
        newHitTestLocation = HitTestLocation(localPoint, localPointQuad);
    } else {
        auto localPointQuad = newTransformState->boundsOfMappedQuad();
        newHitTestLocation = HitTestLocation(localPoint, FloatRect { localPointQuad }, HitTestLocation::RectBased::No);
    }

    // Now do a hit test with the root layer shifted to be us.
    return hitTestLayer(this, containerLayer, request, result, localHitTestRect, newHitTestLocation, true, newTransformState.ptr(), zOffset);
}

bool RenderLayer::hitTestContentForRenderer(const HitTestRequest& request, HitTestResult& result, const HitTestLocation& hitTestLocation, const LayoutPoint& rendererOrigin, HitTestFilter hitTestFilter) const
{
    if (Paint::isBoxTreeBox(renderer()))
        return Paint::hitTestAllActions(*DisplayIterator::rootBoxFor(downcast<RenderBox>(renderer())), request, result, hitTestLocation, rendererOrigin, hitTestFilter);

    auto accumulatedOffset = rendererOrigin - toLayoutSize(rendererLocation());

    if (renderer().isSVGRenderer()) {
        return Paint::hitTestInActionOrder(hitTestFilter, [&](HitTestAction hitTestAction) {
            return Paint::hitTestSVG(renderer(), request, result, hitTestLocation, accumulatedOffset, hitTestAction);
        });
    }

    // An inline box has no box of its own to hit test. Its fragments are part of the containing block's inline content.
    ASSERT(renderer().isInlineBox());
    CheckedRef inlineBox = downcast<RenderBoxModelObject>(renderer());
    CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(inlineBox.get());
    if (!lineLayout)
        return false;

    return Paint::hitTestInActionOrder(hitTestFilter, [&](HitTestAction hitTestAction) {
        return lineLayout->hitTest(request, result, hitTestLocation, accumulatedOffset, hitTestAction, inlineBox.ptr());
    });
}

bool RenderLayer::hitTestContents(const HitTestRequest& request, HitTestResult& result, const LayoutRect& layerBounds, const HitTestLocation& hitTestLocation, HitTestFilter hitTestFilter) const
{
    ASSERT(isSelfPaintingLayer() || hasSelfPaintingLayerDescendant());
    if (!hitTestContentForRenderer(request, result, hitTestLocation, layerBounds.location(), hitTestFilter)) {
        // It's wrong to set innerNode, but then claim that you didn't hit anything, unless it is
        // a rect-based test.
        ASSERT(!result.innerNode() || (request.resultIsElementList() && result.listBasedTestResult().size()));
        return false;
    }

    // For positioned generated content, we might still not have a
    // node by the time we get to the layer level, since none of
    // the content in the layer has an element. So just walk up
    // the tree.
    if (!result.innerNode() || !result.innerNonSharedNode()) {
        RefPtr e = enclosingElement();
        if (!result.innerNode())
            result.setInnerNode(e);
        if (!result.innerNonSharedNode())
            result.setInnerNonSharedNode(e);
    }
        
    return true;
}

RenderLayer::HitLayer RenderLayer::hitTestList(LayerList layerIterator, RenderLayer* rootLayer, const HitTestRequest& request, HitTestResult& result, const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, const HitTestingTransformState* transformState, double* zOffsetForDescendants, bool depthSortDescendants)
{
    if (layerIterator.begin() == layerIterator.end())
        return { };

    if (!hasSelfPaintingLayerDescendant())
        return { };

    if (CheckedPtr renderBox = this->renderBox(); renderBox && isSkippedContentRoot(*renderBox))
        return { };

    auto resultLayer = HitLayer { nullptr, -std::numeric_limits<double>::infinity() };

    RefPtr<HitTestingTransformState> flattenedTransformState;
    double unflattenedZOffset = 0;
    // Walk a snapshot; see snapshotLayerList().
    auto layers = snapshotLayerList(layerIterator);
    for (auto iter = layers.rbegin(); iter != layers.rend(); ++iter) {
        CheckedPtr childLayer = iter->get();
        if (!childLayer)
            continue;

        // If we're about to cross a flattening boundary, then pass the (lazily-initialized)
        // flattened transfomState to the child layer.
        RefPtr transformStateForChild = transformState;
        if (transformState && !childLayer->participatesInPreserve3D()) {
            if (!flattenedTransformState) {
                flattenedTransformState = HitTestingTransformState::create(*transformState);
                flattenedTransformState->flatten();
                unflattenedZOffset = computeZOffset(*transformState);
            }
            transformStateForChild = flattenedTransformState;
        }

        HitTestResult tempResult(result.hitTestLocation());
        auto hitLayer = childLayer->hitTestLayer(rootLayer, this, request, tempResult, hitTestRect, hitTestLocation, false, transformStateForChild, zOffsetForDescendants);

        // If it is a list-based test, we can safely append the temporary result since it might had hit
        // nodes but not necessarily had hitLayer set.
        ASSERT(!result.isRectBasedTest() || request.resultIsElementList());
        if (request.resultIsElementList())
            result.append(tempResult, request);

        if (hitLayer.layer) {
            // If the child was flattened, then override the returned depth with the depth of the
            // plane we flattened into (ourselves) instead.
            if (transformStateForChild == flattenedTransformState) {
#if ENABLE(SPATIAL_PORTAL)
                CheckedPtr promotedChild = RenderLayerCompositor::isSpatialPortal(childLayer->renderer()) ? nullptr : RenderLayerCompositor::promotedSpatialPortalChildForLayer(*hitLayer.layer);
                if (!promotedChild || !promotedChild->isHostedInSpatialPortalScene() || RenderLayerCompositor::promotedSpatialPortalChildForLayer(*this))
#endif
                hitLayer.zOffset = unflattenedZOffset;
            }

            if (!depthSortDescendants || hitLayer.zOffset > resultLayer.zOffset) {
                resultLayer = hitLayer;
                if (!request.resultIsElementList())
                    result = tempResult;
                if (!depthSortDescendants)
                    break;
            }
        }
    }

    return resultLayer;
}

RenderLayer::HitLayer RenderLayer::hitTestPositiveAndNormalFlowLists(RenderLayer* rootLayer, const HitTestRequest& request, HitTestResult& result, const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, const HitTestingTransformState* transformState, double* zOffsetForDescendants, bool depthSortDescendants, HitLayer& candidateLayer)
{
    // Begin by walking our list of positive layers from highest z-index down to the lowest z-index.
    auto hitLayer = hitTestList(positiveZOrderLayers(), rootLayer, request, result, hitTestRect, hitTestLocation, transformState, zOffsetForDescendants, depthSortDescendants);
    if (hitLayer.layer) {
        if (!depthSortDescendants)
            return hitLayer;
        if (hitLayer.zOffset > candidateLayer.zOffset)
            candidateLayer = hitLayer;
    }

    // Now check our overflow objects.
    return hitTestLayerListAndMergeWithCandidate(normalFlowLayers(), rootLayer, request, result, hitTestRect, hitTestLocation, transformState, zOffsetForDescendants, depthSortDescendants, candidateLayer);
}

RenderLayer::HitLayer RenderLayer::hitTestLayerListAndMergeWithCandidate(LayerList layerIterator, RenderLayer* rootLayer, const HitTestRequest& request, HitTestResult& result, const LayoutRect& hitTestRect, const HitTestLocation& hitTestLocation, const HitTestingTransformState* transformState, double* zOffsetForDescendants, bool depthSortDescendants, HitLayer& candidateLayer)
{
    HitTestResult tempResult(result.hitTestLocation());
    auto hitLayer = hitTestList(layerIterator, rootLayer, request, tempResult, hitTestRect, hitTestLocation, transformState, zOffsetForDescendants, depthSortDescendants);

    if (request.resultIsElementList())
        result.append(tempResult, request);

    if (hitLayer.layer) {
        if (!depthSortDescendants || hitLayer.zOffset > candidateLayer.zOffset) {
            if (!request.resultIsElementList())
                result = tempResult;

            candidateLayer = hitLayer;
        }

        if (!depthSortDescendants)
            return hitLayer;
    }

    return { };
}

void RenderLayer::verifyClipRects()
{
#ifdef CHECK_CACHED_CLIP_RECTS
    if (!m_clipRectsCache)
        return;

    for (int i = 0; i < NumCachedClipRectsTypes; ++i) {
        if (!m_clipRectsCache->m_clipRectsRoot[i])
            continue;

        ClipRectsContext clipRectsContext(m_clipRectsCache->m_clipRectsRoot[i], (ClipRectsType)i, { });
        verifyClipRect(clipRectsContext);

        clipRectsContext.options.add(ClipRectsOption::RespectOverflowClip);
        verifyClipRect(clipRectsContext);
    }
#endif
}

void RenderLayer::verifyClipRect(const ClipRectsContext& clipRectsContext)
{
#ifdef CHECK_CACHED_CLIP_RECTS
    ASSERT(m_clipRectsCache);
    if (auto* clipRects = m_clipRectsCache->getClipRects(clipRectsContext)) {

        // This code is useful to check cached clip rects, but is too expensive to leave enabled in debug builds by default.
        ClipRectsContext tempContext(clipRectsContext);
        tempContext.options.add(ClipRectsOption::Temporary);
        Ref<ClipRects> tempClipRects = ClipRects::create();
        calculateClipRects(tempContext, tempClipRects);
        ASSERT(tempClipRects.get() == *clipRects);
    }
#else
    UNUSED_PARAM(clipRectsContext);
#endif
}


Ref<ClipRects> RenderLayer::updateClipRects(const ClipRectsContext& clipRectsContext)
{
    ClipRectsType clipRectsType = clipRectsContext.clipRectsType;
    ASSERT(clipRectsType < NumCachedClipRectsTypes);
    ASSERT(!clipRectsContext.options.contains(ClipRectsOption::Temporary));
    ASSERT(!clipRectsContext.options.contains(ClipRectsOption::OutsideFilter));
    if (m_clipRectsCache) {
        if (auto* clipRects = m_clipRectsCache->getClipRects(clipRectsContext)) {
            ASSERT(clipRectsContext.rootLayer == m_clipRectsCache->m_clipRectsRoot[clipRectsType]);
            verifyClipRect(clipRectsContext);
            return *clipRects; // We have the correct cached value.
        }
    }
    
    if (!m_clipRectsCache)
        m_clipRectsCache = makeUnique<ClipRectsCache>();

#if ASSERT_ENABLED
    m_clipRectsCache->m_clipRectsRoot[clipRectsType] = clipRectsContext.rootLayer;
#endif
    ASSERT(std::to_underlying(clipRectsContext.overlayScrollbarSizeRelevancy()) == (clipRectsContext.clipRectsType == RootRelativeClipRects));

    RefPtr<ClipRects> parentClipRects = this->parentClipRects(clipRectsContext);

    auto clipRects = ClipRects::create();
    calculateClipRects(clipRectsContext, clipRects);

    if (parentClipRects && *parentClipRects == clipRects) {
        m_clipRectsCache->setClipRects(clipRectsType, clipRectsContext.respectOverflowClip(), parentClipRects.copyRef());
        return parentClipRects.releaseNonNull();
    }

    m_clipRectsCache->setClipRects(clipRectsType, clipRectsContext.respectOverflowClip(), clipRects.copyRef());
    return clipRects;
}

ClipRects* RenderLayer::clipRects(const ClipRectsContext& context) const
{
    ASSERT(context.clipRectsType < NumCachedClipRectsTypes);
    ASSERT(!context.options.contains(ClipRectsOption::Temporary));
    ASSERT(!context.options.contains(ClipRectsOption::OutsideFilter));
    if (!m_clipRectsCache)
        return nullptr;
    return m_clipRectsCache->getClipRects(context);
}

bool RenderLayer::clipCrossesPaintingBoundary(ClipRectsType clipRectsType) const
{
    if (parent()->enclosingPaginationLayer(IncludeCompositedPaginatedLayers) != enclosingPaginationLayer(IncludeCompositedPaginatedLayers))
        return true;

    // Root-relative clip rects don't depend on the repaint target.
    if (clipRectsType == RootRelativeClipRects)
        return false;

    // In this case, enclosingRepaintTargetLayer() starts at parent() and finds the same target as
    // parent()->enclosingRepaintTargetLayer().
    if (paintOrderParent() == parent() && !repaintTargetForLayer(*this))
        return false;

    return parent()->enclosingRepaintTargetLayer() != enclosingRepaintTargetLayer();
}

void RenderLayer::calculateClipRects(const ClipRectsContext& clipRectsContext, ClipRects& clipRects) const
{
    if (!parent()) {
        // The root layer's clip rect is always infinite.
        clipRects.reset();
        return;
    }

    if (auto parentClipRects = this->parentClipRects(clipRectsContext))
        clipRects = *parentClipRects;
    else
        clipRects.reset();

    // A fixed object is essentially the root of its containing block hierarchy, so when
    // we encounter such an object, we reset our clip rects to the fixedClipRect.
    if (renderer().isFixedPositioned()) {
        clipRects.setPosClipRect(clipRects.fixedClipRect());
        clipRects.setOverflowClipRect(clipRects.fixedClipRect());
        clipRects.setFixed(true);
    } else if (renderer().isInFlowPositioned())
        clipRects.setPosClipRect(clipRects.overflowClipRect());
    else if (renderer().shouldUsePositionedClipping())
        clipRects.setOverflowClipRect(clipRects.posClipRect());

    // Update the clip rects that will be passed to child layers.
#if PLATFORM(IOS_FAMILY)
    if (renderer().hasClipOrNonVisibleOverflow() && (clipRectsContext.respectOverflowClip() || this != clipRectsContext.rootLayer)) {
#else
    if ((renderer().hasNonVisibleOverflow() && (clipRectsContext.respectOverflowClip() || this != clipRectsContext.rootLayer)) || renderer().hasClip()) {
#endif
        // This layer establishes a clip of some kind.

        // FIXME: Transforming a clip doesn't make a whole lot of sense, since it we have to round out to the
        // bounding box of the transformed quad.
        // It would be better for callers to transform rects into the coordinate space of the nearest clipped layer, apply
        // the clip in local space, and then repeat until the required coordinate space is reached.
        bool needsTransform = clipRectsContext.clipRectsType == AbsoluteClipRects ? m_hasTransformedAncestor || !canUseOffsetFromAncestor() : !canUseOffsetFromAncestor(*clipRectsContext.rootLayer);

        LayoutPoint offset;
        if (!needsTransform)
            offset = toLayoutPoint(offsetFromAncestor(protect(clipRectsContext.rootLayer), AdjustForColumns));

        if (clipRects.fixed() && &clipRectsContext.rootLayer->renderer() == &renderer().view())
            offset -= toLayoutSize(protect(renderer().view().frameView())->scrollPositionForFixedPosition());

        if (renderer().hasNonVisibleOverflow()) {
            ClipRect newOverflowClip = rendererOverflowClipRectForChildLayers({ }, clipRectsContext.overlayScrollbarSizeRelevancy());

            if (!newOverflowClip.isInfinite()) {
                if (needsTransform) {
                    CheckedRef rootRenderer = clipRectsContext.rootLayer->renderer();
                    newOverflowClip = LayoutRect(renderer().localToContainerQuad(FloatRect(newOverflowClip.rect()), rootRenderer.ptr()).boundingBox());
                }
                newOverflowClip.moveBy(offset);
                newOverflowClip.setAffectedByRadius(renderer().usedStyle().hasBorderRadiusOrBorderShape());
                clipRects.setOverflowClipRect(intersection(newOverflowClip, clipRects.overflowClipRect()));
                if (renderer().canContainAbsolutelyPositionedObjects())
                    clipRects.setPosClipRect(intersection(newOverflowClip, clipRects.posClipRect()));
                if (renderer().canContainFixedPositionObjects())
                    clipRects.setFixedClipRect(intersection(newOverflowClip, clipRects.fixedClipRect()));
            }
        }
        if (renderer().hasClip()) {
            if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer())) {
                LayoutRect newPosClip = box->clipRect({ });
                if (needsTransform) {
                    CheckedRef rootRenderer = clipRectsContext.rootLayer->renderer();
                    newPosClip = LayoutRect(renderer().localToContainerQuad(FloatRect(newPosClip), rootRenderer.ptr()).boundingBox());
                }
                newPosClip.moveBy(offset);
                clipRects.setPosClipRect(intersection(newPosClip, clipRects.posClipRect()));
                clipRects.setOverflowClipRect(intersection(newPosClip, clipRects.overflowClipRect()));
                clipRects.setFixedClipRect(intersection(newPosClip, clipRects.fixedClipRect()));
            }
        }
    } else if (renderer().hasNonVisibleOverflow() && transform() && renderer().usedStyle().hasBorderRadiusOrBorderShape())
        clipRects.setOverflowClipRectAffectedByRadius();

    // A float painted as its own root layer (e.g. through its transform) is already clipped as a whole (see backgroundClipRect).
    if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer()); box && clipRectsContext.rootLayer != this && box->isClippedByLineClamp()) {
        if (auto blockEndClipRect = LineClampUpdater::blockEndClipRect(*box, protect(clipRectsContext.rootLayer->renderer()))) {
            clipRects.setPosClipRect(intersection(*blockEndClipRect, clipRects.posClipRect()));
            clipRects.setOverflowClipRect(intersection(*blockEndClipRect, clipRects.overflowClipRect()));
            clipRects.setFixedClipRect(intersection(*blockEndClipRect, clipRects.fixedClipRect()));
        }
    }

    LOG_WITH_STREAM(ClipRects, stream << "RenderLayer " << this << " calculateClipRects " << clipRectsContext << " computed " << clipRects);
}

RefPtr<ClipRects> RenderLayer::parentClipRects(const ClipRectsContext& clipRectsContext) const
{
    if (clipRectsContext.rootLayer == this || !parent())
        return nullptr;

    if (clipRectsContext.clipRectsType == PaintingClipRects && m_suppressAncestorClippingInsideFilter && !clipRectsContext.options.contains(ClipRectsOption::OutsideFilter))
        return nullptr;

    CheckedPtr containerLayer = parent();
    auto temporaryParentClipRects = [&](const ClipRectsContext& clipContext) {
        auto parentClipRects = ClipRects::create();
        containerLayer->calculateClipRects(clipContext, parentClipRects);
        return parentClipRects;
    };

    if (clipRectsContext.options.contains(ClipRectsOption::Temporary) || clipRectsContext.options.contains(ClipRectsOption::OutsideFilter))
        return temporaryParentClipRects(clipRectsContext);

    if (clipRectsContext.clipRectsType != AbsoluteClipRects && clipCrossesPaintingBoundary(clipRectsContext.clipRectsType)) {
        ClipRectsContext tempClipRectsContext(clipRectsContext);
        tempClipRectsContext.options.add(ClipRectsOption::Temporary);
        return temporaryParentClipRects(tempClipRectsContext);
    }

    return containerLayer->updateClipRects(clipRectsContext);
}

NODELETE static inline ClipRect backgroundClipRectForPosition(const ClipRects& parentRects, Style::PositionType position)
{
    if (position == Style::PositionType::Fixed)
        return parentRects.fixedClipRect();

    if (isAbsoluteOrSpatialAbsolute(position))
        return parentRects.posClipRect();

    return parentRects.overflowClipRect();
}

ClipRect RenderLayer::backgroundClipRect(const ClipRectsContext& clipRectsContext) const
{
    ASSERT(parent());
    // A reflection paints outside the box it reflects, so it is clipped like that box and not by that box's own clip.
    if (isReflection())
        return protect(parent())->backgroundClipRect(clipRectsContext);

    ClipRect backgroundClipRect;
    auto parentRects = parentClipRects(clipRectsContext);
    if (!parentRects) {
        backgroundClipRect.reset();
        return backgroundClipRect;
    }
    backgroundClipRect = backgroundClipRectForPosition(*parentRects, renderer().style().position());
    if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer()); box && box->isClippedByLineClamp()) {
        if (auto blockEndClipRect = LineClampUpdater::blockEndClipRect(*box, protect(clipRectsContext.rootLayer->renderer())))
            backgroundClipRect.intersect(*blockEndClipRect);
    }
    // Note: infinite clipRects should not be scrolled here, otherwise they will accidentally no longer be considered infinite.
    if (parentRects->fixed() && &clipRectsContext.rootLayer->renderer() == &renderer().view() && !backgroundClipRect.isInfinite())
        backgroundClipRect.moveBy(protect(renderer().view().frameView())->scrollPositionForFixedPosition());

    LOG_WITH_STREAM(ClipRects, stream << "RenderLayer " << this << " backgroundClipRect with context " << clipRectsContext << " returning " << backgroundClipRect);
    return backgroundClipRect;
}

ClipRect RenderLayer::calculateBackgroundClipRect(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot) const
{
    ClipRect backgroundClipRect = LayoutRect::infiniteRect();

    if (clipRectsContext.rootLayer != this && parent())
        backgroundClipRect = this->backgroundClipRect(clipRectsContext);

    bool shouldApplyClip = clipRectsContext.clipRectsType != PaintingClipRects
        || !m_suppressAncestorClippingInsideFilter
        || clipRectsContext.options.contains(ClipRectsOption::OutsideFilter);

    if (shouldApplyClip && renderer().hasClip()) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer())) {
            // Clip applies to *us* as well, so update the damageRect.
            auto newPosClip = box->clipRect(toLayoutPoint(offsetFromRoot));
            backgroundClipRect.intersect(newPosClip);
        }
    }

    return backgroundClipRect;
}

ClipRect RenderLayer::calculateBackgroundRect(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot) const
{
    return calculateBackgroundRect(clipRectsContext, offsetFromRoot, calculateBackgroundClipRect(clipRectsContext, offsetFromRoot));
}

ClipRect RenderLayer::calculateBackgroundRect(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot, ClipRect backgroundRect) const
{
    if (clipRectsContext.options.contains(ClipRectsOption::OutsideFilter) || !renderer().hasClipOrNonVisibleOverflow())
        return backgroundRect;

    if (this == clipRectsContext.rootLayer && !clipRectsContext.respectOverflowClip())
        return backgroundRect;

    // If we establish a clip at all, then make sure our background rect is intersected with our layer's bounds including our visual overflow,
    // since any visual overflow like box-shadow or border-outset is not clipped by overflow:auto/hidden.
    if (rendererHasVisualOverflow()) {
        auto layerBoundsWithVisualOverflow = rendererVisualOverflowRect();
        if (renderer().isRenderBox())
            renderBox()->blockStartRelativeToPhysical(layerBoundsWithVisualOverflow); // Layers are in physical coordinates, so the overflow has to be converted.

        layerBoundsWithVisualOverflow.move(offsetFromRoot);
        backgroundRect.intersect(layerBoundsWithVisualOverflow);
        return backgroundRect;
    }

    auto bounds = rendererBorderBoxRect();

    // Shift the bounds into the root layer's coordinate space.
    bounds.move(offsetFromRoot);
    backgroundRect.intersect(bounds);
    return backgroundRect;
}

ClipRect RenderLayer::calculateForegroundRect(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot) const
{
    return calculateForegroundRect(clipRectsContext, offsetFromRoot, calculateBackgroundClipRect(clipRectsContext, offsetFromRoot));
}

ClipRect RenderLayer::calculateForegroundRect(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot, ClipRect foregroundRect) const
{
    if (clipRectsContext.options.contains(ClipRectsOption::OutsideFilter) || !renderer().hasNonVisibleOverflow())
        return foregroundRect;

    // This layer establishes a clip of some kind.
    if (this != clipRectsContext.rootLayer || clipRectsContext.respectOverflowClip()) {
        auto overflowClipRect = rendererOverflowClipRectForPainting(toLayoutPoint(offsetFromRoot), clipRectsContext.overlayScrollbarSizeRelevancy());
        if (!overflowClipRect.isInfinite()) {
            foregroundRect.intersect(overflowClipRect);
            foregroundRect.setAffectedByRadius(true);
        }
        return foregroundRect;
    }

    if (transform() && renderer().usedStyle().hasBorderRadiusOrBorderShape())
        foregroundRect.setAffectedByRadius(true);

    return foregroundRect;
}

LayerFragment::Rects RenderLayer::calculateRects(const ClipRectsContext& clipRectsContext, const LayoutSize& offsetFromRoot, const LayoutRect& paintDirtyRect) const
{
    auto layerBounds = LayoutRect(toLayoutPoint(offsetFromRoot), size());
    // Both rects start from the same ancestor-derived clip, which is costly to compute, so compute it once.
    auto backgroundClipRect = calculateBackgroundClipRect(clipRectsContext, offsetFromRoot);
    auto backgroundRect = calculateBackgroundRect(clipRectsContext, offsetFromRoot, backgroundClipRect);
    auto foregroundRect = calculateForegroundRect(clipRectsContext, offsetFromRoot, WTF::move(backgroundClipRect));
    return { layerBounds, paintDirtyRect, backgroundRect, foregroundRect };
}

LayoutRect RenderLayer::childrenClipRect() const
{
    // FIXME: border-radius not accounted for.
    CheckedPtr clippingRootLayer = clippingRootForPainting();
    ClipRectsContext clipRectsContext(clippingRootLayer, PaintingClipRects, { ClipRectsOption::Temporary });
    // Need to use temporary clip rects, because the value of 'dontClipToOverflow' may be different from the painting path (<rdar://problem/11844909>).
    auto foregroundRect = calculateForegroundRect(clipRectsContext, offsetFromAncestor(clippingRootLayer));
    if (foregroundRect.rect().isInfinite())
        return protect(renderer().view())->unscaledDocumentRect();

    auto absoluteClippingRect = clippingRootLayer->renderer().localToAbsoluteQuad(FloatQuad(foregroundRect.rect())).enclosingBoundingBox();
    return intersection(absoluteClippingRect, protect(renderer().view())->unscaledDocumentRect());
}

LayoutRect RenderLayer::clipRectRelativeToAncestor(const RenderLayer* ancestor, LayoutSize offsetFromAncestor, const LayoutRect& constrainingRect, bool temporaryClipRects) const
{
    auto options = clipRectDefaultOptions;
    if ((m_enclosingPaginationLayer && m_enclosingPaginationLayer != ancestor) || temporaryClipRects)
        options.add(ClipRectsOption::Temporary);
    ClipRectsContext clipRectsContext(ancestor, PaintingClipRects, options);
    auto backgroundRect = calculateBackgroundRect(clipRectsContext, offsetFromAncestor);
    return intersection(backgroundRect.rect(), constrainingRect);
}

LayoutRect RenderLayer::selfClipRect() const
{
    // FIXME: border-radius not accounted for.
    CheckedPtr clippingRootLayer = clippingRootForPainting();
    LayoutRect clipRect = clipRectRelativeToAncestor(clippingRootLayer, offsetFromAncestor(clippingRootLayer), protect(renderer().view())->documentRect());
    return clippingRootLayer->renderer().localToAbsoluteQuad(FloatQuad(clipRect)).enclosingBoundingBox();
}

void RenderLayer::addBlockSelectionGapsBounds(const LayoutRect& bounds)
{
    m_blockSelectionGapsBounds.unite(enclosingIntRect(bounds));
}

void RenderLayer::clearBlockSelectionGapsBounds()
{
    m_blockSelectionGapsBounds = IntRect();
    for (RenderLayer* child = firstChild(); child; child = child->nextSibling())
        child->clearBlockSelectionGapsBounds();
}

void RenderLayer::repaintBlockSelectionGaps()
{
    for (RenderLayer* child = firstChild(); child; child = child->nextSibling())
        child->repaintBlockSelectionGaps();

    if (m_blockSelectionGapsBounds.isEmpty())
        return;

    LayoutRect rect = m_blockSelectionGapsBounds;
    if (m_scrollableArea)
        rect.moveBy(-protect(m_scrollableArea)->scrollPosition());
    if (renderer().hasNonVisibleOverflow() && !usesCompositedScrolling())
        rect.intersect(downcast<RenderBox>(renderer()).overflowClipRect({ }));
    if (renderer().hasClip())
        rect.intersect(downcast<RenderBox>(renderer()).clipRect({ }));
    // m_blockSelectionGapsBounds is in physical coordinates, but repaintRectangle() expects block-start relative coordinates.
    if (auto* box = dynamicDowncast<RenderBox>(renderer()))
        box->physicalToBlockStartRelative(rect);
    if (!rect.isEmpty())
        renderer().repaintRectangle(rect);
}

bool RenderLayer::intersectsDamageRect(const LayoutRect& layerBounds, const LayoutRect& damageRect, const RenderLayer* rootLayer, const LayoutSize& offsetFromRoot, const std::optional<LayoutRect>& cachedBoundingBox) const
{
    // Always examine the canvas and the root.
    // FIXME: Could eliminate the isDocumentElementRenderer() check if we fix background painting so that the RenderView
    // paints the root's background.
    if (isRenderViewLayer() || renderer().isDocumentElementRenderer())
        return true;

    if (damageRect.isInfinite())
        return true;

    if (damageRect.isEmpty())
        return false;

    // If we aren't an inline flow, and our layer bounds do intersect the damage rect, then we can return true.
    if (!renderer().isInlineBox() && layerBounds.intersects(damageRect))
        return true;

    // Otherwise we need to compute the bounding box of this single layer and see if it intersects
    // the damage rect. It's possible the fragment computed the bounding box already, in which case we
    // can use the cached value.
    if (cachedBoundingBox)
        return cachedBoundingBox->intersects(damageRect);

    return boundingBox(rootLayer, offsetFromRoot).intersects(damageRect);
}

LayoutRect RenderLayer::localBoundingBox(OptionSet<CalculateLayerBoundsFlag> flags) const
{
    // There are three special cases we need to consider.
    // (1) Inline Flows.  For inline flows we will create a bounding box that fully encompasses all of the lines occupied by the
    // inline.  In other words, if some <span> wraps to three lines, we'll create a bounding box that fully encloses the
    // line boxes of all three lines (including overflow on those lines).
    // (2) Left/Top Overflow.  The width/height of layers already includes right/bottom overflow.  However, in the case of left/top
    // overflow, we have to create a bounding box that will extend to include this overflow.
    // (3) Floats.  When a layer has overhanging floats that it paints, we need to make sure to include these overhanging floats
    // as part of our bounding box.  We do this because we are the responsible layer for both hit testing and painting those
    // floats.
    LayoutRect result;
    if (renderer().isInlineBox())
        result = downcast<RenderBoxModelObject>(renderer()).visualOverflowRect();
    else if (CheckedPtr modelObject = dynamicDowncast<RenderSVGModelObject>(renderer()))
        result = modelObject->visualOverflowRectEquivalent();
    else if (CheckedPtr tableRow = dynamicDowncast<RenderTableRow>(renderer())) {
        // Our bounding box is just the union of all of our cells' border/overflow rects.
        for (CheckedPtr cell = tableRow->firstCell(); cell; cell = cell->nextCell()) {
            LayoutRect bbox = cell->borderBoxRect();
            result.unite(bbox);
            LayoutRect overflowRect = tableRow->visualOverflowRect();
            if (bbox != overflowRect)
                result.unite(overflowRect);
        }
    } else {
        CheckedPtr box = renderBox();
        ASSERT(box);
        // An SVG renderer (<text>, <foreignObject>) is masked by an SVG mask resource, and its visual
        // overflow rect already covers that resource. The CSS mask clip rect comes from the border box
        // and leaves out the SVG content that spills outside it, so it would cut that content off.
        if (!(flags & DontConstrainForMask) && box->hasMask() && !box->maskHasNoClipLayer() && !box->isSVGLayerAwareRenderer()) {
            result = box->maskClipRect(LayoutPoint());
            box->physicalToBlockStartRelative(result); // The mask clip rect is in physical coordinates, so we have to convert it, since localBoundingBox is not.
        } else if (flags.contains(ExcludeFilterOutsetsFromSelfBounds) && !box->hasLayoutOverflow()) {
            ASSERT(box->hasFilter());
            result = box->applyVisualEffectOverflow(box->borderBoxRect(), { RenderBox::VisualEffectOverflowOption::ExcludeFilterOutsets });
        } else
            result = box->visualOverflowRect();

        if (flags.contains(IncludeRootBackgroundPaintingArea) && renderer().isDocumentElementRenderer()) {
            // If the root layer becomes composited (e.g. because some descendant with negative z-index is composited),
            // then it has to be big enough to cover the viewport in order to display the background. This is akin
            // to the code in RenderBox::paintRootBoxFillLayers().
            CheckedRef frameView = renderer().view().frameView();
            result.setWidth(std::max(result.width(), frameView->contentsWidth() - result.x()));
            result.setHeight(std::max(result.height(), frameView->contentsHeight() - result.y()));
        }
    }
    return result;
}

LayoutRect RenderLayer::boundingBox(const RenderLayer* ancestorLayer, const LayoutSize& offsetFromRoot, OptionSet<CalculateLayerBoundsFlag> flags) const
{
    LayoutRect result = localBoundingBox(flags);
    if (renderer().view().frameView().hasFlippedBlockRenderers()) {
        if (renderer().isRenderBox())
            renderBox()->blockStartRelativeToPhysical(result);
        else
            renderer().containingBlock()->blockStartRelativeToPhysical(result);
    }

    PaginationInclusionMode inclusionMode = ExcludeCompositedPaginatedLayers;
    if (flags & UseFragmentBoxesIncludingCompositing)
        inclusionMode = IncludeCompositedPaginatedLayers;

    CheckedPtr<const RenderLayer> paginationLayer;
    if (flags.containsAny({ UseFragmentBoxesExcludingCompositing, UseFragmentBoxesIncludingCompositing }))
        paginationLayer = enclosingPaginationLayerInSubtree(ancestorLayer, inclusionMode);

    if (!paginationLayer) {
        result.move(offsetFromRoot);
        return result;
    }

    CheckedPtr<const RenderLayer> childLayer = this;
    while (paginationLayer) {
        // Split our box up into the actual fragment boxes that render in the columns/pages and unite those together to
        // get our true bounding box.
        result.move(childLayer->offsetFromAncestor(paginationLayer));

        auto& enclosingFragmentedFlow = downcast<RenderFragmentedFlow>(paginationLayer->renderer());
        result = enclosingFragmentedFlow.fragmentsBoundingBox(result);

        childLayer = paginationLayer;
        paginationLayer = protect(paginationLayer->parent())->enclosingPaginationLayerInSubtree(ancestorLayer, inclusionMode);
    }

    result.move(childLayer->offsetFromAncestor(ancestorLayer));
    return result;
}

bool RenderLayer::getOverlapBoundsIncludingChildrenAccountingForTransformAnimations(LayoutRect& bounds, OptionSet<CalculateLayerBoundsFlag> additionalFlags) const
{
    // The animation will override the display transform, so don't include it.
    auto boundsFlags = additionalFlags | (defaultCalculateLayerBoundsFlags() - IncludeSelfTransform);

    bounds = calculateLayerBounds(this, LayoutSize(), boundsFlags);
    if (m_backing)
        bounds.expand(toLayoutBoxExtent(m_backing->filterAnimationOutsets()));

    LayoutRect animatedBounds = bounds;
    if (auto styleable = Styleable::fromRenderer(renderer())) {
        if (styleable->computeAnimationExtent(animatedBounds)) {
            bounds = animatedBounds;
            return true;
        }
    }

    return false;
}

IntRect RenderLayer::absoluteBoundingBox() const
{
    CheckedPtr rootLayer = root();
    return snappedIntRect(boundingBox(rootLayer, offsetFromAncestor(rootLayer)));
}

FloatRect RenderLayer::absoluteBoundingBoxForPainting() const
{
    CheckedPtr rootLayer = root();
    return snapRectToDevicePixels(boundingBox(rootLayer, offsetFromAncestor(rootLayer)), renderer().documentState().deviceScaleFactor);
}

LayoutRect RenderLayer::overlapBounds() const
{
    if (overlapBoundsIncludeChildren() || (m_backing && !m_backing->filterAnimationOutsets().isZero()))
        return calculateLayerBounds(this, { }, { UseLocalClipRectExcludingCompositingIfPossible, IncludeFilterOutsets, UseFragmentBoxesExcludingCompositing });

    return localBoundingBox();
}

LayoutRect RenderLayer::calculateLayerBounds(const RenderLayer* ancestorLayer, const LayoutSize& offsetFromRoot, OptionSet<CalculateLayerBoundsFlag> flags) const
{
    if (!isSelfPaintingLayer())
        return LayoutRect();

    // FIXME: This could be improved to do a check like hasVisibleNonCompositingDescendantLayers() (bug 92580).
    if ((flags & ExcludeHiddenDescendants) && this != ancestorLayer && !hasVisibleContent() && !hasVisibleDescendant())
        return LayoutRect();

    if ((flags & ExcludeViewTransitionCapturedDescendants) && this != ancestorLayer && renderer().capturedInViewTransition() && !renderer().isDocumentElementRenderer())
        return LayoutRect();

    if (isRenderViewLayer()) {
        // The root layer is always just the size of the document.
        return protect(renderer().view())->unscaledDocumentRect();
    }

    auto localBoundingBoxFlags = flags | IncludeRootBackgroundPaintingArea;
    // When filters are composited, the compositor applies the filter effect, so the backing
    // layer should not be inflated by filter outsets; compute bounds excluding
    // filter outsets when possible.
    if (isComposited() && renderer().hasFilter() && !shouldPaintWithFilters())
        localBoundingBoxFlags.add(ExcludeFilterOutsetsFromSelfBounds);

    LayoutRect boundingBoxRect = localBoundingBox(localBoundingBoxFlags);
    if (renderer().view().frameView().hasFlippedBlockRenderers()) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer()))
            box->blockStartRelativeToPhysical(boundingBoxRect);
        else
            renderer().containingBlock()->blockStartRelativeToPhysical(boundingBoxRect);
    }

    LayoutRect unionBounds = boundingBoxRect;

    auto computeLocalClipBounds = [this, flags] -> LayoutRect {
        auto infiniteRect = LayoutRect::infiniteRect();
        if (!flags.containsAny({ UseLocalClipRectIfPossible, UseLocalClipRectExcludingCompositingIfPossible }))
            return infiniteRect;

        // FIXME: border-radius not accounted for.
        CheckedPtr<const RenderLayer> clippingRootLayer = flags & UseLocalClipRectExcludingCompositingIfPossible ? this : clippingRootForPainting();
        LayoutSize offsetFromRoot = offsetFromAncestor(clippingRootLayer.get());
        LayoutRect clipRect = clipRectRelativeToAncestor(clippingRootLayer.get(), offsetFromRoot, infiniteRect);
        if (clipRect.isInfinite())
            return infiniteRect;

        auto renderableInfiniteRect = LayoutRect::renderableInfiniteRect();
        bool isUnboundedInX = clipRect.width() > renderableInfiniteRect.width();
        bool isUnboundedInY = clipRect.height() > renderableInfiniteRect.height();
        if (isUnboundedInX || isUnboundedInY) {
            // An ancestor clipped only one axis, leaving the other one unbounded. The caller falls back to
            // the descendant union and clamps the layer's own box in the clipped axis. The clipRect.isInfinite() check doesn't
            // work here because it checks both axes. Checking either width or height matches
            // LayoutRect::infiniteRect doesn't work either because clipRectRelativeToAncestor() returns
            // a rectangle that has been moved and intersected, so it's close to infinite but not exactly
            // infinite. Comparing to LayoutRect::renderableInfiniteRect() we make sure that we don't return
            // a rectangle that can't be handled as layer bounds.
            clipRect.move(-offsetFromRoot);
            if (isUnboundedInX)
                clipRect.expandToInfiniteX();
            if (isUnboundedInY)
                clipRect.expandToInfiniteY();
            return clipRect;
        }

        if (renderer().hasClip()) {
            if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer())) {
                // CSS clip may be larger than our border box.
                LayoutRect cssClipRect = box->clipRect({ });
                if (!cssClipRect.isEmpty() && (clipRect.width() < cssClipRect.width() || clipRect.height() < cssClipRect.height()))
                    return infiniteRect;
            }
        }

        clipRect.move(-offsetFromRoot);
        return clipRect;
    };

    auto localClipRect = computeLocalClipBounds();
    if (!localClipRect.isInfinite()) {
        auto infiniteRect = LayoutRect::infiniteRect();
        if (localClipRect.width() != infiniteRect.width() && localClipRect.height() != infiniteRect.height()) {
            if ((flags & IncludeSelfTransform) && paintsWithTransform(PaintBehavior::Normal))
                localClipRect = transform()->mapRect(localClipRect);

            localClipRect.move(offsetFromAncestor(ancestorLayer));
            return localClipRect;
        }

        if (flags.contains(ClampToSingleAxisClip) && !paintsWithTransform(PaintBehavior::Normal))
            unionBounds.intersect(localClipRect);
    }

    // FIXME: should probably just pass 'flags' down to descendants.
    auto descendantFlags = (flags & PreserveAncestorFlags) ? flags : defaultCalculateLayerBoundsFlags() | (flags & ExcludeHiddenDescendants) | (flags & IncludeCompositedDescendants);
    if (flags & IncludeDescendantTransforms)
        descendantFlags.add(IncludeSelfTransform);

    const_cast<RenderLayer*>(this)->updateLayerListsIfNeeded();

    if (CheckedPtr reflection = reflectionLayer()) {
        if (!reflection->isComposited()) {
            LayoutRect childUnionBounds = reflection->calculateLayerBounds(this, reflection->offsetFromAncestor(this), descendantFlags);
            unionBounds.unite(childUnionBounds);
        }
    }
    
    ASSERT(isStackingContext() || !positiveZOrderLayers().size());

#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    LayerListMutationDetector mutationChecker(const_cast<RenderLayer&>(*this));
#endif

    auto computeLayersUnion = [this, &unionBounds, flags, descendantFlags] (const RenderLayer& childLayer) {
        if (!(flags & IncludeCompositedDescendants) && (childLayer.isComposited() || childLayer.paintsIntoProvidedBacking()))
            return;
        LayoutRect childBounds = childLayer.calculateLayerBounds(this, childLayer.offsetFromAncestor(this), descendantFlags);
        // Ignore child layer (and behave as if we had overflow: hidden) when it is positioned off the parent layer so much
        // that we hit the max LayoutUnit value.
        unionBounds.checkedUnite(childBounds);
    };

    // Walk snapshots; see snapshotLayerList().
    for (auto& weakChildLayer : snapshotLayerList(negativeZOrderLayers())) {
        if (CheckedPtr childLayer = weakChildLayer.get())
            computeLayersUnion(*childLayer);
    }

    for (auto& weakChildLayer : snapshotLayerList(positiveZOrderLayers())) {
        if (CheckedPtr childLayer = weakChildLayer.get())
            computeLayersUnion(*childLayer);
    }

    for (auto& weakChildLayer : snapshotLayerList(normalFlowLayers())) {
        if (CheckedPtr childLayer = weakChildLayer.get())
            computeLayersUnion(*childLayer);
    }

    if (flags.contains(IncludeFilterOutsets) || (flags.contains(IncludePaintedFilterOutsets) && shouldPaintWithFilters(flags & IncludeCompositedDescendants ? PaintBehavior::FlattenCompositingLayers : OptionSet<PaintBehavior>()))) {
        auto outsets = filterOutsets();
        if (flags.contains(IncludeFilterOutsets) && m_backing)
            outsets = max(outsets, m_backing->filterAnimationOutsets());
        unionBounds.expand(toLayoutBoxExtent(outsets));
    }

    if ((flags & IncludeSelfTransform) && paintsWithTransform(PaintBehavior::Normal)) {
        TransformationMatrix* affineTrans = transform();
        boundingBoxRect = affineTrans->mapRect(boundingBoxRect);
        unionBounds = affineTrans->mapRect(unionBounds);
    }
    unionBounds.move(offsetFromRoot);
    return unionBounds;
}

void RenderLayer::clearClipRectsIncludingDescendants(ClipRectsType typeToClear)
{
    // FIXME: it's not clear how this layer not having clip rects guarantees that no descendants have any.
    if (!m_clipRectsCache)
        return;

    clearClipRects(typeToClear);
    
    for (CheckedPtr child = firstChild(); child; child = child->nextSibling())
        child->clearClipRectsIncludingDescendants(typeToClear);
}

void RenderLayer::clearClipRects(ClipRectsType typeToClear)
{
    if (typeToClear == AllClipRectTypes)
        m_clipRectsCache = nullptr;
    else if (m_clipRectsCache) {
        ASSERT(typeToClear < NumCachedClipRectsTypes);
        m_clipRectsCache->setClipRects(typeToClear, RespectOverflowClip, nullptr);
        m_clipRectsCache->setClipRects(typeToClear, IgnoreOverflowClip, nullptr);
    }
}

RenderLayerBacking* RenderLayer::ensureBacking()
{
    if (!m_backing) {
        m_backing = makeUnique<RenderLayerBacking>(*this);
        compositor().layerBecameComposited(*this);

        updateFilterPaintingStrategy();
    }
    return m_backing.get();
}

void RenderLayer::clearBacking(OptionSet<UpdateBackingSharingFlags> flags, bool layerBeingDestroyed)
{
    if (!m_backing)
        return;

    if (!renderer().renderTreeBeingDestroyed())
        protect(compositor())->layerBecameNonComposited(*this);
    
    m_backing->willBeDestroyed(flags);
    m_backing = nullptr;

    if (!layerBeingDestroyed)
        updateFilterPaintingStrategy();
}

bool RenderLayer::hasCompositedMask() const
{
    return m_backing && m_backing->hasMaskLayer();
}

bool RenderLayer::paintsWithTransform(OptionSet<PaintBehavior> paintBehavior) const
{
    bool paintsToWindow = !isComposited() || backing()->paintsIntoWindow();
    bool hasTransform = transform();
#if ENABLE(SPATIAL_PORTAL)
    hasTransform = hasTransform || isHostedInSpatialPortalScene();
#endif
    return hasTransform && ((paintBehavior & PaintBehavior::FlattenCompositingLayers) || paintsToWindow);
}

bool RenderLayer::shouldPaintMask(OptionSet<PaintBehavior> paintBehavior, OptionSet<PaintLayerFlag> paintFlags) const
{
    if (!renderer().hasMask())
        return false;

    bool paintsToWindow = !isComposited() || backing()->paintsIntoWindow();
    if (paintsToWindow || (paintBehavior & PaintBehavior::FlattenCompositingLayers))
        return true;

    return paintFlags.contains(PaintLayerFlag::PaintingCompositingMaskPhase);
}

bool RenderLayer::shouldApplyClipPath(OptionSet<PaintBehavior> paintBehavior, OptionSet<PaintLayerFlag> paintFlags) const
{
    if (!renderer().hasClipPath())
        return false;

    bool paintsToWindow = !isComposited() || backing()->paintsIntoWindow();
    if (paintsToWindow || (paintBehavior & PaintBehavior::FlattenCompositingLayers))
        return true;

    return paintFlags.containsAny({ PaintLayerFlag::PaintingCompositingClipPathPhase, PaintLayerFlag::CollectingEventRegion });
}

bool RenderLayer::backgroundIsKnownToBeOpaqueInRect(const LayoutRect& localRect) const
{
    if (!isSelfPaintingLayer() && !hasSelfPaintingLayerDescendant())
        return false;

    if (paintsWithTransparency(PaintBehavior::Normal))
        return false;

    if (renderer().isDocumentElementRenderer()) {
        // Normally the document element doens't have a layer.  If it does have a layer, its background propagates to the RenderView
        // so this layer doesn't draw it.
        return false;
    }

    // We can't use hasVisibleContent(), because that will be true if our renderer is hidden, but some child
    // is visible and that child doesn't cover the entire rect.
    if (renderer().usedStyle().visibility() != UsedVisibility::Visible)
        return false;

    if (shouldPaintWithFilters() && renderer().style().filter().hasFilterThatAffectsOpacity())
        return false;

    // FIXME: Handle simple transforms.
    if (paintsWithTransform(PaintBehavior::Normal))
        return false;

    // FIXME: Remove this check.
    // This function should not be called when layer-lists are dirty.
    // It is somehow getting triggered during style update.
    if (zOrderListsDirty() || normalFlowListDirty())
        return false;

    // Table painting is special; a table paints its sections.
    if (renderer().isTablePart())
        return false;

    // A fieldset with a legend will have an irregular shape, so can't be treated as opaque.
    if (renderer().isFieldset())
        return false;

    // FIXME: We currently only check the immediate renderer, which will miss many cases.
    if (CheckedPtr renderer = renderBox(); renderer && renderer->backgroundIsKnownToBeOpaqueInRect(localRect))
        return true;
    
    // We can't consult child layers if we clip, since they might cover
    // parts of the rect that are clipped out.
    if (renderer().hasNonVisibleOverflow() || renderer().hasClipPath() || renderer().hasMask())
        return false;
    
    return listBackgroundIsKnownToBeOpaqueInRect(positiveZOrderLayers(), localRect)
        || listBackgroundIsKnownToBeOpaqueInRect(negativeZOrderLayers(), localRect)
        || listBackgroundIsKnownToBeOpaqueInRect(normalFlowLayers(), localRect);
}

bool RenderLayer::listBackgroundIsKnownToBeOpaqueInRect(const LayerList& list, const LayoutRect& localRect) const
{
    if (list.begin() == list.end())
        return false;

    for (auto iter = list.rbegin(); iter != list.rend(); ++iter) {
        CheckedPtr<const RenderLayer> childLayer = *iter;
        if (childLayer->isComposited())
            continue;

        if (!childLayer->canUseOffsetFromAncestor())
            continue;

        LayoutRect childLocalRect(localRect);
        childLocalRect.move(-childLayer->offsetFromAncestor(this));

        if (childLayer->backgroundIsKnownToBeOpaqueInRect(childLocalRect))
            return true;
    }
    return false;
}

void RenderLayer::repaintIncludingDescendants()
{
    renderer().repaint();
    for (CheckedPtr current = firstChild(); current; current = current->nextSibling())
        current->repaintIncludingDescendants();
}

bool RenderLayer::canUseOffsetFromAncestor(const RenderLayer& ancestor) const
{
    for (auto* layer = this; layer && layer != &ancestor; layer = layer->parent()) {
        if (!layer->canUseOffsetFromAncestor())
            return false;
    }
    return true;
}

void RenderLayer::setBackingNeedsRepaint(GraphicsLayer::ShouldClipToLayer shouldClip)
{
    ASSERT(isComposited());
    if (backing()->paintsIntoWindow()) {
        // If we're trying to repaint the placeholder document layer, propagate the
        // repaint to the native view system.
        protect(renderer().view())->repaintViewRectangle(absoluteBoundingBox());
    } else
        backing()->setContentsNeedDisplay(shouldClip);
}

void RenderLayer::setBackingNeedsRepaintInRect(const LayoutRect& r, GraphicsLayerShouldClipToLayer shouldClip)
{
    // https://bugs.webkit.org/show_bug.cgi?id=61159 describes an unreproducible crash here,
    // so assert but check that the layer is composited.
    ASSERT(isComposited());
    if (!isComposited() || backing()->paintsIntoWindow()) {
        // If we're trying to repaint the placeholder document layer, propagate the
        // repaint to the native view system.
        LayoutRect absRect(r);
        absRect.move(offsetFromAncestor(protect(root())));

        protect(renderer().view())->repaintViewRectangle(absRect);
    } else
        backing()->setContentsNeedDisplayInRect(r, shouldClip);
}

// Since we're only painting non-composited layers, we know that they all share the same repaintContainer.
void RenderLayer::repaintIncludingNonCompositingDescendants(const RenderLayerModelObject* repaintContainer)
{
    auto clippedOverflowRect = m_repaintRectsValid ? m_repaintRects.clippedOverflowRect : renderer().clippedOverflowRectForRepaint(repaintContainer);
    renderer().repaintUsingContainer(repaintContainer, clippedOverflowRect);

    for (CheckedPtr curr = firstChild(); curr; curr = curr->nextSibling()) {
        if (!curr->isComposited())
            curr->repaintIncludingNonCompositingDescendants(repaintContainer);
    }
}

bool RenderLayer::shouldBeSelfPaintingLayer() const
{
    if (!isNormalFlowOnly())
        return true;

    return hasOverlayScrollbars()
        || hasCompositedScrollableOverflow()
        || renderer().isRenderTableRow()
        || renderer().isRenderHTMLCanvas()
        || renderer().isRenderVideo()
        || renderer().isRenderEmbeddedObject()
        || renderer().isRenderIFrame()
        || renderer().isRenderSVGRoot()
#if ENABLE(SPATIAL_SCENE_SELECTION)
        || renderer().style().prefersSpatialSceneLayer()
#endif
        || renderer().isRenderFragmentedFlow()
        || isScreenCaptureProtectionLayer();
}

bool RenderLayer::isScreenCaptureProtectionLayer() const
{
    CheckedPtr innerBlock = dynamicDowncast<RenderTextControlInnerBlock>(renderer());
    return innerBlock && innerBlock->requiresLayerForScreenCaptureProtection();
}

void RenderLayer::updateSelfPaintingLayer()
{
    bool isSelfPaintingLayer = shouldBeSelfPaintingLayer();
    if (m_isSelfPaintingLayer == isSelfPaintingLayer)
        return;

    m_isSelfPaintingLayer = isSelfPaintingLayer;
    setNeedsPositionUpdate();

    if (!parent())
        return;

    // We are part of what a hidden ancestor paints now.
    parent()->dirtyVisibleContentStatusIncludingAncestors();

    if (isSelfPaintingLayer)
        protect(parent())->setAncestorChainHasSelfPaintingLayerDescendant();
    else {
        parent()->dirtyAncestorChainHasSelfPaintingLayerDescendantStatus();
        clearRepaintRects();
    }
}

static bool hasVisibleBoxDecorationsOrBackground(const RenderElement& renderer)
{
    return renderer.hasVisibleBoxDecorations() || renderer.style().hasOutline();
}

#if HAVE(SUPPORT_HDR_DISPLAY)
static bool rendererHasHDRContent(const RenderElement& renderer)
{
    CheckedRef style = renderer.style();

    if (CheckedPtr imageRenderer = dynamicDowncast<RenderImage>(renderer)) {
        if (RefPtr image = imageRenderer->styleImage(); image && image->hasHDRContent())
            return true;
    } else if (CheckedPtr imageRenderer = dynamicDowncast<LegacyRenderSVGImage>(renderer)) {
        if (RefPtr image = imageRenderer->styleImage(); image && image->hasHDRContent())
            return true;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    } else if (CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer)) {
        if (RefPtr renderingContext = canvasRenderer->canvasElement().renderingContext()) {
            if (renderingContext->isHDR())
                return true;
        }
#endif
    }

    auto styleHasHDRContent = [](const Style::ComputedStyle& style) {
        if (auto& backgroundLayers = style.backgroundLayers(); Style::hasImageInAnyLayer(backgroundLayers) && Style::hasHDRContent(backgroundLayers)) {
            return true;
        }

        if (RefPtr image = style.borderImageSource().tryStyleImage(); image && image->hasHDRContent())
            return true;

        if (RefPtr image = style.listStyleImage().tryStyleImage(); image && image->hasHDRContent())
            return true;

        return false;
    };

    return styleHasHDRContent(style);
}
#endif

static void determineNonLayerDescendantsPaintedContent(const RenderElement& renderer, unsigned& renderersTraversed, RenderLayer::PaintedContentRequest& request)
{
    // Constrain the depth and breadth of the search for performance.
    static constexpr unsigned maxRendererTraversalCount = 200;

    for (const auto& child : childrenOfType<RenderObject>(renderer)) {
        if (++renderersTraversed > maxRendererTraversalCount) {
            if (!request.isPaintedContentSatisfied())
                request.makePaintedContentUndetermined();
            if (request.isSatisfied())
                return;
        }

        if (CheckedPtr renderText = dynamicDowncast<RenderText>(child)) {
            if (!renderText->hasRenderedText())
                continue;

            if (renderer.style().usedUserSelect() != UserSelect::None)
                request.setHasPaintedContent();

            if (!renderText->text().containsOnly<isASCIIWhitespace>())
                request.setHasPaintedContent();

            if (request.isSatisfied())
                return;
        }
        
        CheckedPtr childRenderElement = dynamicDowncast<RenderElement>(child);
        if (!childRenderElement)
            continue;

        if (auto* modelObject = dynamicDowncast<RenderLayerModelObject>(*childRenderElement); modelObject && modelObject->hasSelfPaintingLayer())
            continue;

        if (hasVisibleBoxDecorationsOrBackground(*childRenderElement)) {
            request.setHasPaintedContent();
            if (request.isSatisfied())
                return;
        }
        
        if (is<RenderReplaced>(*childRenderElement)) {
            request.setHasPaintedContent();

            if (request.isSatisfied())
                return;
        }

#if HAVE(SUPPORT_HDR_DISPLAY)
        if (!request.isHDRContentSatisfied() && rendererHasHDRContent(*childRenderElement)) {
            request.setHasHDRContent();

            if (request.isSatisfied())
                return;
        }
#endif

        determineNonLayerDescendantsPaintedContent(*childRenderElement, renderersTraversed, request);
        if (request.isSatisfied())
            return;
    }
}

void RenderLayer::determineNonLayerDescendantsPaintedContent(PaintedContentRequest& request) const
{
    unsigned renderersTraversed = 0;
    WebCore::determineNonLayerDescendantsPaintedContent(renderer(), renderersTraversed, request);
}

#if HAVE(SUPPORT_HDR_DISPLAY)
bool RenderLayer::rendererHasHDRContent() const
{
    if (RefPtr imageDocument = dynamicDowncast<ImageDocument>(renderer().document()))
        return imageDocument->drawsHDRContent();
    return WebCore::rendererHasHDRContent(renderer());
}
#endif

bool RenderLayer::hasVisibleBoxDecorationsOrBackground() const
{
    return WebCore::hasVisibleBoxDecorationsOrBackground(renderer());
}

bool RenderLayer::hasVisibleBoxDecorations() const
{
    if (!hasVisibleContent())
        return false;

    return hasVisibleBoxDecorationsOrBackground() || (m_scrollableArea && m_scrollableArea->hasOverflowControls());
}

bool RenderLayer::isVisibilityHiddenOrOpacityZero() const
{
    return !hasVisibleContent() || renderer().style().opacity().isTransparent();
}

bool RenderLayer::isSubtreeVisibilityHiddenOrOpacityZero() const
{
    return (!hasVisibleContent() && !hasVisibleDescendant()) || renderer().style().opacity().isTransparent();
}

bool RenderLayer::isVisuallyNonEmpty(PaintedContentRequest* request) const
{
    ASSERT(!m_visibleContentStatusDirty);

    if (!hasVisibleContent() || renderer().style().opacity().isTransparent())
        return false;

    if (renderer().isRenderReplaced() || (m_scrollableArea && m_scrollableArea->hasOverflowControls())) {
        if (!request)
            return true;

        request->setHasPaintedContent();
        if (request->isSatisfied())
            return true;
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (request && !request->isHDRContentSatisfied() && WebCore::rendererHasHDRContent(renderer())) {
        request->setHasHDRContent();

        if (request->isSatisfied())
            return true;
    }
#endif

    if (hasVisibleBoxDecorationsOrBackground()) {
        if (!request)
            return true;

        request->setHasPaintedContent();
        if (request->isSatisfied())
            return true;
    }

    PaintedContentRequest localRequest;
    if (!request)
        request = &localRequest;

    determineNonLayerDescendantsPaintedContent(*request);
    return request->probablyHasPaintedContent();
}

void RenderLayer::styleChanged(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    setIsNormalFlowOnly(shouldBeNormalFlowOnly());
    setCanBeBackdropRoot(computeCanBeBackdropRoot());

    // Make every SVG layer a stacking context, so a composited child ("anchor") stays in this layer's
    // own paint-order lists rather than escaping to an ancestor's, which the paint-order segmentation
    // relies on. Done here at style time, where mutating the z-order lists is allowed.
    if (m_svgData)
        setIsOpportunisticStackingContext(true);

    setIsCSSStackingContext(shouldBeCSSStackingContext());
    updateEstablishesBlendingIsolationGroup();

    updateLayerScrollableArea();

    // FIXME: RenderLayer already handles visibility changes through our visibility dirty bits. This logic could
    // likely be folded along with the rest.
    if (oldStyle) {
        CheckedRef newStyle = renderer().style();
        bool visibilityChanged = (oldStyle->visibility() != newStyle->visibility() || oldStyle->isForceHidden() != newStyle->isForceHidden());
        if (oldStyle->usedZIndex() != newStyle->usedZIndex() || oldStyle->usedContentVisibility() != newStyle->usedContentVisibility() || visibilityChanged) {
            dirtyStackingContextZOrderLists();
            if (isStackingContext())
                dirtyZOrderLists();
            // Also dirty the parent layer's SVG children list since z-index affects sort order.
            if (CheckedPtr parentLayer = parent(); parentLayer && parentLayer->m_svgData)
                parentLayer->dirtyChildrenInDOMOrderForSVG();
        }

        if (!oldStyle->viewTransitionName().isNone() != renderer().hasViewTransitionName())
            updateAlwaysIncludedInZOrderLists();

        // Visibility and scrollability are input to canUseCompositedScrolling().
        if (CheckedPtr scrollableArea = m_scrollableArea) {
            if (oldStyle->writingMode() != renderer().style().writingMode())
                scrollableArea->invalidateScrollCornerRect({ });
            if (visibilityChanged || oldStyle->isOverflowVisible() != renderer().style().isOverflowVisible())
                scrollableArea->computeHasCompositedScrollableOverflow(diff <= Style::DifferenceResult::RepaintLayer ? LayoutUpToDate::Yes : LayoutUpToDate::No);
        }

        if (oldStyle->isOverflowVisible() != renderer().style().isOverflowVisible())
            setSelfAndDescendantsNeedPositionUpdate();

        if (renderer().canContainFixedPositionObjects(oldStyle) != renderer().canContainFixedPositionObjects())
            setSelfAndDescendantsNeedPositionUpdate();

        if (oldStyle->opacity().isTransparent() != renderer().style().opacity().isTransparent())
            setNeedsPositionUpdate();

        if ((oldStyle->usedTransformStyle3D() == TransformStyle3D::Preserve3D) != preserves3D()) {
            dirty3DTransformedDescendantStatus();
            setNeedsPostLayoutCompositingUpdateOnAncestors();
        }
    }

    if (CheckedPtr scrollableArea = m_scrollableArea) {
        scrollableArea->createOrDestroyMarquee();
        scrollableArea->updateScrollbarsAfterStyleChange(oldStyle);
    }
    // Overlay scrollbars can make this layer self-painting so we need
    // to recompute the bit once scrollbars have been updated.
    updateSelfPaintingLayer();

    if (!hasReflection() && m_reflection)
        removeReflection();
    else if (hasReflection()) {
        if (!m_reflection)
            createReflection();
        else
            protect(m_reflection)->setStyle(createReflectionStyle());
    }
    
    // FIXME: Need to detect a swap from custom to native scrollbars (and vice versa).
    if (CheckedPtr scrollableArea = m_scrollableArea)
        scrollableArea->updateAllScrollbarRelatedStyle();

    updateDescendantDependentFlags();
    updateBlendMode();
    updateFiltersAfterStyleChange(diff, oldStyle);
    clearClipRects();

    protect(compositor())->layerStyleChanged(diff, *this, oldStyle);

    updateTransform();
    updateFilterPaintingStrategy();

    if (oldStyle && oldStyle->hasViewportConstrainedPosition() != isViewportConstrained())
        dirtyAncestorChainHasViewportConstrainedDescendantStatus();
}

RenderLayer* RenderLayer::reflectionLayer() const
{
    return m_reflection ? m_reflection->layer() : nullptr;
}

bool RenderLayer::isReflectionLayer(const RenderLayer& layer) const
{
    return m_reflection && &layer == m_reflection->layer();
}

void RenderLayer::createReflection()
{
    ASSERT(!m_reflection);
    m_reflection = createRenderer<RenderReplica>(protect(renderer().document()), createReflectionStyle());
    // FIXME: A renderer should be a child of its parent!
    m_reflection->setParent(&renderer()); // We create a 1-way connection.
    protect(m_reflection)->initializeStyle();
}

void RenderLayer::removeReflection()
{
    if (!m_reflection->renderTreeBeingDestroyed()) {
        if (CheckedPtr layer = m_reflection->layer())
            removeChild(*layer);
    }

    m_reflection->setParent(nullptr);
    m_reflection = nullptr;
}

UniqueRef<Style::ComputedStyle> RenderLayer::createReflectionStyle()
{
    auto newStyle = Style::ComputedStyle::create();
    newStyle->inheritFrom(protect(renderer().style()));
    
    auto reflection = renderer().style().boxReflect().tryReflection();

    switch (reflection->direction) {
    case ReflectionDirection::Below:
        newStyle->setTransform({
            { Style::TranslateTransformFunction::create(0_css_px, 100_css_percentage, Style::TransformFunctionType::Translate) },
            { Style::TranslateTransformFunction::create(0_css_px, reflection->offset, Style::TransformFunctionType::Translate) },
            { Style::ScaleTransformFunction::create(1_css_number, -1_css_number, Style::TransformFunctionType::Scale) },
        });
        break;
    case ReflectionDirection::Above:
        newStyle->setTransform({
            { Style::ScaleTransformFunction::create(1_css_number, -1_css_number, Style::TransformFunctionType::Scale) },
            { Style::TranslateTransformFunction::create(0_css_px, 100_css_percentage, Style::TransformFunctionType::Translate) },
            { Style::TranslateTransformFunction::create(0_css_px, reflection->offset, Style::TransformFunctionType::Translate) },
        });
        break;
    case ReflectionDirection::Right:
        newStyle->setTransform({
            { Style::TranslateTransformFunction::create(100_css_percentage, 0_css_px, Style::TransformFunctionType::Translate) },
            { Style::TranslateTransformFunction::create(reflection->offset, 0_css_px, Style::TransformFunctionType::Translate) },
            { Style::ScaleTransformFunction::create(-1_css_number, 1_css_number, Style::TransformFunctionType::Scale) },
        });
        break;
    case ReflectionDirection::Left:
        newStyle->setTransform({
            { Style::ScaleTransformFunction::create(-1_css_number, 1_css_number, Style::TransformFunctionType::Scale) },
            { Style::TranslateTransformFunction::create(100_css_percentage, 0_css_px, Style::TransformFunctionType::Translate) },
            { Style::TranslateTransformFunction::create(reflection->offset, 0_css_px, Style::TransformFunctionType::Translate) },
        });
        break;
    }

    // Map in our mask.
    newStyle->setMaskBorder(Style::MaskBorder { reflection->mask });

    // Style has transform and mask, so needs to be stacking context.
    newStyle->setUsedZIndex(0);

    return newStyle;
}

RenderLayerFilters& RenderLayer::ensureLayerFilters()
{
    if (m_filters)
        return *m_filters;
    
    m_filters = RenderLayerFilters::create(*this);
    return *m_filters;
}

void RenderLayer::clearLayerFilters()
{
    if (RefPtr filters = std::exchange(m_filters, nullptr))
        filters->detachFromLayer();
}

RenderLayerScrollableArea* RenderLayer::ensureLayerScrollableArea()
{
    bool hadScrollableArea = scrollableArea();
    
    if (!m_scrollableArea)
        m_scrollableArea = makeUnique<RenderLayerScrollableArea>(*this);

    if (!hadScrollableArea) {
        if (renderer().settings().asyncOverflowScrollingEnabled())
            setNeedsCompositingConfigurationUpdate();

        protect(m_scrollableArea)->restoreScrollPosition();
    }

    return m_scrollableArea.get();
}

void RenderLayer::clearLayerScrollableArea()
{
    if (m_scrollableArea) {
        protect(m_scrollableArea)->clear();
        m_scrollableArea = nullptr;
    }
}

void RenderLayer::updateFiltersAfterStyleChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    // Unregister while the old filters are still attached to this layer.
    if (m_filters)
        protect(m_filters)->removeReferenceFilterClients();

    bool filterValueChanged = oldStyle && oldStyle->filter() != renderer().style().filter();

    if (filterValueChanged && requiresFullLayerImageForFilters(oldStyle->filter()) != requiresFullLayerImageForFilters())
        updateRepaintRectsIncludingDescendants(RepaintRectsUpdate::Discard);

    auto filterChanged = [&] {
        if (!m_filters)
            return false;
        if (diff < Style::DifferenceResult::RepaintLayer)
            return false;
        if (filterValueChanged)
            return true;
        if (!oldStyle)
            return false;
        auto currentColorChanged = oldStyle->color() != renderer().style().color();
        if (currentColorChanged && oldStyle->filter().hasFilterThatRequiresRepaintForCurrentColorChange())
            return true;
        return false;
    };
    if (filterChanged())
        clearLayerFilters();

    if (renderer().style().filter().hasReferenceFilter() || renderer().style().backdropFilter().hasReferenceFilter()) {
        auto& filters = ensureLayerFilters();
        filters.addReferenceFilterClients(renderer().style().filter());
        filters.addReferenceFilterClients(renderer().style().backdropFilter());
    } else if (!shouldPaintWithFilters())
        clearLayerFilters();
}

void RenderLayer::updateLayerScrollableArea()
{
    bool hasScrollableArea = scrollableArea();
    bool needsScrollableArea = [&] {
        auto* box = dynamicDowncast<RenderBox>(renderer());
        return box && box->requiresLayerWithScrollableArea();
    }();

    if (needsScrollableArea == hasScrollableArea)
        return;

    if (needsScrollableArea)
        ensureLayerScrollableArea();
    else {
        clearLayerScrollableArea();
        if (renderer().settings().asyncOverflowScrollingEnabled())
            setNeedsCompositingConfigurationUpdate();
    }

    InspectorInstrumentation::didAddOrRemoveScrollbars(m_renderer);
}

void RenderLayer::updateFilterPaintingStrategy()
{
    // RenderLayerFilters is only used to render the filters in software mode,
    // so we always need to run updateFilterPaintingStrategy() after the composited
    // mode might have changed for this layer.
    if (!shouldPaintWithFilters()) {
        // Don't delete the whole filter info here, because we might use it
        // for loading SVG reference filter files.
        if (m_filters)
            protect(m_filters)->clearFilter();

        // Early-return only if we *don't* have reference filters.
        // For reference filters, we still want the FilterEffect graph built
        // for us, even if we're composited.
        if (!renderer().style().filter().hasReferenceFilter())
            return;
    }

    ensureLayerFilters();
}

IntOutsets RenderLayer::filterOutsets() const
{
    if (!renderer().hasFilter())
        return { };

    if (renderer().isSVGLayerAwareRenderer() && renderer().svgFilterResourceFromStyle())
        return { };

    if (m_filters)
        return m_filters->calculateOutsets(renderer(), localBoundingBox());

    return renderer().computeFilterOutsets();
}

void RenderLayer::clearFilters()
{
    if (m_filters)
        protect(m_filters)->clearFilter();
}

NODELETE static RenderLayer* parentLayerCrossFrame(const RenderLayer& layer)
{
    if (auto* parent = layer.parent())
        return parent;

    return layer.enclosingFrameRenderLayer();
}

bool RenderLayer::isTransparentRespectingParentFrames() const
{
    static const double minimumVisibleOpacity = 0.01;

    float accumulatedOpacity = 1;
    for (auto* layer = this; layer; layer = parentLayerCrossFrame(*layer)) {
        accumulatedOpacity *= Style::evaluate<float>(layer->renderer().style().opacity());
        if (accumulatedOpacity < minimumVisibleOpacity)
            return true;
    }

    return false;
}

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
bool RenderLayer::allowsDynamicContentScaling() const
{
    if (is<RenderHTMLCanvas>(renderer()))
        return false;

    if (isBitmapOnly())
        return false;

    return true;
}
#endif

bool RenderLayer::isBitmapOnly() const
{
    if (hasVisibleBoxDecorationsOrBackground())
        return false;

    if (is<RenderHTMLCanvas>(renderer()))
        return true;

    if (CheckedPtr imageRenderer = dynamicDowncast<RenderImage>(renderer())) {
        if (RefPtr cachedImage = imageRenderer->cachedImage()) {
            if (!cachedImage->hasImage())
                return false;
            return is<BitmapImage>(cachedImage->image());
        }
        return false;
    }

    return false;
}

void RenderLayer::simulateFrequentPaint()
{
    m_paintFrequencyTracker.track(page().lastRenderingUpdateTimestamp());
}

void RenderLayer::purgeFrontBufferForTesting()
{
    if (backing())
        backing()->purgeFrontBufferForTesting();
}

void RenderLayer::purgeBackBufferForTesting()
{
    if (backing())
        backing()->purgeBackBufferForTesting();
}

void RenderLayer::markFrontBufferVolatileForTesting()
{
    if (backing())
        backing()->markFrontBufferVolatileForTesting();
}

RenderLayerScrollableArea* RenderLayer::scrollableArea() const
{
    return m_scrollableArea.get();
}

#if ENABLE(ASYNC_SCROLLING) && !LOG_DISABLED
static TextStream& operator<<(TextStream& ts, RenderLayer::EventRegionInvalidationReason reason)
{
    switch (reason) {
    case RenderLayer::EventRegionInvalidationReason::Paint: ts << "Paint"_s; break;
    case RenderLayer::EventRegionInvalidationReason::SettingDidChange: ts << "SettingDidChange"_s; break;
    case RenderLayer::EventRegionInvalidationReason::Style: ts << "Style"_s; break;
    case RenderLayer::EventRegionInvalidationReason::NonCompositedFrame: ts << "NonCompositedFrame"_s; break;
    }
    return ts;
}
#endif // !LOG_DISABLED

void RenderLayer::setAncestorsHaveDescendantNeedingEventRegionUpdate()
{
    for (auto* layer = parent(); layer; layer = layer->parent()) {
        if (layer->m_hasDescendantNeedingEventRegionUpdate)
            break;

        layer->m_hasDescendantNeedingEventRegionUpdate = true;
    }
}

bool RenderLayer::invalidateEventRegion(EventRegionInvalidationReason reason)
{
#if ENABLE(ASYNC_SCROLLING)
    CheckedPtr compositingLayer = enclosingCompositingLayerForRepaint().layer;

    auto shouldInvalidate = [&] {
        if (!compositingLayer)
            return false;

        if (reason == EventRegionInvalidationReason::NonCompositedFrame)
            return true;

        return compositingLayer->backing()->maintainsEventRegion();
    };

    if (!shouldInvalidate())
        return false;

    LOG_WITH_STREAM(EventRegions, stream << this << " invalidateEventRegion for reason " << reason << " invalidating in compositing layer " << compositingLayer);

    compositingLayer->backing()->setNeedsEventRegionUpdate();
    compositingLayer->setAncestorsHaveDescendantNeedingEventRegionUpdate();

    if (reason == EventRegionInvalidationReason::NonCompositedFrame) {
        CheckedRef view = renderer().view();
        LOG_WITH_STREAM(EventRegions, stream << " calling setNeedsEventRegionUpdateForNonCompositedFrame on " << view.get());
        view->setNeedsEventRegionUpdateForNonCompositedFrame();
        auto visibleDebugOverlayRegions = OptionSet<DebugOverlayRegions>::fromRaw(renderer().settings().visibleDebugOverlayRegions());
        if (visibleDebugOverlayRegions.containsAny({ DebugOverlayRegions::TouchActionRegion, DebugOverlayRegions::EditableElementRegion, DebugOverlayRegions::WheelEventHandlerRegion }))
            view->setNeedsRepaintHackAfterCompositingLayerUpdateForDebugOverlaysOnly();
        protect(view->compositor())->scheduleCompositingLayerUpdate();
    }
    return true;
#else
    UNUSED_PARAM(reason);
    return false;
#endif
}

TextStream& operator<<(WTF::TextStream& ts, ClipRectsType clipRectsType)
{
    switch (clipRectsType) {
    case PaintingClipRects: ts << "painting"_s; break;
    case RootRelativeClipRects: ts << "root-relative"_s; break;
    case AbsoluteClipRects: ts << "absolute"_s; break;
    case AllClipRectTypes: ts << "all"_s; break;
    case NumCachedClipRectsTypes:
        ts << '?';
        break;
    }
    return ts;
}

TextStream& operator<<(TextStream& ts, const RenderLayer& layer)
{
    ts << layer.debugDescription();
    return ts;
}

TextStream& operator<<(TextStream& ts, const RenderLayer::ClipRectsContext& context)
{
    ts.dumpProperty("root layer:"_s, context.rootLayer);
    ts.dumpProperty("type:"_s, context.clipRectsType);
    ts.dumpProperty("options:"_s, context.options);

    return ts;
}

TextStream& operator<<(WTF::TextStream& ts, RenderLayer::ClipRectsOption clipRectsOption)
{
    switch (clipRectsOption) {
    case RenderLayer::ClipRectsOption::RespectOverflowClip: ts << "respect-overflow-clip"_s; break;
    case RenderLayer::ClipRectsOption::IncludeOverlayScrollbarSize: ts << "include-overlay-scrollbar-size"_s; break;
    case RenderLayer::ClipRectsOption::Temporary: ts << "temporary"_s; break;
    case RenderLayer::ClipRectsOption::OutsideFilter: ts << "outside-filter"_s; break;
    }
    return ts;
}

TextStream& operator<<(TextStream& ts, IndirectCompositingReason reason)
{
    switch (reason) {
    case IndirectCompositingReason::None: ts << "none"_s; break;
    case IndirectCompositingReason::Clipping: ts << "clipping"_s; break;
    case IndirectCompositingReason::Stacking: ts << "stacking"_s; break;
    case IndirectCompositingReason::OverflowScrollPositioning: ts << "overflow positioning"_s; break;
    case IndirectCompositingReason::Overlap: ts << "overlap"_s; break;
    case IndirectCompositingReason::BackgroundLayer: ts << "background layer"_s; break;
    case IndirectCompositingReason::GraphicalEffect: ts << "graphical effect"_s; break;
    case IndirectCompositingReason::Perspective: ts << "perspective"_s; break;
    case IndirectCompositingReason::Preserve3D: ts << "preserve-3d"_s; break;
    }

    return ts;
}

TextStream& operator<<(TextStream& ts, PaintBehavior behavior)
{
    switch (behavior) {
    case PaintBehavior::Normal: ts << "Normal"_s; break;
    case PaintBehavior::SelectionOnly: ts << "SelectionOnly"_s; break;
    case PaintBehavior::SkipSelectionHighlight: ts << "SkipSelectionHighlight"_s; break;
    case PaintBehavior::ForceBlackText: ts << "ForceBlackText"_s; break;
    case PaintBehavior::ForceWhiteText: ts << "ForceWhiteText"_s; break;
    case PaintBehavior::ForceBlackBorder: ts << "ForceBlackBorder"_s; break;
    case PaintBehavior::RenderingSVGClipOrMask: ts << "RenderingSVGClipOrMask"_s; break;
    case PaintBehavior::SkipRootBackground: ts << "SkipRootBackground"_s; break;
    case PaintBehavior::RootBackgroundOnly: ts << "RootBackgroundOnly"_s; break;
    case PaintBehavior::SelectionAndBackgroundsOnly: ts << "SelectionAndBackgroundsOnly"_s; break;
    case PaintBehavior::ExcludeSelection: ts << "ExcludeSelection"_s; break;
    case PaintBehavior::FlattenCompositingLayers: ts << "FlattenCompositingLayers"_s; break;
    case PaintBehavior::ForceSynchronousImageDecode: ts << "ForceSynchronousImageDecode"_s; break;
    case PaintBehavior::DefaultAsynchronousImageDecode: ts << "DefaultAsynchronousImageDecode"_s; break;
    case PaintBehavior::CompositedOverflowScrollContent: ts << "CompositedOverflowScrollContent"_s; break;
    case PaintBehavior::AnnotateLinks: ts << "AnnotateLinks"_s; break;
    case PaintBehavior::EventRegionIncludeForeground: ts << "EventRegionIncludeForeground"_s; break;
    case PaintBehavior::EventRegionIncludeBackground: ts << "EventRegionIncludeBackground"_s; break;
    case PaintBehavior::Snapshotting: ts << "Snapshotting"_s; break;
    case PaintBehavior::DontShowVisitedLinks: ts << "DontShowVisitedLinks"_s; break;
    case PaintBehavior::ExcludeReplacedContentExceptForIFrames: ts << "ExcludeReplacedContentExceptForIFrames"_s; break;
    case PaintBehavior::ExcludeText: ts << "ExcludeText"_s; break;
    case PaintBehavior::FixedAndStickyLayersOnly: ts << "FixedAndStickyLayersOnly"_s; break;
    case PaintBehavior::DrawsHDRContent: ts << "DrawsHDRContent"_s; break;
    case PaintBehavior::DraggableSnapshot: ts << "DraggableSnapshot"_s; break;
    case PaintBehavior::IncludeDocumentMarkers: ts << "IncludeDocumentMarkers"_s; break;
    case PaintBehavior::FastAndLowQualityFilters: ts << "FastAndLowQualityFilters"_s; break;
    case PaintBehavior::RecordCanvasDrawable: ts << "RecordCanvasDrawable"_s; break;
    }

    return ts;
}

TextStream& operator<<(TextStream& ts, RenderLayer::PaintLayerFlag flag)
{
    switch (flag) {
    case RenderLayer::PaintLayerFlag::HaveTransparency: ts << "HaveTransparency"_s; break;
    case RenderLayer::PaintLayerFlag::AppliedTransform: ts << "AppliedTransform"_s; break;
    case RenderLayer::PaintLayerFlag::TemporaryClipRects: ts << "TemporaryClipRects"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingReflection: ts << "PaintingReflection"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingOverlayScrollbars: ts << "PaintingOverlayScrollbars"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingCompositingBackgroundPhase: ts << "PaintingCompositingBackgroundPhase"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingCompositingForegroundPhase: ts << "PaintingCompositingForegroundPhase"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingCompositingMaskPhase: ts << "PaintingCompositingMaskPhase"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingCompositingClipPathPhase: ts << "PaintingCompositingClipPathPhase"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingOverflowContainer: ts << "PaintingOverflowContainer"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingOverflowContents: ts << "PaintingOverflowContents"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingOverflowContentsRoot: ts << "PaintingOverflowContentsRoot"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingRootBackgroundOnly: ts << "PaintingRootBackgroundOnly"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingSkipRootBackground: ts << "PaintingSkipRootBackground"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingChildClippingMaskPhase: ts << "PaintingChildClippingMaskPhase"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingSVGClippingMask: ts << "PaintingSVGClippingMask"_s; break;
    case RenderLayer::PaintLayerFlag::CollectingEventRegion: ts << "CollectingEventRegion"_s; break;
    case RenderLayer::PaintLayerFlag::PaintingSkipDescendantViewTransition: ts << "PaintingSkipDescendantViewTransition"_s; break;
    }

    return ts;
}


#undef LAYER_POSITIONS_ASSERT_ENABLED
#undef LAYER_POSITIONS_ASSERT
#undef LAYER_POSITIONS_ASSERT_IMPLIES

} // namespace WebCore

#if ENABLE(TREE_DEBUGGING)

void showLayerTree(const WebCore::RenderLayer* layer)
{
    if (!layer)
        return;

    String output = externalRepresentation(&layer->renderer().frame(), {
        WebCore::RenderAsTextFlag::ShowAllLayers,
        WebCore::RenderAsTextFlag::ShowLayerNesting,
        WebCore::RenderAsTextFlag::ShowCompositedLayers,
        WebCore::RenderAsTextFlag::ShowOverflow,
        WebCore::RenderAsTextFlag::ShowSVGGeometry,
        WebCore::RenderAsTextFlag::ShowLayerFragments,
        WebCore::RenderAsTextFlag::ShowAddresses,
        WebCore::RenderAsTextFlag::ShowIDAndClass,
        WebCore::RenderAsTextFlag::DontUpdateLayout,
        WebCore::RenderAsTextFlag::ShowLayoutState,
    });
    SAFE_FPRINTF(stderr, "\n%s\n", output);
}

void showLayerTree(const WebCore::RenderObject* renderer)
{
    if (!renderer)
        return;
    showLayerTree(renderer->enclosingLayer());
}

static void outputPaintOrderTreeLegend(TextStream& stream)
{
    stream.nextLine();
    stream << "(T)op layer, (S)tacking Context/(F)orced SC/O(P)portunistic SC, (N)ormal flow only, (O)verflow clip, (A)lpha (opacity or mask), has (B)lend mode, (I)solates blending, (T)ransform-ish, (F)ilter, Fi(X)ed position, Behaves as fi(x)ed, (C)omposited, (P)rovides backing/uses (p)rovided backing/paints to (a)ncestor, (c)omposited descendant, (s)scrolling ancestor, (t)transformed ancestor\n"
        "Dirty (z)-lists, Dirty (n)ormal flow lists\n"
        "Traversal needs: requirements (t)raversal on descendants, (b)acking or hierarchy traversal on descendants, (r)equirements traversal on all descendants, requirements traversal on all (s)ubsequent layers, (h)ierarchy traversal on all descendants, update of paint (o)rder children\n"
        "Update needs:    post-(l)ayout requirements, (g)eometry, (k)ids geometry, (c)onfig, layer conne(x)ion, (s)crolling tree\n"
        "Scrolling scope: box contents\n";
    stream.nextLine();
}

static void outputIndent(TextStream& stream, unsigned depth)
{
    unsigned i = 0;
    while (++i <= depth * 2)
        stream << " ";
}

static void outputPaintOrderTreeRecursive(TextStream& stream, const WebCore::RenderLayer& layer, ASCIILiteral prefix, unsigned depth = 0)
{
    stream << (layer.establishesTopLayer() ? "T"_s : "-"_s);
    stream << (layer.isCSSStackingContext() ? "S"_s : (layer.isForcedStackingContext() ? "F"_s : (layer.isOpportunisticStackingContext() ? "P"_s : "-"_s)));
    stream << (layer.isNormalFlowOnly() ? "N"_s : "-"_s);
    stream << (layer.renderer().hasNonVisibleOverflow() ? "O"_s : "-"_s);
    stream << (layer.isTransparent() ? "A"_s : "-"_s);
    stream << (layer.hasBlendMode() ? "B"_s : "-"_s);
    stream << (layer.isolatesBlending() ? "I"_s : "-"_s);
    stream << (layer.renderer().hasTransformRelatedProperty() ? "T"_s : "-"_s);
    stream << (layer.hasFilter() ? "F"_s : "-"_s);
    stream << (layer.renderer().isFixedPositioned() ? "X"_s : "-"_s);
    stream << (layer.behavesAsFixed() ? "x"_s : "-"_s);
    stream << (layer.isComposited() ? "C"_s : "-"_s);
    
    auto compositedPaintingDestinationString = [&layer]() {
        if (layer.paintsIntoProvidedBacking())
            return "p"_s;

        if (!layer.isComposited())
            return "-"_s;

        if (layer.backing()->hasBackingSharingLayers())
            return "P"_s;
        
        if (layer.backing()->paintsIntoCompositedAncestor())
            return "a"_s;

        return "-"_s;
    };

    stream << compositedPaintingDestinationString();
    stream << (layer.hasCompositingDescendant() ? "c"_s : "-"_s);
    stream << (layer.hasCompositedScrollingAncestor() ? "s"_s : "-"_s);
    stream << (layer.hasTransformedAncestor() ? "t"_s : "-"_s);

    stream << " "_s;

    stream << (layer.zOrderListsDirty() ? "z"_s : "-"_s);
    stream << (layer.normalFlowListDirty() ? "n"_s : "-"_s);

    stream << " "_s;

    stream << (layer.hasDescendantNeedingCompositingRequirementsTraversal() ? "t"_s : "-"_s);
    stream << (layer.hasDescendantNeedingUpdateBackingOrHierarchyTraversal() ? "b"_s : "-"_s);
    stream << (layer.descendantsNeedCompositingRequirementsTraversal() ? "r"_s : "-"_s);
    stream << (layer.subsequentLayersNeedCompositingRequirementsTraversal() ? "s"_s : "-"_s);
    stream << (layer.descendantsNeedUpdateBackingAndHierarchyTraversal() ? "h"_s : "-"_s);
    stream << (layer.needsCompositingPaintOrderChildrenUpdate() ? "o"_s : "-"_s);

    stream << " "_s;

    stream << (layer.needsPostLayoutCompositingUpdate() ? "l"_s : "-"_s);
    stream << (layer.needsCompositingGeometryUpdate() ? "g"_s : "-"_s);
    stream << (layer.childrenNeedCompositingGeometryUpdate() ? "k"_s : "-"_s);
    stream << (layer.needsCompositingConfigurationUpdate() ? "c"_s : "-"_s);
    stream << (layer.needsCompositingLayerConnection() ? "x"_s : "-"_s);
    stream << (layer.needsScrollingTreeUpdate() ? "s"_s : "-"_s);

    stream << " "_s;

    stream << layer.boxScrollingScope();
    stream << " "_s;
    stream << layer.contentsScrollingScope();

    stream << " "_s;

    outputIndent(stream, depth);

    stream << prefix;

    auto layerRect = layer.rect();

    stream << &layer << " "_s << layerRect;

    if (auto* scrollableArea = layer.scrollableArea())
        stream << " [SA "_s << scrollableArea << "]"_s;

    if (layer.isComposited()) {
        auto& backing = *layer.backing();
        stream << " (layerID "_s << (backing.graphicsLayer()->primaryLayerID() ? backing.graphicsLayer()->primaryLayerID()->object().toUInt64() : 0) << ")"_s;
        
        if (layer.indirectCompositingReason() != WebCore::IndirectCompositingReason::None)
            stream << " "_s << layer.indirectCompositingReason();

        auto scrollingNodeID = backing.scrollingNodeIDForRole(WebCore::ScrollCoordinationRole::Scrolling);
        auto frameHostingNodeID = backing.scrollingNodeIDForRole(WebCore::ScrollCoordinationRole::FrameHosting);
        auto pluginHostingNodeID = backing.scrollingNodeIDForRole(WebCore::ScrollCoordinationRole::PluginHosting);
        auto viewportConstrainedNodeID = backing.scrollingNodeIDForRole(WebCore::ScrollCoordinationRole::ViewportConstrained);
        auto positionedNodeID = backing.scrollingNodeIDForRole(WebCore::ScrollCoordinationRole::Positioning);

        if (scrollingNodeID || frameHostingNodeID || viewportConstrainedNodeID || positionedNodeID) {
            stream << " {"_s;
            bool first = true;
            if (scrollingNodeID) {
                stream << "sc "_s << scrollingNodeID;
                first = false;
            }

            if (frameHostingNodeID) {
                if (!first)
                    stream << ", "_s;
                stream << "fh "_s << frameHostingNodeID;
                first = false;
            }

            if (pluginHostingNodeID) {
                if (!first)
                    stream << ", "_s;
                stream << "ph "_s << pluginHostingNodeID;
                first = false;
            }

            if (viewportConstrainedNodeID) {
                if (!first)
                    stream << ", "_s;
                stream << "vc "_s << viewportConstrainedNodeID;
                first = false;
            }

            if (positionedNodeID) {
                if (!first)
                    stream << ", "_s;
                stream << "pos "_s << positionedNodeID;
            }

            stream << "}"_s;
        }

        if (backing.subpixelOffsetFromRenderer() != WebCore::LayoutSize())
            stream << " (subpixel offset "_s << backing.subpixelOffsetFromRenderer() << ")"_s;
    }
    stream << " "_s << layer.name();
    stream.nextLine();

    const_cast<WebCore::RenderLayer&>(layer).updateLayerListsIfNeeded();

    for (auto* child : layer.negativeZOrderLayers())
        outputPaintOrderTreeRecursive(stream, *child, "- "_s, depth + 1);

    for (auto* child : layer.normalFlowLayers())
        outputPaintOrderTreeRecursive(stream, *child, "n "_s, depth + 1);

    for (auto* child : layer.positiveZOrderLayers())
        outputPaintOrderTreeRecursive(stream, *child, "+ "_s, depth + 1);
}

void showPaintOrderTree(const WebCore::RenderLayer* layer)
{
    TextStream stream;
    outputPaintOrderTreeLegend(stream);
    if (layer)
        outputPaintOrderTreeRecursive(stream, *layer, ""_s);
    
    SAFE_WTFLOGALWAYS("%s", stream.release());
}

void showPaintOrderTree(const WebCore::RenderObject* renderer)
{
    if (!renderer)
        return;
    showPaintOrderTree(renderer->enclosingLayer());
}

static void outputLayerPositionTreeLegend(TextStream& stream)
{
    stream.nextLine();
    stream << "Dirty flags: NeedsPosition(U)pdate, (D)escendantNeedsPositionUpdate, All(C)hildrenNeedPositionUpdate, (A)llDescendantsNeedPositionUpdate\n";
    stream << "Repaint status: (-)NeedsNormalRepaint, Needs(F)ullRepaint, NeedsFullRepaintFor(P)ositionedMovementLayout\n";
    stream << "Layer state: has(P)aginatedAncestor, has(F)ixedAncestor,  hasFixedContaining(B)lockAncestor, has(T)ransformedAncestor, has(3)DTransformedAncestor, hasComposited(S)crollingAncestor, !is(V)isibilityHiddenOrOpacityZero(), isSelfPainting(L)ayer, (C)omposited, CompositedWithOwn(B)ackingStore\n";
    stream.nextLine();
}

void outputLayerPositionTreeRecursive(TextStream& stream, const WebCore::RenderLayer& layer, unsigned depth, const WebCore::RenderLayer* mark)
{
    if (&layer == mark)
        stream << "*"_s;
    else
        stream << " "_s;

    stream << (layer.m_layerPositionDirtyBits.contains(WebCore::RenderLayer::LayerPositionUpdates::NeedsPositionUpdate) ? "U"_s : "-"_s);
    stream << (layer.m_layerPositionDirtyBits.contains(WebCore::RenderLayer::LayerPositionUpdates::DescendantNeedsPositionUpdate) ? "D"_s : "-"_s);
    stream << (layer.m_layerPositionDirtyBits.contains(WebCore::RenderLayer::LayerPositionUpdates::AllChildrenNeedPositionUpdate) ? "C"_s : "-"_s);
    stream << (layer.m_layerPositionDirtyBits.contains(WebCore::RenderLayer::LayerPositionUpdates::AllDescendantsNeedPositionUpdate) ? "A"_s : "-"_s);

    stream << " "_s;

    if (layer.repaintStatus() == WebCore::RepaintStatus::NeedsFullRepaintForOutOfFlowMovementLayout)
        stream << "P";
    else if (layer.repaintStatus() == WebCore::RepaintStatus::NeedsFullRepaint)
        stream << "F";
    else
        stream << "-";

    stream << " "_s;

    stream << (layer.hasPaginatedAncestor() ? "P"_s : "-"_s);
    stream << (layer.hasFixedAncestor() ? "F"_s : "-"_s);
    stream << (layer.hasFixedContainingBlockAncestor() ? "B"_s : "-"_s);
    stream << (layer.hasTransformedAncestor() ? "T"_s : "-"_s);
    stream << (layer.has3DTransformedAncestor() ? "3"_s : "-"_s);
    stream << (layer.hasCompositedScrollingAncestor() ? "S"_s : "-"_s);
    stream << (!layer.isVisibilityHiddenOrOpacityZero() ? "V"_s : "-"_s);
    stream << (layer.isSelfPaintingLayer() ? "L"_s : "-"_s);
    stream << (layer.isComposited() ? "C"_s : "-"_s);
    stream << (compositedWithOwnBackingStore(layer) ? "B"_s : "-"_s);

    // FIXME: cached clip rects?

    stream << " "_s;

    outputIndent(stream, depth);

    auto layerRect = layer.rect();

    stream << &layer << " "_s << layerRect;

    stream << " "_s << layer.name();

    if (layer.paintOrderParent() != layer.parent())
        stream << " (paint order parent " << layer.paintOrderParent() << ")";

    if (layer.m_repaintContainer)
        stream << " (repaint container: " << layer.m_repaintContainer.get() << ")";

    if (layer.repaintRects())
        stream << " (repaint rects " << *layer.repaintRects() << ")";

    if (layer.paintsIntoProvidedBacking())
        stream << " (backing provider " << layer.backingProviderLayer() << ")";

    stream.nextLine();

    for (WebCore::RenderLayer* child = layer.firstChild(); child; child = child->nextSibling())
        outputLayerPositionTreeRecursive(stream, *child, depth + 1, mark);
}

void showLayerPositionTree(const WebCore::RenderLayer* root, const WebCore::RenderLayer* mark)
{
    TextStream stream;
    outputLayerPositionTreeLegend(stream);
    if (root)
        outputLayerPositionTreeRecursive(stream, *root, 0, mark);

    SAFE_WTFLOGALWAYS("%s", stream.release());
}

#endif
