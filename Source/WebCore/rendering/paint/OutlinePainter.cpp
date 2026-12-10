/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 *           (C) 2005, 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2005-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Google Inc. All rights reserved.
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
#include "OutlinePainter.h"

#include "BorderEdge.h"
#include "BorderPainter.h"
#include "BorderShapePainter.h"
#include "ContainerNodeInlines.h"
#include "FloatPointGraph.h"
#include "FloatRoundedRect.h"
#include "GeometryUtilities.h"
#include "GraphicsContext.h"
#include "HTMLNames.h"
#include "HTMLSelectElement.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorLineBox.h"
#include "LegacyRenderSVGModelObject.h"
#include "PaintInfo.h"
#include "PathUtilities.h"
#include "PlatformRenderTheme.h"
#include "RenderBlockFlow.h"
#include "RenderChildIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderListBox.h"
#include "RenderObjectDocument.h"
#include "RenderSVGModelObject.h"
#include "RenderTheme.h"
#include "StyleBorderRadius.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {
namespace Paint {

OutlinePainter::OutlinePainter(const PaintInfo& paintInfo)
    : m_paintInfo(paintInfo)
{
}

static float deviceScaleFactor(const RenderElement& renderer)
{
    return renderer.documentState().deviceScaleFactor;
}

static Color outlineColor(const RenderElement& renderer, const Style::ComputedStyle& style)
{
#if ENABLE(ADAPTIVE_DARK_MODE)
    return AXCustomColorModeController::adjustedOutlineColor(renderer, style);
#else
    UNUSED_PARAM(renderer);
    return style.visitedDependentOutlineColorApplyingColorFilter();
#endif
}

struct FocusRingRect {
    LayoutRect rect;
    CheckedPtr<const RenderBox> box; // The box whose border box this is, if any, so that the ring can follow its border-radius or border-shape.
};

void OutlinePainter::paintOutline(const RenderElement& renderer, const LayoutRect& paintRect) const
{
    if (m_paintInfo.context().paintingDisabled() || !renderer.hasOutline())
        return;

    CheckedRef styleToUse = renderer.style();
    auto hasThemedFocusRing = renderer.theme().supportsFocusRing(renderer, styleToUse.get());

    // Only paint the focus ring by hand if the theme isn't able to draw it.
    if (styleToUse->outlineStyle() == OutlineStyle::Auto && !hasThemedFocusRing) {
        LayoutRect paintRectToUse { paintRect };
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer))
            paintRectToUse = renderer.theme().adjustedPaintRect(*box, paintRectToUse);
        CheckedPtr paintContainer = m_paintInfo.paintContainer;
        auto focusRingRects = collectFocusRingRectsAndBoxes(renderer, paintRectToUse.location(), paintContainer.get());

        paintFocusRing(renderer, focusRingRects);
        return;
    }

    if (renderer.hasOutlineAnnotation() && !hasThemedFocusRing)
        addPDFURLAnnotationForLink(renderer, paintRect.location());

    auto borderStyle = toBorderStyle(styleToUse->outlineStyle());
    if (!borderStyle || *borderStyle == BorderStyle::None)
        return;

    auto usedStyle = renderer.usedStyle();
    auto outlineWidth = usedStyle.outlineWidth();
    auto outlineOffset = usedStyle.outlineOffset();

    auto outerRect = paintRect;
    outerRect.inflate(outlineOffset + outlineWidth);
    // FIXME: This prevents outlines from painting inside the object http://webkit.org/b/12042.
    if (outerRect.isEmpty())
        return;

    auto closedEdges = RectEdges<bool> { true };

    auto outlineEdgeWidths = RectEdges<LayoutUnit> { outlineWidth };
    auto outlineShape = BorderShapePainter::shapeForOffsetRect(usedStyle, paintRect, outerRect, outlineEdgeWidths, closedEdges);

    auto bleedAvoidance = BleedAvoidance::ShrinkBackground;
    auto appliedClipAlready = false;
    auto edges = borderEdgesForOutline(usedStyle, outlineColor(renderer, styleToUse), *borderStyle, deviceScaleFactor(renderer));
    auto haveAllSolidEdges = BorderPainter::decorationHasAllSolidEdges(edges);

    BorderPainter { renderer, m_paintInfo }.paintSides(outlineShape, {
        edges,
        haveAllSolidEdges,
        outlineShape.outerShapeIsRectangular(),
        outlineShape.innerShapeIsRectangular(),
        bleedAvoidance,
        closedEdges,
        appliedClipAlready,
    });
}

void OutlinePainter::paintOutline(const RenderBoxModelObject& renderer, const LayoutPoint& paintOffset) const
{
    ASSERT(renderer.hasOutline());

    CheckedRef styleToUse = renderer.style();

    if (styleToUse->outlineStyle() == OutlineStyle::Auto) {
        CheckedPtr paintContainer = m_paintInfo.paintContainer;
        auto focusRingRects = collectFocusRingRectsAndBoxes(renderer, paintOffset, paintContainer.get());

        paintFocusRing(renderer, focusRingRects);
        return;
    }

    if (renderer.hasOutlineAnnotation())
        addPDFURLAnnotationForLink(renderer, paintOffset);

    if (m_paintInfo.context().paintingDisabled() || !styleToUse->hasOutline())
        return;

    auto firstInlineBox = InlineIterator::lineLeftmostInlineBoxFor(renderer);
    if (!firstInlineBox)
        return;

    auto isHorizontalWritingMode = renderer.isHorizontalWritingMode();
    // Inline box fragments are in the coordinate system of their formatting context root.
    CheckedRef formattingContextRoot = firstInlineBox->formattingContextRoot();
    auto isFlipped = formattingContextRoot->writingMode().isBlockFlipped();
    Vector<LayoutRect> rects;
    for (auto& box : InlineIterator::inlineBoxesFor(renderer)) {
        // Start with the inline box's own rect as the base, ensuring the outline
        // covers margins, paddings and borders of nested inline boxes.
        auto inlineBoxLogicalTop = box.logicalTop();
        auto inlineBoxLogicalBottom = box.logicalBottom();
        auto baseRect = FloatRect { box.logicalLeftIgnoringInlineDirection(), inlineBoxLogicalTop, box.logicalWidth(), inlineBoxLogicalBottom - inlineBoxLogicalTop };

        if (!isHorizontalWritingMode)
            baseRect = baseRect.transposedRect();
        if (isFlipped)
            formattingContextRoot->blockStartRelativeToPhysical(baseRect);
        rects.append(LayoutRect { baseRect });

        // Collect a rect for each leaf box inside this inline box fragment,
        // so the outline hugs the actual content shape. Each rect expands
        // beyond the inline box for overflowing content.
        for (auto& leaf : box.leafDescendants()) {
            auto logicalTop = std::min(leaf.logicalTop(), inlineBoxLogicalTop);
            auto logicalBottom = std::max(leaf.logicalBottom(), inlineBoxLogicalBottom);
            if (logicalTop == inlineBoxLogicalTop && logicalBottom == inlineBoxLogicalBottom)
                continue; // Already covered by the base rect.
            auto enclosingVisualRect = FloatRect { leaf.logicalLeftIgnoringInlineDirection(), logicalTop, leaf.logicalWidth(), logicalBottom - logicalTop };

            if (!isHorizontalWritingMode)
                enclosingVisualRect = enclosingVisualRect.transposedRect();

            if (isFlipped)
                formattingContextRoot->blockStartRelativeToPhysical(enclosingVisualRect);

            rects.append(LayoutRect { enclosingVisualRect });
        }
    }
    paintOutlineWithLineRects(renderer, paintOffset, rects);
}

void OutlinePainter::paintOutlineWithLineRects(const RenderBoxModelObject& renderer, const LayoutPoint& paintOffset, const Vector<LayoutRect>& lineRects) const
{
    if (lineRects.size() == 1) {
        auto adjustedPaintRect = lineRects[0];
        adjustedPaintRect.moveBy(paintOffset);
        paintOutline(renderer, adjustedPaintRect);
        return;
    }

    auto styleToUse = CheckedRef { renderer.style() };

    auto zoom = styleToUse->usedZoomForLength();
    auto deviceScaleFactor = Paint::deviceScaleFactor(renderer);

    auto usedStyle = renderer.usedStyle();
    auto outlineOffset = usedStyle.outlineOffset<float>();
    auto outlineWidth = usedStyle.outlineWidth<float>();

    Vector<FloatRect> pixelSnappedRects;
    for (size_t index = 0; index < lineRects.size(); ++index) {
        auto rect = lineRects[index];

        rect.moveBy(paintOffset);
        rect.inflate(outlineOffset + outlineWidth / 2);
        pixelSnappedRects.append(snapRectToDevicePixels(rect, deviceScaleFactor));
    }
    auto path = pathWithShrinkWrappedRects(pixelSnappedRects, styleToUse->border().radii, outlineOffset, styleToUse->writingMode(), zoom, deviceScaleFactor);
    if (path.isEmpty()) {
        // Disjoint line spanning inline boxes.
        for (auto rect : lineRects) {
            rect.moveBy(paintOffset);
            paintOutline(renderer, rect);
        }
        return;
    }

    auto& graphicsContext = m_paintInfo.context();
    auto outlineColor = Paint::outlineColor(renderer, styleToUse);
    auto useTransparencyLayer = !outlineColor.isOpaque();
    if (useTransparencyLayer) {
        graphicsContext.beginTransparencyLayer(outlineColor.alphaAsFloat());
        outlineColor = outlineColor.opaqueColor();
    }

    graphicsContext.setStrokeColor(outlineColor);
    graphicsContext.setStrokeThickness(outlineWidth);
    graphicsContext.setStrokeStyle(StrokeStyle::SolidStroke);
    graphicsContext.strokePath(path);

    if (useTransparencyLayer)
        graphicsContext.endTransparencyLayer();
}

NODELETE static bool usePlatformFocusRingColorForOutlineStyleAuto()
{
#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    return true;
#else
    return false;
#endif
}

NODELETE static bool useShrinkWrappedFocusRingForOutlineStyleAuto()
{
#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    return true;
#else
    return false;
#endif
}

static void drawFocusRing(GraphicsContext& context, const Path& path, const UsedStyle& usedStyle, const Color& color)
{
    context.drawFocusRing(path, usedStyle.outlineWidth<float>(), color, usedStyle.computedStyle().usedZoom());
}

static void drawFocusRing(GraphicsContext& context, Vector<FloatRect> rects, const UsedStyle& usedStyle, const Color& color)
{
    context.drawFocusRing(rects, usedStyle.outlineWidth<float>(), color, usedStyle.computedStyle().usedZoom());
}

void OutlinePainter::paintFocusRing(const RenderElement& renderer, const Vector<FocusRingRect>& focusRingRectsAndBoxes) const
{
    auto focusRingRects = focusRingRectsAndBoxes.map([](auto& entry) {
        return entry.rect;
    });

    CheckedRef style = renderer.style();

    ASSERT(style->outlineStyle() == OutlineStyle::Auto);

    auto deviceScaleFactor = Paint::deviceScaleFactor(renderer);
    auto zoom = style->usedZoomForLength();

    auto usedStyle = renderer.usedStyle();
    auto outlineOffset = usedStyle.outlineOffset<float>();

    Vector<FloatRect> pixelSnappedFocusRingRects;
    for (auto rect : focusRingRects) {
        rect.inflate(outlineOffset);
        pixelSnappedFocusRingRects.append(snapRectToDevicePixels(rect, deviceScaleFactor));
    }
    auto styleOptions = renderer.styleColorOptions(StyleColorOptionsPurpose::Rendering);
    styleOptions.add(StyleColorOptions::UseSystemAppearance);
    auto focusRingColor = usePlatformFocusRingColorForOutlineStyleAuto() ? RenderTheme::singleton().focusRingColor(styleOptions) : style->visitedDependentOutlineColorApplyingColorFilter();

    if (!useShrinkWrappedFocusRingForOutlineStyleAuto() || !usedStyle.hasBorderRadiusOrBorderShape()) {
        drawFocusRing(m_paintInfo.context(), pixelSnappedFocusRingRects, usedStyle, focusRingColor);
        return;
    }

    // When all focus ring rects are contained within the first rect (the
    // element's own rect for block elements with children), use BorderShapePainter
    // for correct radii computation. pathWithShrinkWrappedRects resolves radii
    // against the already-inflated rect then further adjusts them via
    // adjustedRadiiForHuggingCurve, producing incorrect rounding.
    auto canUseBorderShape = [&] {
        if (focusRingRects.isEmpty())
            return false;
        for (size_t i = 1; i < focusRingRects.size(); ++i) {
            if (!focusRingRects[0].contains(focusRingRects[i]))
                return false;
        }
        return true;
    }();

    auto pathForFocusRing = [&] -> Path {
        // The first rect is the element's own rect for block elements. Follow the outline of its shape, which also gives the right
        // rounding for border-radius, since pathWithShrinkWrappedRects resolves radii against the already-inflated rect.
        bool followsElementShape = canUseBorderShape || (style->hasBorderShape() && is<RenderBox>(renderer) && !focusRingRects.isEmpty());
        if (followsElementShape) {
            auto borderRect = focusRingRects[0];
            auto outlineRect = borderRect;
            outlineRect.inflate(LayoutUnit(outlineOffset));
            auto outlineShape = BorderShapePainter::shapeForOffsetRect(usedStyle, borderRect, outlineRect, RectEdges<LayoutUnit> { }, RectEdges<bool> { true });
            auto path = outlineShape.pathForOuterShape(deviceScaleFactor);
            if (canUseBorderShape)
                return path;

            // Add the rects outside the element's rect, such as overflowing children, to the shape.
            for (size_t i = 1; i < pixelSnappedFocusRingRects.size(); ++i) {
                Path rectPath;
                if (CheckedPtr box = focusRingRectsAndBoxes[i].box) {
                    // Follow the border-radius or border-shape of the box.
                    auto boxRect = focusRingRects[i];
                    auto boxOutlineRect = boxRect;
                    boxOutlineRect.inflate(LayoutUnit(outlineOffset));
                    rectPath = BorderShapePainter::shapeForOffsetRect(box->usedStyle(), boxRect, boxOutlineRect, RectEdges<LayoutUnit> { }, RectEdges<bool> { true }).pathForOuterShape(deviceScaleFactor);
                } else
                    rectPath.addRect(pixelSnappedFocusRingRects[i]);
                auto combinedPath = path.combinedWith(rectPath, PathBooleanOperation::Union);
                if (!combinedPath)
                    return { }; // FIXME: This doesn't follow the shape on platforms which can't combine paths.
                path = WTF::move(*combinedPath);
            }
            return path;
        }

        // A border-shape ignores border-radius, so there are no radii to shrink-wrap with.
        if (style->hasBorderShape())
            return { };

        // Multi-rect (inline spanning lines): shrink-wrap path.
        return pathWithShrinkWrappedRects(pixelSnappedFocusRingRects, style->border().radii, outlineOffset, style->writingMode(), zoom, deviceScaleFactor);
    };

    auto path = pathForFocusRing();
    if (path.isEmpty()) {
        for (auto rect : pixelSnappedFocusRingRects)
            path.addRect(rect);
    }
    drawFocusRing(m_paintInfo.context(), path, usedStyle, focusRingColor);
}

Vector<LayoutRect> OutlinePainter::collectFocusRingRects(const RenderElement& renderer, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    return collectFocusRingRectsAndBoxes(renderer, additionalOffset, paintContainer).map([](auto& entry) {
        return entry.rect;
    });
}

Vector<FocusRingRect> OutlinePainter::collectFocusRingRectsAndBoxes(const RenderElement& renderer, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    Vector<FocusRingRect> rects;
    collectFocusRingRects(renderer, rects, additionalOffset, paintContainer);
    return rects;
}

static void appendIfNotEmpty(Vector<FocusRingRect>& rects, LayoutRect&& rect, const RenderBox* box = nullptr)
{
    if (rect.isEmpty())
        return;
    rects.append({ rect, box });
}

void OutlinePainter::collectFocusRingRects(const RenderElement& renderer, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    if (CheckedPtr svgRenderer = dynamicDowncast<RenderSVGModelObject>(renderer)) {
        Vector<LayoutRect> svgRects;
        svgRenderer->addFocusRingRects(svgRects, additionalOffset, paintContainer);
        for (auto& rect : svgRects)
            rects.append({ rect, nullptr });
        return;
    }
    if (CheckedPtr svgRenderer = dynamicDowncast<LegacyRenderSVGModelObject>(renderer)) {
        Vector<LayoutRect> svgRects;
        svgRenderer->addFocusRingRects(svgRects, additionalOffset, paintContainer);
        for (auto& rect : svgRects)
            rects.append({ rect, nullptr });
        return;
    }
    if (renderer.isInlineBox()) {
        collectFocusRingRectsForInline(downcast<RenderBoxModelObject>(renderer), rects, additionalOffset, paintContainer);
        return;
    }
    if (CheckedPtr listBox = dynamicDowncast<RenderListBox>(renderer)) {
        if (collectFocusRingRectsForListBox(*listBox, rects, additionalOffset, paintContainer))
            return;
    }
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(renderer)) {
        if (collectFocusRingRectsForBlock(*block, rects, additionalOffset, paintContainer))
            return;
    }
    if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer))
        appendIfNotEmpty(rects, { additionalOffset, box->borderBoxSize() }, box.get());
}

bool OutlinePainter::collectFocusRingRectsForListBox(const RenderListBox& renderer, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject*)
{
    if (!renderer.selectElement().allowsNonContiguousSelection())
        return false;

    CheckedRef selectElement = renderer.selectElement();

    // Focus the last selected item.
    int selectedItem = selectElement->activeSelectionEndListIndex();
    if (selectedItem >= 0) {
        rects.append({ snappedIntRect(renderer.itemBoundingBoxRect(additionalOffset, selectedItem)), nullptr });
        return true;
    }

    // No selected items, find the first non-disabled item.
    int indexOfFirstEnabledOption = 0;
    for (RefPtr item : selectElement->listItems()) {
        if (is<HTMLOptionElement>(item) && !item->isDisabledFormControl()) {
            selectElement->setActiveSelectionEndIndex(indexOfFirstEnabledOption);
            rects.append({ renderer.itemBoundingBoxRect(additionalOffset, indexOfFirstEnabledOption), nullptr });
            return true;
        }
        indexOfFirstEnabledOption++;
    }
    return true;
}

void OutlinePainter::collectFocusRingRectsForInline(const RenderBoxModelObject& renderer, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    for (auto rect : renderer.localBorderBoxRects()) {
        if (rect.isEmpty())
            continue;
        auto adjustedRect = LayoutRect { rect };
        adjustedRect.moveBy(additionalOffset);
        rects.append({ adjustedRect, nullptr });
    }

    for (CheckedRef child : childrenOfType<RenderBoxModelObject>(renderer)) {
        if (child->isOutsideListMarker())
            continue;
        FloatPoint pos(additionalOffset);
        // FIXME: This doesn't work correctly with transforms.
        if (child->hasLayer())
            pos = child->localToContainerPoint(FloatPoint(), paintContainer);
        else if (CheckedPtr box = dynamicDowncast<RenderBox>(child))
            pos.move(box->locationOffset());
        collectFocusRingRects(child, rects, flooredIntPoint(pos), paintContainer);
    }
}

bool OutlinePainter::collectFocusRingRectsForBlock(const RenderBlock& renderer, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    if (renderer.isRenderTextControl())
        return false;

    if (renderer.borderBoxWidth() && renderer.borderBoxHeight())
        rects.append({ LayoutRect(additionalOffset, renderer.borderBoxSize()), static_cast<const RenderBox*>(&renderer) });

    // Table rows share coordinate space with cells; don't recurse into cells
    // as their bounds may extend beyond the row (e.g. rowspan).
    if (renderer.isRenderTableRow())
        return true;

    if (!renderer.hasNonVisibleOverflow() && !renderer.hasControlClip()) {
        if (renderer.childrenInline() && is<RenderBlockFlow>(renderer))
            collectFocusRingRectsForInlineChildren(downcast<RenderBlockFlow>(renderer), rects, additionalOffset, paintContainer);

        for (CheckedRef box : childrenOfType<RenderBox>(renderer))
            collectFocusRingRectsForChildBox(box, rects, additionalOffset, paintContainer);
    }

    return true;
}

void OutlinePainter::collectFocusRingRectsForChildBox(const RenderBox& box, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    if (box.style().pseudoElementType() || box.isOutOfFlowPositioned())
        return;

    FloatPoint pos;
    // FIXME: This doesn't work correctly with transforms.
    if (box.layer())
        pos = box.localToContainerPoint(FloatPoint(), paintContainer);
    else
        pos = FloatPoint(additionalOffset.x() + box.x(), additionalOffset.y() + box.y());
    collectFocusRingRects(box, rects, flooredLayoutPoint(pos), paintContainer);
}

void OutlinePainter::collectFocusRingRectsForInlineChildren(const RenderBlockFlow& renderer, Vector<FocusRingRect>& rects, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer)
{
    ASSERT(renderer.childrenInline());

    bool hasBlockContent = false;

    for (auto& box : InlineIterator::rootInlineBoxesFor(renderer)) {
        auto lineBox = box.lineBox();
        if (lineBox.hasBlockContent()) {
            hasBlockContent = true;
            continue;
        }
        // FIXME: This is mixing physical and logical coordinates.
        auto blockStartRelativePhysicalRect = box.blockStartRelativePhysicalRect();
        auto top = std::max(lineBox.contentLogicalTop(), blockStartRelativePhysicalRect.y());
        auto bottom = std::min(lineBox.contentLogicalBottom(), blockStartRelativePhysicalRect.maxY());
        auto rect = LayoutRect { LayoutUnit { additionalOffset.x() + blockStartRelativePhysicalRect.x() }
            , additionalOffset.y() + top
            , LayoutUnit { blockStartRelativePhysicalRect.width() }
            , bottom - top };
        appendIfNotEmpty(rects, WTF::move(rect));
    }

    if (hasBlockContent) {
        for (auto& line : InlineIterator::lineBoxesFor(renderer)) {
            auto blockLevelBox = line.blockLevelBox();
            if (!blockLevelBox)
                continue;
            CheckedRef renderBox = downcast<RenderBox>(blockLevelBox->renderer());
            collectFocusRingRectsForChildBox(renderBox, rects, additionalOffset, paintContainer);
        }
    }
}

NODELETE static std::pair<FloatPoint, FloatPoint> startAndEndPointsForCorner(const FloatPointGraph::Edge& fromEdge, const FloatPointGraph::Edge& toEdge, const FloatSize& radius)
{
    FloatSize fromEdgeVector = *fromEdge.second - *fromEdge.first;
    FloatSize toEdgeVector = *toEdge.second - *toEdge.first;

    FloatPoint fromEdgeNorm = toFloatPoint(fromEdgeVector);
    fromEdgeNorm.normalize();
    FloatSize fromOffset = FloatSize(radius.width() * fromEdgeNorm.x(), radius.height() * fromEdgeNorm.y());
    FloatPoint startPoint = *fromEdge.second - fromOffset;

    FloatPoint toEdgeNorm = toFloatPoint(toEdgeVector);
    toEdgeNorm.normalize();
    FloatSize toOffset = FloatSize(radius.width() * toEdgeNorm.x(), radius.height() * toEdgeNorm.y());
    FloatPoint endPoint = *toEdge.first + toOffset;
    return std::make_pair(startPoint, endPoint);
}

enum class PainterCornerType : uint8_t { TopLeft, TopRight, BottomRight, BottomLeft, Other };

NODELETE static PainterCornerType cornerType(const FloatPointGraph::Edge& fromEdge, const FloatPointGraph::Edge& toEdge)
{
    auto fromEdgeVector = *fromEdge.second - *fromEdge.first;
    auto toEdgeVector = *toEdge.second - *toEdge.first;

    if (fromEdgeVector.height() < 0 && toEdgeVector.width() > 0)
        return PainterCornerType::TopLeft;
    if (fromEdgeVector.width() > 0 && toEdgeVector.height() > 0)
        return PainterCornerType::TopRight;
    if (fromEdgeVector.height() > 0 && toEdgeVector.width() < 0)
        return PainterCornerType::BottomRight;
    if (fromEdgeVector.width() < 0 && toEdgeVector.height() < 0)
        return PainterCornerType::BottomLeft;
    return PainterCornerType::Other;
}

NODELETE static PainterCornerType cornerTypeForMultiline(const FloatPointGraph::Edge& fromEdge, const FloatPointGraph::Edge& toEdge, std::span<const FloatPoint> corners)
{
    auto corner = cornerType(fromEdge, toEdge);
    if (corner == PainterCornerType::TopLeft && corners[0] == *fromEdge.second)
        return corner;
    if (corner == PainterCornerType::TopRight && corners[1] == *fromEdge.second)
        return corner;
    if (corner == PainterCornerType::BottomRight && corners[2] == *fromEdge.second)
        return corner;
    if (corner == PainterCornerType::BottomLeft && corners[3] == *fromEdge.second)
        return corner;
    return PainterCornerType::Other;
}

NODELETE static std::pair<FloatPoint, FloatPoint> controlPointsForBezierCurve(PainterCornerType cornerType, const FloatPointGraph::Edge& fromEdge, const FloatPointGraph::Edge& toEdge, const FloatSize& radius)
{
    FloatPoint cp1;
    FloatPoint cp2;
    switch (cornerType) {
    case PainterCornerType::TopLeft: {
        cp1 = FloatPoint(fromEdge.second->x(), fromEdge.second->y() + radius.height() * Path::circleControlPoint());
        cp2 = FloatPoint(toEdge.first->x() + radius.width() * Path::circleControlPoint(), toEdge.first->y());
        break;
    }
    case PainterCornerType::TopRight: {
        cp1 = FloatPoint(fromEdge.second->x() - radius.width() * Path::circleControlPoint(), fromEdge.second->y());
        cp2 = FloatPoint(toEdge.first->x(), toEdge.first->y() + radius.height() * Path::circleControlPoint());
        break;
    }
    case PainterCornerType::BottomRight: {
        cp1 = FloatPoint(fromEdge.second->x(), fromEdge.second->y() - radius.height() * Path::circleControlPoint());
        cp2 = FloatPoint(toEdge.first->x() - radius.width() * Path::circleControlPoint(), toEdge.first->y());
        break;
    }
    case PainterCornerType::BottomLeft: {
        cp1 = FloatPoint(fromEdge.second->x() + radius.width() * Path::circleControlPoint(), fromEdge.second->y());
        cp2 = FloatPoint(toEdge.first->x(), toEdge.first->y() - radius.height() * Path::circleControlPoint());
        break;
    }
    case PainterCornerType::Other: {
        ASSERT_NOT_REACHED();
        break;
    }
    }
    return std::make_pair(cp1, cp2);
}

static CornerRadii adjustedRadiiForHuggingCurve(const CornerRadii& inputRadii, float outlineOffset)
{
    // This adjusts the radius so that it follows the border curve even when offset is present.
    auto adjustedRadius = [outlineOffset](const FloatSize& radius) {
        FloatSize expandSize;
        if (radius.width() > outlineOffset)
            expandSize.setWidth(std::min(outlineOffset, radius.width() - outlineOffset));
        if (radius.height() > outlineOffset)
            expandSize.setHeight(std::min(outlineOffset, radius.height() - outlineOffset));
        FloatSize adjustedRadius = radius;
        adjustedRadius.expand(expandSize.width(), expandSize.height());
        // Do not go to negative radius.
        return adjustedRadius.expandedTo(FloatSize(0, 0));
    };

    return {
        adjustedRadius(inputRadii.topLeft()),
        adjustedRadius(inputRadii.topRight()),
        adjustedRadius(inputRadii.bottomLeft()),
        adjustedRadius(inputRadii.bottomRight()),
    };
}

NODELETE static std::optional<FloatRect> rectFromPolygon(const FloatPointGraph::Polygon& poly)
{
    if (poly.size() != 4)
        return std::optional<FloatRect>();

    std::optional<FloatPoint> topLeft;
    std::optional<FloatPoint> bottomRight;
    for (unsigned i = 0; i < poly.size(); ++i) {
        const auto& toEdge = poly[i];
        const auto& fromEdge = (i > 0) ? poly[i - 1] : poly[poly.size() - 1];
        auto corner = cornerType(fromEdge, toEdge);
        if (corner == PainterCornerType::TopLeft) {
            ASSERT(!topLeft);
            topLeft = *fromEdge.second;
        } else if (corner == PainterCornerType::BottomRight) {
            ASSERT(!bottomRight);
            bottomRight = *fromEdge.second;
        }
    }
    if (!topLeft || !bottomRight)
        return std::optional<FloatRect>();
    return FloatRect(topLeft.value(), bottomRight.value());
}

Path OutlinePainter::pathWithShrinkWrappedRects(const Vector<FloatRect>& rects, const Style::BorderRadius& radii, float outlineOffset, WritingMode writingMode, Style::ZoomFactor zoom, float deviceScaleFactor)
{
    auto roundedRect = [radii, outlineOffset, zoom, deviceScaleFactor](const FloatRect& rect) {
        auto adjustedRadii = adjustedRadiiForHuggingCurve(Style::evaluate<CornerRadii>(radii, rect.size(), zoom), outlineOffset);
        adjustedRadii.scale(calcBorderRadiiConstraintScaleFor(rect, adjustedRadii));

        LayoutRoundedRect roundedRect(
            LayoutRect(rect),
            LayoutRoundedRect::Radii(
                LayoutSize(adjustedRadii.topLeft()),
                LayoutSize(adjustedRadii.topRight()),
                LayoutSize(adjustedRadii.bottomLeft()),
                LayoutSize(adjustedRadii.bottomRight())
            )
        );
        Path path;
        path.addRoundedRect(roundedRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor));
        return path;
    };

    if (rects.size() == 1)
        return roundedRect(rects.at(0));

    auto [graph, polys] = FloatPointGraph::polygonsForRect(rects);

    // Fall back to corner painting with no radius for empty and disjoint rectangles.
    if (!polys.size() || polys.size() > 1)
        return Path();
    const auto& poly = polys.at(0);
    // Fast path when poly has one rect only.
    std::optional<FloatRect> rect = rectFromPolygon(poly);
    if (rect)
        return roundedRect(rect.value());

    Path path;
    // Multiline outline needs to match multiline border painting. Only first and last lines are getting rounded borders.
    auto isLeftToRight = writingMode.isBidiLTR();
    auto firstLineRect = isLeftToRight ? rects.at(0) : rects.at(rects.size() - 1);
    auto lastLineRect = isLeftToRight ? rects.at(rects.size() - 1) : rects.at(0);
    // Adjust radius so that it matches the box border.
    auto firstLineRadii = Style::evaluate<CornerRadii>(radii, firstLineRect.size(), zoom);
    auto lastLineRadii = Style::evaluate<CornerRadii>(radii, lastLineRect.size(), zoom);
    firstLineRadii.scale(calcBorderRadiiConstraintScaleFor(firstLineRect, firstLineRadii));
    lastLineRadii.scale(calcBorderRadiiConstraintScaleFor(lastLineRect, lastLineRadii));

    // physical topLeft/topRight/bottomRight/bottomLeft
    auto isHorizontal = writingMode.isHorizontal();
    auto corners = Vector<FloatPoint>::from(
        firstLineRect.minXMinYCorner(),
        isHorizontal ? lastLineRect.maxXMinYCorner() : firstLineRect.maxXMinYCorner(),
        lastLineRect.maxXMaxYCorner(),
        isHorizontal ? firstLineRect.minXMaxYCorner() : lastLineRect.minXMaxYCorner()
    );

    for (unsigned i = 0; i < poly.size(); ++i) {
        auto moveOrAddLineTo = [i, &path](const FloatPoint& startPoint) {
            if (!i)
                path.moveTo(startPoint);
            else
                path.addLineTo(startPoint);
        };
        const auto& toEdge = poly[i];
        const auto& fromEdge = (i > 0) ? poly[i - 1] : poly[poly.size() - 1];
        FloatSize radius;
        auto corner = cornerTypeForMultiline(fromEdge, toEdge, corners);
        switch (corner) {
        case PainterCornerType::TopLeft:
            radius = firstLineRadii.topLeft();
            break;
        case PainterCornerType::TopRight:
            radius = lastLineRadii.topRight();
            break;
        case PainterCornerType::BottomRight:
            radius = lastLineRadii.bottomRight();
            break;
        case PainterCornerType::BottomLeft:
            radius = firstLineRadii.bottomLeft();
            break;
        case PainterCornerType::Other:
            // Do not apply border radius on corners that normal border painting skips. (multiline content)
            moveOrAddLineTo(*fromEdge.second);
            continue;
        }
        auto [startPoint, endPoint] = startAndEndPointsForCorner(fromEdge, toEdge, radius);
        moveOrAddLineTo(startPoint);

        auto [cp1, cp2] = controlPointsForBezierCurve(corner, fromEdge, toEdge, radius);
        path.addBezierCurveTo(cp1, cp2, endPoint);
    }
    path.closeSubpath();
    return path;
}

void OutlinePainter::addPDFURLAnnotationForLink(const RenderElement& renderer, const LayoutPoint& paintOffset) const
{
    Ref element = *renderer.element();
    ASSERT(element->isLink());

    CheckedPtr paintContainer = m_paintInfo.paintContainer;
    auto focusRingRects = collectFocusRingRects(renderer, paintOffset, paintContainer.get());
    LayoutRect urlRect = unionRect(focusRingRects);

    if (urlRect.isEmpty())
        return;

    auto href = element->getAttribute(HTMLNames::hrefAttr);
    if (href.isNull())
        return;

    if (m_paintInfo.context().supportsInternalLinks()) {
        String outAnchorName;
        RefPtr linkTarget = element->findAnchorElementForLink(outAnchorName);
        if (linkTarget) {
            m_paintInfo.context().setDestinationForRect(outAnchorName, urlRect);
            return;
        }
    }
    m_paintInfo.context().setURLForRect(protect(element->document())->encodingParseURL(href), urlRect);
}

} // namespace Paint
} // namespace WebCore
