/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2000 Dirk Mueller (mueller@kde.org)
 *           (C) 2000 Simon Hausmann <hausmann@kde.org>
 *           (C) 2000 Stefan Schimanski (1Stein@gmx.de)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2018 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011-2012. All rights reserved.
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
 *
 */

#include "config.h"
#include "ReplacedPainter.h"

#include "AccessibilityRegionContext.h"
#include "BorderShapePainter.h"
#include "BoxDecorationPainter.h"
#include "DocumentMarkerController.h"
#include "ElementInlines.h"
#include "EventRegion.h"
#include "GraphicsContext.h"
#include "LocalFrameView.h"
#include "MaskPainter.h"
#include "OutlinePainter.h"
#include "Page.h"
#include "PaintInfo.h"
#include "PaintInfoInlines.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerScrollableArea.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "RenderWidget.h"
#include "RenderedDocumentMarker.h"
#include "SVGResources.h"
#include "SVGResourcesCache.h"
#include <wtf/Borrow.h>

namespace WebCore {
namespace Paint {

static bool paintsBoxDecorationsInBlockBackgroundPhase(const RenderReplaced& replaced)
{
    CheckedPtr layer = replaced.layer();
    return layer && layer->backing() && layer->backing()->foregroundLayer();
}

static void clipToContentBoxShape(const RenderBox& box, GraphicsContext& context, const LayoutPoint& accumulatedOffset, float deviceScaleFactor)
{
    auto borderShape = box.borderShapeForContentClipping(LayoutRect { accumulatedOffset, box.borderBoxSize() });
    borderShape.clipToInnerShape(context, deviceScaleFactor);
}

inline static bool contentContainsReplacedElement(const Vector<WeakPtr<RenderedDocumentMarker>>& markers, const Element& element)
{
    for (auto& marker : borrow(markers)) {
        if (marker->type() == DocumentMarkerType::DraggedContent) {
            if (std::get<RefPtr<Node>>(marker->data()) == &element)
                return true;
        } else if (marker->type() == DocumentMarkerType::TransparentContent) {
            if (std::get<DocumentMarker::TransparentContentData>(marker->data()).node == &element)
                return true;
        }
    }
    return false;
}

void ReplacedPainter::paint(const RenderReplaced& replaced, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (CheckedPtr embeddedObject = dynamicDowncast<RenderEmbeddedObject>(replaced)) {
        paintEmbeddedObject(*embeddedObject, paintInfo, paintOffset);
        return;
    }
    if (CheckedPtr widget = dynamicDowncast<RenderWidget>(replaced)) {
        paintWidget(*widget, paintInfo, paintOffset);
        return;
    }
    paintBox(replaced, paintInfo, paintOffset);
    if (CheckedPtr image = dynamicDowncast<RenderImage>(replaced); image && paintInfo.phase == PaintPhase::Outline)
        image->paintAreaElementFocusRing(paintInfo, paintOffset);
}

void ReplacedPainter::paintEmbeddedObject(const RenderEmbeddedObject& embeddedObject, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // The relevant repainted object heuristic is not tuned for plugin documents.
    bool countsTowardsRelevantObjects = !embeddedObject.documentState().isPluginDocument() && paintInfo.phase == PaintPhase::Foreground;

    if (embeddedObject.isPluginUnavailable()) {
        if (countsTowardsRelevantObjects)
            protect(embeddedObject.page())->addRelevantUnpaintedObject(embeddedObject, embeddedObject.visualOverflowRect());
        paintBox(embeddedObject, paintInfo, paintOffset);
        return;
    }

    if (countsTowardsRelevantObjects)
        protect(embeddedObject.page())->addRelevantRepaintedObject(embeddedObject, embeddedObject.visualOverflowRect());

    paintWidget(embeddedObject, paintInfo, paintOffset);
}

void ReplacedPainter::paintBox(const RenderReplaced& replaced, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // The outline phases only paint this renderer's own outline (see below), so skip shouldPaint()
    // and the document marker lookups when its style has none.
    if ((paintInfo.phase == PaintPhase::Outline || paintInfo.phase == PaintPhase::SelfOutline) && !protect(replaced.style())->hasOutline())
        return;

    if (!shouldPaint(replaced, paintInfo, paintOffset))
        return;

    LayoutPoint adjustedPaintOffset = paintOffset + replaced.location();

    if (paintInfo.phase == PaintPhase::EventRegion) {
        auto* resources = SVGResourcesCache::cachedResourcesForRenderer(replaced);
        bool svgRootHasChildrenOrFilters = replaced.isRenderOrLegacyRenderSVGRoot() && (replaced.firstChild() || (resources && resources->filter()) || replaced.svgFilterResourceFromStyle());

        // Always add the element's own border rect so events targeting the element itself
        // (e.g. a listener on an <svg>) dispatch even where descendants don't cover its area.
        // For SVG roots whose children will be painted below, skip the interaction-region
        // contribution so the SVG root's border rect doesn't change the interaction-region
        // shape. The children still register their precise bounds via paintReplaced.
        if (replaced.visibleToHitTesting()) {
            auto borderRect = LayoutRect(adjustedPaintOffset, replaced.borderBoxSize());
            auto borderShape = BorderShapePainter::shapeForBorderRect(replaced.usedStyle(), borderRect);
            auto contributeToInteractionRegions = (svgRootHasChildrenOrFilters && !isSkippedContentRoot(replaced))
                ? EventRegionContext::ContributeToInteractionRegions::No
                : EventRegionContext::ContributeToInteractionRegions::Yes;
            protect(paintInfo.eventRegionContext())->unite(borderShape.deprecatedPixelSnappedRoundedRect(replaced.documentState().deviceScaleFactor), replaced, protect(replaced.style()), false, contributeToInteractionRegions);
        }

        if (svgRootHasChildrenOrFilters && !isSkippedContentRoot(replaced))
            replaced.paintReplaced(paintInfo, adjustedPaintOffset);
        return;
    }

    if (paintInfo.phase == PaintPhase::Accessibility) {
        protect(paintInfo.accessibilityRegionContext())->takeBounds(replaced, adjustedPaintOffset);
        return;
    }

#if ENABLE(ADAPTIVE_DARK_MODE)
    if (paintInfo.phase == PaintPhase::AXCustomColorCollectBackgrounds) {
        protect(paintInfo.axCustomColorBackdropContext())->recordBackdrop(replaced, FloatRect { LayoutRect(adjustedPaintOffset, replaced.borderBoxSize()) }, paintInfo.paintBehavior);
        return;
    }

    if (paintInfo.phase == PaintPhase::AXCustomColorComputeBackdrops)
        protect(paintInfo.axCustomColorBackdropContext())->updateImageBackdrop(replaced, FloatRect { LayoutRect(adjustedPaintOffset, replaced.borderBoxSize()) });
#endif

    RenderObject::SetLayoutNeededForbiddenScope scope(replaced);

    GraphicsContextStateSaver savedGraphicsContext(paintInfo.context(), false);
    if (replaced.element() && replaced.element()->parentOrShadowHostElement()) {
        RefPtr parentContainer = replaced.element()->parentOrShadowHostElement();
        ASSERT(parentContainer);
        CheckedPtr markers = replaced.document().markersIfExists();
        if (markers) {
            if (contentContainsReplacedElement(markers->markersFor(*parentContainer, DocumentMarkerType::DraggedContent), protect(*replaced.element()))) {
                savedGraphicsContext.save();
                paintInfo.context().setAlpha(0.25);
            }
            if (contentContainsReplacedElement(markers->markersFor(*parentContainer, DocumentMarkerType::TransparentContent), protect(*replaced.element()))) {
                savedGraphicsContext.save();
                paintInfo.context().setAlpha(0.0);
            }
        }
    }

    auto boxDecorationPhase = paintsBoxDecorationsInBlockBackgroundPhase(replaced) ? PaintPhase::BlockBackground : PaintPhase::Foreground;
    if (replaced.hasVisibleBoxDecorations() && paintInfo.phase == boxDecorationPhase)
        BoxDecorationPainter { replaced, paintInfo, adjustedPaintOffset }.paintBoxDecorations();

    if (paintInfo.phase == PaintPhase::Mask) {
        MaskPainter { replaced, paintInfo, adjustedPaintOffset }.paintMask();
        return;
    }

    if (paintInfo.phase == PaintPhase::ClippingMask && replaced.usedStyle().visibility() == UsedVisibility::Visible) {
        MaskPainter { replaced, paintInfo, adjustedPaintOffset }.paintClippingMask();
        return;
    }

    LayoutRect paintRect = LayoutRect(adjustedPaintOffset, replaced.borderBoxSize());
    if (paintInfo.phase == PaintPhase::Outline || paintInfo.phase == PaintPhase::SelfOutline) {
        if (protect(replaced.style())->hasOutline())
            OutlinePainter { paintInfo }.paintOutline(replaced, paintRect);
        return;
    }

    if (paintInfo.phase != PaintPhase::Foreground && paintInfo.phase != PaintPhase::Selection)
        return;

    if (!paintInfo.shouldPaintWithinRoot(replaced))
        return;

    Color highlightColor;
    if (!replaced.documentState().printing && !paintInfo.paintBehavior.contains(PaintBehavior::ExcludeSelection))
        highlightColor = replaced.calculateHighlightColor();

    bool drawSelectionTint = replaced.shouldDrawSelectionTint();
    if (paintInfo.phase == PaintPhase::Selection) {
        if (replaced.selectionState() == RenderObject::HighlightState::None)
            return;
        drawSelectionTint = false;
    }

    bool completelyClippedOut = false;
    if (replaced.usedStyle().hasBorderRadiusOrBorderShape()) {
        completelyClippedOut = replaced.borderBoxSize().isEmpty();
        if (!completelyClippedOut) {
            // Push a clip if we have a border radius, since we want to round the foreground content that gets painted.
            paintInfo.context().save();
            clipToContentBoxShape(replaced, paintInfo.context(), adjustedPaintOffset, replaced.documentState().pixelSnappingScaleFactor);
        }
    }

    if (!completelyClippedOut) {
        if (!isSkippedContentRoot(replaced))
            replaced.paintReplaced(paintInfo, adjustedPaintOffset);

        if (replaced.usedStyle().hasBorderRadiusOrBorderShape())
            paintInfo.context().restore();
    }

    // The selection tint never gets clipped by border-radius rounding, since we want it to run right up to the edges of
    // surrounding content.
    if (drawSelectionTint) {
        LayoutRect selectionPaintingRect = replaced.localSelectionRect();
        selectionPaintingRect.moveBy(adjustedPaintOffset);
        paintInfo.context().fillRect(snappedIntRect(selectionPaintingRect), replaced.selectionBackgroundColor());
    }

    if (highlightColor.isVisible()) {
        auto selectionPaintingRect = replaced.localSelectionRect(false);
        selectionPaintingRect.moveBy(adjustedPaintOffset);
        paintInfo.context().fillRect(snappedIntRect(selectionPaintingRect), highlightColor);
    }
}

void ReplacedPainter::paintWidget(const RenderWidget& widget, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (!shouldPaint(widget, paintInfo, paintOffset))
        return;

    if (paintInfo.context().detectingContentfulPaint())
        return;

    LayoutPoint adjustedPaintOffset = paintOffset + widget.location();

    if (widget.hasVisibleBoxDecorations() && (paintInfo.phase == PaintPhase::Foreground || paintInfo.phase == PaintPhase::Selection))
        BoxDecorationPainter { widget, paintInfo, adjustedPaintOffset }.paintBoxDecorations();

    if (paintInfo.phase == PaintPhase::Mask) {
        MaskPainter { widget, paintInfo, adjustedPaintOffset }.paintMask();
        return;
    }

    if ((paintInfo.phase == PaintPhase::Outline || paintInfo.phase == PaintPhase::SelfOutline) && widget.hasOutline())
        OutlinePainter { paintInfo }.paintOutline(widget, LayoutRect(adjustedPaintOffset, widget.borderBoxSize()));

    // FIXME: Shouldn't check if the frame view needs layout during event region painting. This is a workaround
    // for the fact that non-composited frames depend on their enclosing compositing layer to perform an event
    // region update on their behalf. See <https://webkit.org/b/210311> for more details.
    RefPtr frameView = dynamicDowncast<LocalFrameView>(widget.m_widget);
    bool needsEventRegionContentPaint = paintInfo.phase == PaintPhase::EventRegion && frameView && !frameView->needsLayout();
    if (paintInfo.phase != PaintPhase::Foreground && !needsEventRegionContentPaint)
        return;

    if (widget.usedStyle().hasBorderRadiusOrBorderShape()) {
        LayoutRect borderRect = LayoutRect(adjustedPaintOffset, widget.borderBoxSize());

        if (borderRect.isEmpty())
            return;

        // Push a clip if we have a border radius, since we want to round the foreground content that gets painted.
        paintInfo.context().save();
        clipToContentBoxShape(widget, paintInfo.context(), adjustedPaintOffset, widget.documentState().deviceScaleFactor);
    }

    if (widget.m_widget && !isSkippedContentRoot(widget))
        widget.paintContents(paintInfo, paintOffset);

    if (widget.usedStyle().hasBorderRadiusOrBorderShape())
        paintInfo.context().restore();

    if (paintInfo.phase == PaintPhase::EventRegion || paintInfo.phase == PaintPhase::Accessibility)
        return;

    // Paint a partially transparent wash over selected widgets.
    if (widget.isSelected() && !widget.documentState().printing) {
        LayoutRect rect = widget.localSelectionRect();
        rect.moveBy(adjustedPaintOffset);
        paintInfo.context().fillRect(snappedIntRect(rect), widget.selectionBackgroundColor());
    }

    if (widget.hasLayer() && widget.layer()->canResize()) {
        CheckedPtr scrollableArea = widget.layer()->scrollableArea();
        ASSERT(scrollableArea);
        auto controlsRects = scrollableArea->overflowControlsRects();
        scrollableArea->paintResizer(paintInfo.context(), roundedIntPoint(adjustedPaintOffset), controlsRects.resizer, paintInfo.rect);
    }
}

bool ReplacedPainter::shouldPaint(const RenderReplaced& replaced, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if ((paintInfo.paintBehavior.contains(PaintBehavior::ExcludeSelection)) && replaced.isSelected())
        return false;

    if (paintInfo.paintBehavior.contains(PaintBehavior::ExcludeReplacedContentExceptForIFrames) && !replaced.isRenderIFrame())
        return false;

    if (paintInfo.phase != PaintPhase::Foreground
        && (paintInfo.phase != PaintPhase::BlockBackground || !paintsBoxDecorationsInBlockBackgroundPhase(replaced))
        && paintInfo.phase != PaintPhase::Outline
        && paintInfo.phase != PaintPhase::SelfOutline
        && paintInfo.phase != PaintPhase::Selection
        && paintInfo.phase != PaintPhase::Mask
        && paintInfo.phase != PaintPhase::ClippingMask
        && paintInfo.phase != PaintPhase::EventRegion
#if ENABLE(ADAPTIVE_DARK_MODE)
        && paintInfo.phase != PaintPhase::AXCustomColorCollectBackgrounds
        && paintInfo.phase != PaintPhase::AXCustomColorComputeBackdrops
#endif
        && paintInfo.phase != PaintPhase::Accessibility)
        return false;

    if (!paintInfo.shouldPaintWithinRoot(replaced))
        return false;

    // if we're invisible or haven't received a layout yet, then just bail.
    if (replaced.usedStyle().visibility() != UsedVisibility::Visible)
        return false;

    LayoutRect paintRect(replaced.visualOverflowRect());
    paintRect.moveBy(paintOffset + replaced.location());

    // Early exit if the element touches the edges.
    LayoutUnit top = paintRect.y();
    LayoutUnit bottom = paintRect.maxY();

    LayoutRect localRepaintRect = paintInfo.rect;
    if (paintRect.x() >= localRepaintRect.maxX() || paintRect.maxX() <= localRepaintRect.x())
        return false;

    if (top >= localRepaintRect.maxY() || bottom <= localRepaintRect.y())
        return false;

    return true;
}

} // namespace Paint
} // namespace WebCore
