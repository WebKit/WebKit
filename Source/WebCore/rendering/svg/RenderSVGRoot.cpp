/*
 * Copyright (C) 2004, 2005, 2007 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2007, 2008, 2009 Rob Buis <buis@kde.org>
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2009-2023 Google, Inc.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2020, 2021, 2022, 2023, 2024 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "RenderSVGRoot.h"

#include "BorderShapePainter.h"
#include "BoxDecorationPainter.h"
#include "BoxHitTester.h"
#include "DisplayIteratorBox.h"
#include "GraphicsContext.h"
#include "HitTestResult.h"
#include "LayoutRepainter.h"
#include "LocalFrame.h"
#include "NaturalDimensions.h"
#include "ObjectSizeNegotiation.h"
#include "OutlinePainter.h"
#include "Page.h"
#include "PaintContentsClip.h"
#include "PaintDispatcher.h"
#include "RenderBoxInlines.h"
#include "RenderChildIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFragmentedFlow.h"
#include "RenderIterator.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLayoutState.h"
#include "RenderObjectInlines.h"
#include "RenderSVGText.h"
#include "RenderSVGViewportContainer.h"
#include "RenderTreeBuilder.h"
#include "RenderView.h"
#include "SVGContainerLayout.h"
#include "SVGElementTypeHelpers.h"
#include "SVGImage.h"
#include "SVGSVGElement.h"
#include "SVGTransformLayoutScope.h"
#include "SVGViewSpec.h"
#include "ScrollbarUpdateScope.h"
#include "TransformState.h"
#include "VisibleRectContext.h"
#include <wtf/SetForScope.h>
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGRoot);

RenderSVGRoot::RenderSVGRoot(SVGSVGElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderReplaced(Type::SVGRoot, element, WTF::move(style))
{
    ASSERT(isRenderSVGRoot());
    setIntrinsicSize(intrinsicSizeWithDefaults());
}

LayoutSize RenderSVGRoot::intrinsicSizeWithDefaults() const
{
    // computeIntrinsicSize() is logical; the stored intrinsic size is physical.
    auto logicalSize = computeIntrinsicSize();
    LayoutSize intrinsicSize(isHorizontalWritingMode() ? logicalSize : logicalSize.transposedSize());
    Ref svgElement = svgSVGElement();
    if (!svgElement->hasIntrinsicWidth())
        intrinsicSize.setWidth(ObjectSizeNegotiation::defaultObjectSize.width());
    if (!svgElement->hasIntrinsicHeight())
        intrinsicSize.setHeight(ObjectSizeNegotiation::defaultObjectSize.height());
    return intrinsicSize;
}

void RenderSVGRoot::naturalSizeAttributeChanged()
{
    // Without this, an axis that loses its natural size keeps the last one instead of the default.
    auto newSize = intrinsicSizeWithDefaults();
    if (newSize == intrinsicSize())
        return;
    setIntrinsicSize(newSize);
    if (parent())
        setNeedsLayoutIfNeededAfterIntrinsicSizeChange();
}

RenderSVGRoot::~RenderSVGRoot() = default;

SVGSVGElement& RenderSVGRoot::svgSVGElement() const
{
    return downcast<SVGSVGElement>(nodeForNonAnonymous());
}

RenderSVGViewportContainer* RenderSVGRoot::viewportContainer() const
{
    auto* child = firstChild();
    if (!child || !child->isAnonymous())
        return nullptr;
    return dynamicDowncast<RenderSVGViewportContainer>(child);
}

bool RenderSVGRoot::hasIntrinsicAspectRatio() const
{
    // Dividing the two components would give NaN for an absent ratio, and NaN converts to true.
    return !preferredAspectRatioAsSize().isEmpty();
}

FloatSize RenderSVGRoot::computeIntrinsicSize() const
{
    // Size containment suppresses intrinsic dimensions from content.
    // The base class returns values from the cache / contain-intrinsic-size without querying image data.
    if (shouldApplySizeOrInlineSizeContainment())
        return { intrinsicLogicalWidth(), intrinsicLogicalHeight() };
    // https://www.w3.org/TR/SVG/coords.html#IntrinsicSizing
    Ref element = svgSVGElement();
    FloatSize intrinsicSize = { element->intrinsicWidth(), element->intrinsicHeight() };
    // Transpose for vertical writing mode
    if (!isHorizontalWritingMode())
        return intrinsicSize.transposedSize();
    return intrinsicSize;
}

FloatSize RenderSVGRoot::preferredAspectRatioAsSize() const
{
    // Size containment suppresses intrinsic dimensions from content, but the
    // aspect ratio from the CSS aspect-ratio property is still available via the
    // base class (which doesn't query image data).
    if (shouldApplySizeOrInlineSizeContainment())
        return RenderReplaced::preferredAspectRatioAsSize();

    if (style().aspectRatio().isRatio())
        return FloatSize::narrowPrecision(style().aspectRatioLogicalWidth().value, style().aspectRatioLogicalHeight().value);

    auto intrinsicSize = computeIntrinsicSize();
    std::optional<LayoutSize> intrinsicRatioValue;
    if (!intrinsicSize.isEmpty())
        intrinsicRatioValue = { intrinsicSize.width(), intrinsicSize.height() }; 
    else {
        FloatSize viewBoxSize = protect(svgSVGElement())->currentViewBoxRect().size();
        if (!viewBoxSize.isEmpty()) {
            // The viewBox can only yield an intrinsic ratio, not an intrinsic size.
            if (isHorizontalWritingMode())
                intrinsicRatioValue = { viewBoxSize.width(), viewBoxSize.height() };
            else
                intrinsicRatioValue = { viewBoxSize.height(), viewBoxSize.width() };
        }
    }

    if (intrinsicRatioValue)
        return *intrinsicRatioValue;
    if (style().aspectRatio().isAutoAndRatio())
        return FloatSize::narrowPrecision(style().aspectRatioLogicalWidth().value, style().aspectRatioLogicalHeight().value);
    return { };
}

bool RenderSVGRoot::isEmbeddedThroughSVGImage() const
{
    return isInSVGImage(protect(svgSVGElement()).ptr());
}

bool RenderSVGRoot::isEmbeddedThroughFrameContainingSVGDocument() const
{
    // If our frame has an owner renderer, we're embedded through eg. object/embed/iframe,
    // but we only negotiate if we're in an SVG document inside object/embed, not iframe.
    if (!frame().ownerRenderer() || !frame().ownerRenderer()->isRenderEmbeddedObject() || !isDocumentElementRenderer())
        return false;
    return documentState().isSVGDocument();
}

LayoutUnit RenderSVGRoot::computeReplacedLogicalWidth(IsComputingIntrinsicSize isComputingIntrinsicSize) const
{
    // When we're embedded through SVGImage (border-image/background-image/<html:img>/...) we're forced to resize to a specific size.
    if (!m_containerSize.isEmpty())
        return m_containerSize.width();

    if (isEmbeddedThroughFrameContainingSVGDocument())
        return protect(containingBlock())->contentBoxLogicalWidth();

    // For intrinsic sizing keywords (e.g. max-content), when the SVG has no intrinsic width
    // but has an intrinsic ratio (from viewBox), compute the width using the default height
    // and the aspect ratio.
    if (style().logicalWidth().isIntrinsic()) {
        Ref element = svgSVGElement();
        if (!element->hasIntrinsicWidth()) {
            FloatSize viewBoxSize = element->currentViewBoxRect().size();
            if (!viewBoxSize.isEmpty()) {
                float height = element->hasIntrinsicHeight() ? element->intrinsicHeight() : ObjectSizeNegotiation::defaultObjectSize.height();
                double ratio = viewBoxSize.width() / viewBoxSize.height();
                return computeReplacedLogicalWidthRespectingMinMaxWidth(LayoutUnit(height * ratio), isComputingIntrinsicSize);
            }
        }
    }

    // Standalone SVG / SVG embedded via SVGImage (background-image/border-image/etc) / Inline SVG.
    auto result = RenderReplaced::computeReplacedLogicalWidth(isComputingIntrinsicSize);
    if (protect(svgSVGElement())->hasIntrinsicWidth())
        return result;

    // Percentage units are not scaled, Length(100, %) resolves to 100% of the unzoomed RenderView content size.
    // However for SVGs purposes we need to always include zoom in the RenderSVGRoot boundaries.
    if (isDocumentElementRenderer())
        result *= style().usedZoom();
    return result;
}

LayoutUnit RenderSVGRoot::computeReplacedLogicalHeight(std::optional<LayoutUnit> estimatedUsedWidth) const
{
    // When we're embedded through SVGImage (border-image/background-image/<html:img>/...) we're forced to resize to a specific size.
    if (!m_containerSize.isEmpty())
        return m_containerSize.height();

    if (isEmbeddedThroughFrameContainingSVGDocument())
        return protect(containingBlock())->availableLogicalHeight(AvailableLogicalHeightType::IncludeMarginBorderPadding);

    // For intrinsic sizing keywords (e.g. max-content), when the SVG has no intrinsic height
    // but has an intrinsic ratio (from viewBox), compute the height from the used width and the
    // aspect ratio.
    if (style().logicalHeight().isIntrinsic()) {
        Ref element = svgSVGElement();
        if (!element->hasIntrinsicHeight()) {
            FloatSize viewBoxSize = element->currentViewBoxRect().size();
            if (!viewBoxSize.isEmpty()) {
                float width = element->hasIntrinsicWidth() ? element->intrinsicWidth() : (estimatedUsedWidth ? estimatedUsedWidth.value() : contentBoxLogicalWidth()).toFloat();
                double ratio = viewBoxSize.height() / viewBoxSize.width();
                return computeReplacedLogicalHeightRespectingMinMaxHeight(LayoutUnit(width * ratio));
            }
        }
    }

    // Standalone SVG / SVG embedded via SVGImage (background-image/border-image/etc) / Inline SVG.
    auto result = RenderReplaced::computeReplacedLogicalHeight(estimatedUsedWidth);
    if (protect(svgSVGElement())->hasIntrinsicHeight())
        return result;

    // Percentage units are not scaled, Length(100, %) resolves to 100% of the unzoomed RenderView content size.
    // However for SVGs purposes we need to always include zoom in the RenderSVGRoot boundaries.
    if (isDocumentElementRenderer())
        result *= style().usedZoom();
    return result;
}

bool RenderSVGRoot::updateLayoutSizeIfNeeded()
{
    auto previousSize = borderBoxSize();
    updateLogicalWidth();
    updateLogicalHeight();
    return selfNeedsLayout() || previousSize != borderBoxSize();
}

void RenderSVGRoot::layout()
{
    SetForScope change(m_inLayout, true);
    StackStats::LayoutCheckPoint layoutCheckPoint;
    ASSERT(needsLayout());

    svgSVGElement().invalidateCachedViewportSizes();

    // Arbitrary affine transforms are incompatible with RenderLayoutState.
    LayoutStateDisabler layoutStateDisabler(protect(view().frameView().layoutContext()));

    LayoutRepainter repainter(*this);

    // Update layer transform before laying out children (SVG needs access to the transform matrices during layout for on-screen text font-size calculations).
    // Eventually re-update if the transform reference box, relevant for transform-origin, has changed during layout.
    //
    // FIXME: LBSE should not repeat the same mistake -- remove the on-screen text font-size hacks that predate the modern solutions to this.
    {
        ASSERT(!m_isLayoutSizeChanged);
        SetForScope trackLayoutSizeChanges(m_isLayoutSizeChanged, updateLayoutSizeIfNeeded());

        SVGTransformLayoutScope transformScope(*this);
        layoutChildren();
    }

    clearOverflow();
    if (!shouldApplyViewportClip())
        addVisualOverflow(visualOverflowRectEquivalent());
    addVisualEffectOverflow();

    invalidateBackgroundObscurationStatus();
    svgSVGElement().invalidateCachedViewportSizes();

    if (!isDocumentElementRenderer()) {
        if (CheckedPtr layer = this->layer(); layer && layer->scrollableArea())
            layer->updateScrollInfoAfterLayout();
    }

    repainter.repaintAfterLayout();
    clearNeedsLayout();
}

void RenderSVGRoot::layoutChildren()
{
    SVGContainerLayout containerLayout(*this);
    containerLayout.layoutChildren(selfNeedsLayout());

    SVGBoundingBoxComputation boundingBoxComputation(*this);
    // The transform-dependent bounding boxes (objectBoundingBox / strokeBoundingBox) are
    // recomputed lazily on demand in updateSVGTransformDependentBoundingBoxesIfNeeded(); layout
    // only needs the without-transform box below for currentSVGLayoutRect, so just mark them
    // dirty instead of paying a full subtree walk that is usually never read before the next layout.
    m_transformDependentBoundingBoxesDirty = true;
    m_strokeBoundingBox = std::nullopt;
    m_cachedVisualOverflowRect = std::nullopt;

    constexpr auto objectBoundingBoxDecorationWithoutTransforms = SVGBoundingBoxComputation::objectBoundingBoxDecoration | SVGBoundingBoxComputation::DecorationOption::IgnoreTransforms;
    m_objectBoundingBoxWithoutTransforms = boundingBoxComputation.computeDecoratedBoundingBox(objectBoundingBoxDecorationWithoutTransforms);

    containerLayout.positionChildrenRelativeToContainer();
}

void RenderSVGRoot::updateSVGTransformDependentBoundingBoxesIfNeeded() const
{
    SVGBoundingBoxComputation::recomputeTransformDependentBoundingBoxes(*this, m_transformDependentBoundingBoxesDirty, m_objectBoundingBox, m_strokeBoundingBox);
}

FloatRect RenderSVGRoot::strokeBoundingBox() const
{
    updateSVGTransformDependentBoundingBoxesIfNeeded();
    if (!m_strokeBoundingBox) {
        // Initialize m_strokeBoundingBox before calling computeDecoratedBoundingBox, since recursively referenced markers can cause us to re-enter here.
        m_strokeBoundingBox = FloatRect { };
        SVGBoundingBoxComputation boundingBoxComputation(*this);
        m_strokeBoundingBox = boundingBoxComputation.computeDecoratedBoundingBox(SVGBoundingBoxComputation::strokeBoundingBoxDecoration);
    }
    return *m_strokeBoundingBox;
}

bool RenderSVGRoot::shouldApplyViewportClip() const
{
    // the outermost svg is clipped if auto, and svg document roots are always clipped
    // When the svg is stand-alone (isDocumentElement() == true) the viewport clipping should always
    // be applied, noting that the window scrollbars should be hidden if overflow=hidden.
    return isNonVisibleOverflow(effectiveOverflowX()) || style().overflowX() == Overflow::Auto || this->isDocumentElementRenderer();
}

// FIXME: Basically a copy of RenderBlock::paint() - ideally one would share this code.
// However with LFC on the horizon that investment is useless, we should concentrate
// on LFC/SVG integration once the LBSE is upstreamed.
void RenderSVGRoot::paint(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // Don't paint, if the context explicitly disabled it. The event region phase still needs to
    // run so the SVG root contributes its bounds even when descendants don't cover the area.
    if (paintInfo.phase != PaintPhase::EventRegion && paintInfo.context().paintingDisabled() && !paintInfo.context().detectingContentfulPaint())
        return;

    // An empty viewport disables rendering.
    if (borderBoxSize().isEmpty())
        return;

    auto adjustedPaintOffset = paintOffset + location();

    // Check if we need to do anything at all.
    // FIXME: Could eliminate the isDocumentElementRenderer() check if we fix background painting so that the RenderView
    // paints the root's background.
    if (!isDocumentElementRenderer() && !paintInfo.paintBehavior.contains(PaintBehavior::CompositedOverflowScrollContent)) {
        auto overflowBox = visualOverflowRect();
        blockStartRelativeToPhysical(overflowBox);
        overflowBox.moveBy(adjustedPaintOffset);
        if (!overflowBox.intersects(paintInfo.rect))
            return;
    }

    Paint::paintWithContentsClip(*DisplayIterator::rootBoxFor(*this), paintInfo, adjustedPaintOffset, [&](PaintInfo& paintInfo) {
        paintContentsAndDecorations(paintInfo, adjustedPaintOffset);
    });

    // Our scrollbar widgets paint exactly when we tell them to, so that they work properly with
    // z-index. We paint after we painted the background/border, so that the scrollbars will
    // sit above the background/border.
    if ((paintInfo.phase == PaintPhase::BlockBackground || paintInfo.phase == PaintPhase::ChildBlockBackground) && hasNonVisibleOverflow() && layer() && layer()->scrollableArea()
        && usedStyle().visibility() == UsedVisibility::Visible && paintInfo.shouldPaintWithinRoot(*this) && !paintInfo.paintRootBackgroundOnly())
        protect(layer()->scrollableArea())->paintOverflowControls(paintInfo.context(), paintInfo.paintBehavior, roundedIntPoint(adjustedPaintOffset), snappedIntRect(paintInfo.rect));
}

void RenderSVGRoot::paintContentsAndDecorations(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if ((paintInfo.phase == PaintPhase::BlockBackground || paintInfo.phase == PaintPhase::ChildBlockBackground) && usedStyle().visibility() == UsedVisibility::Visible) {
        if (hasVisibleBoxDecorations())
            Paint::BoxDecorationPainter { *DisplayIterator::rootBoxFor(*this), paintInfo, paintOffset }.paintBoxDecorations();
    }

    if (paintInfo.phase == PaintPhase::Mask && usedStyle().visibility() == UsedVisibility::Visible) {
        paintSVGMask(paintInfo, paintOffset);
        return;
    }

    if (paintInfo.phase == PaintPhase::ClippingMask && usedStyle().visibility() == UsedVisibility::Visible) {
        paintSVGClippingMask(paintInfo, objectBoundingBox());
        return;
    }

    if (paintInfo.phase == PaintPhase::EventRegion && visibleToHitTesting() && !isSkippedContentRoot(*this)) {
        // Add the SVG root's own border rect so events targeting the <svg> element dispatch
        // even where descendants don't cover its area. Children still register their precise
        // bounds via paintContents below. Skip the interaction-region contribution so the
        // SVG root's border rect doesn't change the interaction-region shape — only the
        // children should contribute to interaction regions.
        auto borderRect = LayoutRect(paintOffset, borderBoxSize());
        auto usedStyle = this->usedStyle();
        auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(usedStyle, borderRect);
        protect(paintInfo.eventRegionContext())->unite(borderShape.deprecatedPixelSnappedRoundedRect(documentState().deviceScaleFactor), *this, usedStyle.computedStyle(), false, EventRegionContext::ContributeToInteractionRegions::No);
    }

    if (paintInfo.paintRootBackgroundOnly())
        return;

    GraphicsContext& context = paintInfo.context();
    if (context.detectingContentfulPaint()) {
        for (auto& current : childrenOfType<RenderObject>(*this)) {
            if (!current.isRenderSVGHiddenContainer()) {
                context.setContentfulPaintDetected();
                return;
            }
        }
        return;
    }

    // Don't paint if we don't have kids, except if we have filters we should paint those.
    if (!firstChild()) {
        // FIXME: We should only call addRelevantUnpaintedObject() if there is no filter. Revisit this if we add filter support to LBSE.
        if (paintInfo.phase == PaintPhase::Foreground)
            protect(page())->addRelevantUnpaintedObject(*this, visualOverflowRect());
        return;
    }

    if (paintInfo.phase == PaintPhase::BlockBackground)
        return;

    auto scrolledOffset = paintOffset;
    scrolledOffset.moveBy(-scrollPosition());

    if (paintInfo.phase != PaintPhase::SelfOutline)
        paintContents(paintInfo, scrolledOffset);

    if ((paintInfo.phase == PaintPhase::Outline || paintInfo.phase == PaintPhase::SelfOutline) && hasOutline() && usedStyle().visibility() == UsedVisibility::Visible)
        Paint::OutlinePainter { paintInfo }.paintOutline(*this, LayoutRect(paintOffset, borderBoxSize()));
}

void RenderSVGRoot::paintContents(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // We don't paint our own background, but we do let the kids paint their backgrounds.
    auto paintInfoForChild(paintInfo);
    if (paintInfo.phase == PaintPhase::ChildOutlines)
        paintInfoForChild.phase = PaintPhase::Outline;
    else if (paintInfo.phase == PaintPhase::ChildBlockBackgrounds)
        paintInfoForChild.phase = PaintPhase::ChildBlockBackground;

    // When the SVG root has a self-painting layer, children are painted by
    // paintChildrenInDOMOrderForSVG() to ensure correct DOM-order interleaving
    // of layer and non-layer children.
    if (hasSelfPaintingLayer())
        return;

    paintInfoForChild.updateSubtreePaintRootForChildren(this);
    for (CheckedRef child : childrenOfType<RenderElement>(*this)) {
        if (!child->hasSelfPaintingLayer())
            Paint::paintSVG(child.get(), paintInfoForChild, paintOffset);
    }
}

void RenderSVGRoot::willBeDestroyed()
{
    RenderBlock::removePercentHeightDescendant(const_cast<RenderSVGRoot&>(*this));
    RenderReplaced::willBeDestroyed();
}

bool RenderSVGRoot::paintingAffectedByExternalOffset() const
{
    // Standalone SVGs have no parent above the outermost <svg> that could affect the positioning.
    if (isDocumentElementRenderer())
        return false;

    // SVGs embedded via 'SVGImage' paint at (0, 0) by construction.
    if (isEmbeddedThroughSVGImage())
        return false;

    // <object> / <embed> might receive a non-zero paintOffset.
    if (isEmbeddedThroughFrameContainingSVGDocument())
        return true;

    // Inline SVG. A non-SVG ancestor might induce a non-zero paintOffset.
    if (auto* parentNode = svgSVGElement().parentNode())
        return !is<SVGElement>(parentNode);

    ASSERT_NOT_REACHED();
    return false;
}

std::optional<FloatRect> RenderSVGRoot::computeFloatVisibleRectInContainer(const FloatRect&, const RenderLayerModelObject*, const VisibleRectContext&, VisibleRectState) const
{
    return { };
}

bool RenderSVGRoot::needsHasSVGTransformFlags() const
{
    // Only mark us as transformed if really needed. Whenever a non-zero paintOffset could reach
    // RenderSVGRoot from an ancestor, the pixel snapping logic needs to be applied. Since the rest
    // of the SVG subtree doesn't know anything about subpixel offsets, we'll have to stop use/set
    // 'adjustedSubpixelOffset' starting at the RenderSVGRoot boundary. This mostly affects inline
    // SVG documents and SVGs embedded via <object> / <embed>.
    return protect(svgSVGElement())->hasTransformRelatedAttributes() || paintingAffectedByExternalOffset();
}

void RenderSVGRoot::updateFromStyle()
{
    RenderReplaced::updateFromStyle();
    updateHasSVGTransformFlags();

    // Additionally update style of the anonymous RenderSVGViewportContainer,
    // which handles zoom / pan / viewBox transformations.
    if (CheckedPtr viewportContainer = this->viewportContainer()) {
        viewportContainer->updateFromStyle();
        viewportContainer->updateCachedNominalTransform();
    }

    if (shouldApplyViewportClip())
        setHasNonVisibleOverflow();
}

void RenderSVGRoot::updateLayerTransform()
{
    RenderReplaced::updateLayerTransform();

    if (!hasLayer())
        return;

    // An empty viewBox disables the rendering -- dirty the visible descendant status!
    Ref svgElement = svgSVGElement();
    if (svgElement->hasAttribute(SVGNames::viewBoxAttr) && svgElement->hasEmptyViewBox())
        layer()->dirtyVisibleContentStatus();
}

bool RenderSVGRoot::nodeAtPoint(const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction hitTestAction)
{
    auto adjustedLocation = accumulatedOffset + location();

    // SVG children are hit tested by RenderLayer::hitTestChildrenInDOMOrderForSVG(),
    // which inverse-transforms through non-layer SVG transforms; iterating children here
    // would bypass that and cause false positives.

    // If we didn't early exit above, we've just hit the container <svg> element. Unlike SVG 1.1, 2nd Edition allows container elements to be hit.
    if ((hitTestAction == HitTestAction::BlockBackground || hitTestAction == HitTestAction::ChildBlockBackground) && visibleToHitTesting(request)) {
        LayoutRect boundsRect(adjustedLocation, borderBoxSize());
        if (locationInContainer.intersects(boundsRect) && Paint::BoxHitTester::hitTestBorderContour(*DisplayIterator::rootBoxFor(*this), locationInContainer, adjustedLocation)) {
            updateHitTestResult(result, physicalToBlockStartRelative(locationInContainer.point() - toLayoutSize(adjustedLocation)));
            if (result.addNodeToListBasedTestResult(protect(nodeForHitTest()).get(), request, locationInContainer, boundsRect) == HitTestProgress::Stop)
                return true;
        }
    }

    return false;
}

bool RenderSVGRoot::hasRelativeDimensions() const
{
    return false;
}

FloatSize RenderSVGRoot::computeViewportSize() const
{
    FloatSize result = contentBoxRect().size();
    result.setWidth(result.width() + verticalScrollbarWidth());
    result.setHeight(result.height() + horizontalScrollbarHeight());
    return result;
}

void RenderSVGRoot::mapLocalToContainer(const RenderLayerModelObject* repaintContainer, TransformState& transformState, OptionSet<MapCoordinatesMode> mode, bool* wasFixed) const
{
    ASSERT(!isInLayout() || !view().frameView().layoutContext().isPaintOffsetCacheEnabled());

    if (repaintContainer == this)
        return;

    bool containerSkipped;
    CheckedPtr container = this->container(repaintContainer, containerSkipped);
    if (!container)
        return;

    bool isFixedPos = isFixedPositioned();
    // If this box has a transform, it acts as a fixed position container for fixed descendants,
    // and may itself also be fixed position. So propagate 'fixed' up only if this box is fixed position.
    if (isFixedPos)
        mode.add(MapCoordinatesMode::IsFixed);
    else if (mode.contains(MapCoordinatesMode::IsFixed) && canContainFixedPositionObjects())
        mode.remove(MapCoordinatesMode::IsFixed);

    if (wasFixed)
        *wasFixed = mode.contains(MapCoordinatesMode::IsFixed);

    auto containerOffset = offsetFromContainer(*container, LayoutPoint(transformState.mappedPoint()));

    bool preserve3D = mode & MapCoordinatesMode::UseTransforms && participatesInPreserve3D();
    if (mode & MapCoordinatesMode::UseTransforms && shouldUseTransformFromContainer(container.get())) {
        TransformationMatrix t;
        getTransformFromContainer(containerOffset, t);

        // For getCTM() computations we have to stay within the SVG subtree. However when the outermost <svg>
        // is transformed itself, we need to call mapLocalToContainer() at least up to the parent of the
        // outermost <svg>. That will also include the offset within the container, due to CSS positioning,
        // which shall not be included in getCTM() (unlike getScreenCTM()) -- fix that.
        if (transformState.transformMatrixTracking() == TransformState::TrackSVGCTMMatrix) {
            auto offset = toLayoutSize(contentBoxLocation() + containerOffset);
            t.translateRight(-offset.width(), -offset.height());
        }

        transformState.applyTransform(t, preserve3D ? TransformState::AccumulateTransform : TransformState::FlattenTransform);
    } else {
        if (transformState.transformMatrixTracking() == TransformState::TrackSVGCTMMatrix)
            containerOffset -= toLayoutSize(contentBoxLocation());

        transformState.move(containerOffset.width(), containerOffset.height(), preserve3D ? TransformState::AccumulateTransform : TransformState::FlattenTransform);
    }

    if (containerSkipped) {
        // There can't be a transform between repaintContainer and container, because transforms create containers, so it should be safe
        // to just subtract the delta between the repaintContainer and container.
        auto containerOffset = repaintContainer->offsetFromAncestorContainer(*container);
        transformState.move(-containerOffset.width(), -containerOffset.height(), preserve3D ? TransformState::AccumulateTransform : TransformState::FlattenTransform);
        return;
    }

    mode.remove(MapCoordinatesMode::ApplyContainerFlip);
    if (transformState.transformMatrixTracking() == TransformState::DoNotTrackTransformMatrix) {
        container->mapLocalToContainer(repaintContainer, transformState, mode, wasFixed);
        return;
    }

    if (transformState.transformMatrixTracking() == TransformState::TrackSVGCTMMatrix)
        return;

    // The CSS lengths/numbers above the SVG fragment (e.g. in HTML) do not adhere to SVG zoom rules.
    // All length information (e.g. top/width/...) include the scaling factor. In SVG no lengths are
    // scaled but a global scaling operation is included in the transform state.
    // For getCTM/getScreenCTM computations the result must be independent of the page zoom factor.
    // To compute these matrices within a non-SVG context (e.g. SVG embedded in HTML -- inline SVG)
    // the scaling needs to be removed from the CSS transform state.
    TransformState transformStateAboveSVGFragment(transformState.direction(), transformState.mappedPoint());
    transformStateAboveSVGFragment.setTransformMatrixTracking(transformState.transformMatrixTracking());
    container->mapLocalToContainer(repaintContainer, transformStateAboveSVGFragment, mode, wasFixed);

    auto scale = 1.0 / style().usedZoom();
    if (auto transformAboveSVGFragment = transformStateAboveSVGFragment.releaseTrackedTransform()) {
        FloatPoint location(transformAboveSVGFragment->e(), transformAboveSVGFragment->f());
        location.scale(scale);

        auto unscaledTransform = TransformationMatrix().scale(scale) * *transformAboveSVGFragment;
        unscaledTransform.setE(location.x());
        unscaledTransform.setF(location.y());
        transformState.applyTransform(unscaledTransform, preserve3D ? TransformState::AccumulateTransform : TransformState::FlattenTransform);
    }

    // Respect scroll offset, after mapping to container coordinates.
    if (RefPtr view = document().view()) {
        LayoutPoint scrollPosition = view->scrollPosition();
        scrollPosition.scale(scale);
        transformState.move(-toLayoutSize(scrollPosition));
    }
}

LayoutRect RenderSVGRoot::overflowClipRect(const LayoutPoint& location, OverlayScrollbarSizeRelevancy, PaintPhase) const
{
    // SVG2: For those elements to which the overflow property can apply. If the overflow property has the value hidden or scroll, a clip, the exact size of the SVG viewport is applied.
    // Unlike RenderBox, RenderSVGRoot explicitely includes the padding in the overflow clip rect. In SVG the padding applied to the outermost <svg>
    // shrinks the area available for child renderers to paint into -- reflect this by shrinking the overflow clip rect itself.
    auto clipRect = borderBoxRect();
    clipRect.setLocation(location + clipRect.location() + toLayoutSize(contentBoxLocation()));
    clipRect.setSize(clipRect.size() - LayoutSize(horizontalBorderAndPaddingExtent(), verticalBorderAndPaddingExtent()));
    return clipRect;
}

void RenderSVGRoot::absoluteQuads(Vector<FloatQuad>& quads, bool* wasFixed) const
{
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow(); fragmentedFlow && fragmentedFlow->absoluteQuadsForBox(quads, wasFixed, *this))
        return;

    quads.append(localToAbsoluteQuad(FloatRect { borderBoxRect() }, MapCoordinatesMode::UseTransforms, wasFixed));
}

NaturalDimensions RenderSVGRoot::zoomedNaturalDimensions() const
{
    return protect(svgSVGElement())->naturalDimensions().zoomed(style().usedZoom());
}

} // namespace WebCore
