/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include "config.h"
#include "BorderShapePainter.h"

#include "AffineTransform.h"
#include "BorderData.h"
#include "BoxSides.h"
#include "CornerShapeUtilities.h"
#include "FloatRoundedRect.h"
#include "GraphicsContext.h"
#include "HitTestLocation.h"
#include "LayoutRect.h"
#include "LayoutRoundedRect.h"
#include "Path.h"
#include "PathOperation.h"
#include "PathUtilities.h"
#include "StyleBorderShape.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "UsedStyle.h"
#include <cmath>

namespace WebCore {
namespace Paint {

NODELETE static void zeroRadiiForOpenEdges(LayoutRoundedRectRadii& radii, RectEdges<bool> closedEdges)
{
    if (!closedEdges.top()) {
        radii.setTopLeft({ });
        radii.setTopRight({ });
    }
    if (!closedEdges.right()) {
        radii.setTopRight({ });
        radii.setBottomRight({ });
    }
    if (!closedEdges.bottom()) {
        radii.setBottomRight({ });
        radii.setBottomLeft({ });
    }
    if (!closedEdges.left()) {
        radii.setBottomLeft({ });
        radii.setTopLeft({ });
    }
}

NODELETE static RectEdges<LayoutUnit> applyClosedEdges(const RectEdges<LayoutUnit>& widths, RectEdges<bool> closedEdges)
{
    return {
        LayoutUnit(closedEdges.top() ? widths.top() : 0_lu),
        LayoutUnit(closedEdges.right() ? widths.right() : 0_lu),
        LayoutUnit(closedEdges.bottom() ? widths.bottom() : 0_lu),
        LayoutUnit(closedEdges.left() ? widths.left() : 0_lu),
    };
}

NODELETE static RectCorners<float> cornerCurvaturesFromStyle(const Style::ComputedStyle& style)
{
    auto& border = style.border();
    return {
        static_cast<float>(border.topLeftCornerShape().superellipse->value),
        static_cast<float>(border.topRightCornerShape().superellipse->value),
        static_cast<float>(border.bottomLeftCornerShape().superellipse->value),
        static_cast<float>(border.bottomRightCornerShape().superellipse->value)
    };
}

static void buildCornerInputs(const FloatRoundedRect&, const RectCorners<float>&,
    double leftWidth, double topWidth, double rightWidth, double bottomWidth, RectCorners<CornerInput>&);

float BorderShapePainter::constrainedRadiiScale(const LayoutRect& borderRect, const LayoutRoundedRectRadii& radii, const RectCorners<float>& cornerCurvatures)
{
    auto adjacent = calcBorderRadiiConstraintScaleFor(borderRect, radii);

    RectCorners<CornerInput> cornerRects;
    buildCornerInputs(FloatRoundedRect { LayoutRoundedRect { borderRect, radii } }, cornerCurvatures, 0, 0, 0, 0, cornerRects);
    auto opposite = static_cast<float>(oppositeCornerScaleFactor(cornerRects));

    return std::min(adjacent, opposite);
}

BorderShapePainter BorderShapePainter::shapeForBorderRect(const UsedStyle& usedStyle, const LayoutRect& borderRect, RectEdges<bool> closedEdges)
{
    return shapeForBorderRect(usedStyle, borderRect, usedStyle.borderWidths(), closedEdges);
}

BorderShapePainter BorderShapePainter::shapeForBorderRect(const UsedStyle& usedStyle, const LayoutRect& borderRect, const RectEdges<LayoutUnit>& overrideBorderWidths, RectEdges<bool> closedEdges)
{
    auto usedBorderWidths = applyClosedEdges(overrideBorderWidths, closedEdges);

    // border-radius is ignored, and so is corner-shape, when border-shape is not none (see UsedStyle::hasBorderRadius()).
    if (usedStyle.hasBorderRadius()) {
        auto radii = usedStyle.borderRadii(borderRect.size());
        auto cornerCurvatures = cornerCurvaturesFromStyle(usedStyle.computedStyle());
        radii.scale(constrainedRadiiScale(borderRect, radii, cornerCurvatures));
        zeroRadiiForOpenEdges(radii, closedEdges);

        if (!radii.areRenderableInRect(borderRect))
            radii.makeRenderableInRect(borderRect);

        auto shape = BorderShapePainter { borderRect, usedBorderWidths, radii, cornerCurvatures };
        shape.applyBorderShapeStyle(usedStyle);
        return shape;
    }

    auto shape = BorderShapePainter { borderRect, usedBorderWidths };
    shape.applyBorderShapeStyle(usedStyle);
    return shape;
}

BorderShapePainter BorderShapePainter::shapeForOffsetRect(const UsedStyle& usedStyle, const LayoutRect& borderRect, const LayoutRect& offsetRect, const RectEdges<LayoutUnit>& edgeWidths, RectEdges<bool> closedEdges)
{
    auto usedEdgeWidths = applyClosedEdges(edgeWidths, closedEdges);

    if (usedStyle.hasBorderShape()) {
        // The edges are derived by offsetting the outer edge of the border-shape, rather than resolving the shape against the offset rect,
        // so that the offset is the same all around the shape.
        auto shape = BorderShapePainter { offsetRect, usedEdgeWidths };
        shape.applyBorderShapeStyle(usedStyle);

        auto referenceBorderWidths = applyClosedEdges(usedStyle.borderWidths(), closedEdges);
        BorderShapeReference reference { borderRect, computeInnerEdgeRoundedRect(LayoutRoundedRect { borderRect }, referenceBorderWidths).rect(), referenceBorderWidths, shape.m_margins, shape.m_padding };

        auto offsetDistance = [&] {
            auto leftDelta = borderRect.x() - offsetRect.x();
            auto topDelta = borderRect.y() - offsetRect.y();
            auto rightDelta = offsetRect.maxX() - borderRect.maxX();
            auto bottomDelta = offsetRect.maxY() - borderRect.maxY();
            return (leftDelta + topDelta + rightDelta + bottomDelta).toFloat() / 4;
        }();
        float edgeWidth = std::max({ usedEdgeWidths.top(), usedEdgeWidths.right(), usedEdgeWidths.bottom(), usedEdgeWidths.left() }).toFloat();
        shape.m_offsetFromBorderShape = OffsetFromBorderShape { WTF::move(reference), offsetDistance, offsetDistance - edgeWidth };
        return shape;
    }

    if (usedStyle.hasBorderRadius()) {
        auto radii = usedStyle.borderRadii(borderRect.size());
        // Copy the unmodified border-box radii for the offset reference, before we expand them for the offset rect.
        auto referenceRadii = radii;

        auto leftDelta = borderRect.x() - offsetRect.x();
        auto topDelta = borderRect.y() - offsetRect.y();
        auto rightDelta = offsetRect.maxX() - borderRect.maxX();
        auto bottomDelta = offsetRect.maxY() - borderRect.maxY();

        radii.expand(topDelta, bottomDelta, leftDelta, rightDelta);
        zeroRadiiForOpenEdges(radii, closedEdges);

        if (!radii.areRenderableInRect(offsetRect))
            radii.makeRenderableInRect(offsetRect);

        auto shape = BorderShapePainter { offsetRect, usedEdgeWidths, radii, cornerCurvaturesFromStyle(usedStyle.computedStyle()) };

        // Always record the border-box shape for offset shapes: corners with no radius to expand or inset (bevel,
        // notch, square) are rebuilt by offsetting this reference curve to the moved rect
        referenceRadii.scale(calcBorderRadiiConstraintScaleFor(borderRect, referenceRadii));
        zeroRadiiForOpenEdges(referenceRadii, closedEdges);
        if (!referenceRadii.areRenderableInRect(borderRect))
            referenceRadii.makeRenderableInRect(borderRect);
        shape.m_offsetReferenceRect = LayoutRoundedRect { borderRect, referenceRadii };

        return shape;
    }

    return BorderShapePainter { offsetRect, usedEdgeWidths };
}

BorderShapePainter::BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths)
    : m_borderRect(borderRect)
    , m_innerEdgeRect(computeInnerEdgeRoundedRect(m_borderRect, borderWidths))
    , m_borderWidths(borderWidths)
{
}

BorderShapePainter::BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths, const LayoutRoundedRectRadii& radii)
    : m_borderRect(borderRect, radii)
    , m_innerEdgeRect(computeInnerEdgeRoundedRect(m_borderRect, borderWidths))
    , m_borderWidths(borderWidths)
{
    // The caller should have adjusted the radii already.
    ASSERT(m_borderRect.isRenderable());
}

BorderShapePainter::BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths, const LayoutRoundedRectRadii& radii, const RectCorners<float>& cornerCurvatures)
    : m_borderRect(borderRect, radii)
    , m_innerEdgeRect(computeInnerEdgeRoundedRect(m_borderRect, borderWidths))
    , m_borderWidths(borderWidths)
    , m_cornerCurvatures(cornerCurvatures)
{
    // The caller should have adjusted the radii already.
    ASSERT(m_borderRect.isRenderable());
}

void BorderShapePainter::setBorderShapePathOperations(RefPtr<PathOperation>&& outer, RefPtr<PathOperation>&& inner, Style::ZoomFactor zoom)
{
    m_outerPathOperation = WTF::move(outer);
    m_innerPathOperation = WTF::move(inner);
    m_zoom = zoom;
    m_strokeAreaCache = std::nullopt;
}

void BorderShapePainter::copyBorderShapeFrom(const BorderShapePainter& other)
{
    setBorderShapePathOperations(RefPtr { other.m_outerPathOperation }, RefPtr { other.m_innerPathOperation }, other.m_zoom);
    m_relevantSideForBorderShape = other.m_relevantSideForBorderShape;
}

// https://drafts.csswg.org/css-borders-4/#border-shape-relevant-side
static BoxSide relevantSideForBorderShape(const Style::ComputedStyle& style)
{
    auto borderStyles = style.border().styles();

    for (auto logicalSide : { LogicalBoxSide::BlockStart, LogicalBoxSide::InlineStart, LogicalBoxSide::BlockEnd, LogicalBoxSide::InlineEnd }) {
        auto side = mapSideLogicalToPhysical(style.writingMode(), logicalSide);
        if (static_cast<BorderStyle>(borderStyles.at(side)) != BorderStyle::None)
            return side;
    }

    return mapSideLogicalToPhysical(style.writingMode(), LogicalBoxSide::BlockStart);
}

void BorderShapePainter::applyBorderShapeStyle(const UsedStyle& usedStyle)
{
    auto& style = usedStyle.computedStyle();
    auto& borderShape = style.borderShape();
    if (borderShape.isNone())
        return;

    setBorderShapePathOperations(borderShape.outerOperation(), borderShape.innerOperation(), style.usedZoomForLength());
    m_relevantSideForBorderShape = relevantSideForBorderShape(style);

    auto reference = ReferenceSize::ContainingBlockLogicalWidth;
    m_margins = {
        usedStyle.marginTop(reference).valueOrZero(),
        usedStyle.marginRight(reference).valueOrZero(),
        usedStyle.marginBottom(reference).valueOrZero(),
        usedStyle.marginLeft(reference).valueOrZero()
    };
    m_padding = {
        usedStyle.paddingTop(reference),
        usedStyle.paddingRight(reference),
        usedStyle.paddingBottom(reference),
        usedStyle.paddingLeft(reference)
    };
}

BorderShapePainter BorderShapePainter::shapeWithBorderWidths(const RectEdges<LayoutUnit>& borderWidths) const
{
    auto shape = BorderShapePainter(m_borderRect.rect(), borderWidths, m_borderRect.radii(), m_cornerCurvatures);
    shape.m_offsetReferenceRect = m_offsetReferenceRect;
    shape.copyBorderShapeFrom(*this);
    shape.m_offsetFromBorderShape = m_offsetFromBorderShape;
    shape.m_innerEdgeOffset = m_innerEdgeOffset;
    return shape;
}

LayoutRoundedRect BorderShapePainter::deprecatedRoundedRect() const
{
    return m_borderRect;
}

LayoutRoundedRect BorderShapePainter::deprecatedInnerRoundedRect() const
{
    return m_innerEdgeRect;
}

FloatRoundedRect BorderShapePainter::deprecatedPixelSnappedRoundedRect(float deviceScaleFactor) const
{
    return m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
}

FloatRoundedRect BorderShapePainter::deprecatedPixelSnappedInnerRoundedRect(float deviceScaleFactor) const
{
    return m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
}

FloatRect BorderShapePainter::snappedOuterRect(float deviceScaleFactor) const
{
    return snapRectToDevicePixels(m_borderRect.rect(), deviceScaleFactor);
}

FloatRect BorderShapePainter::outerShapeBounds(float deviceScaleFactor) const
{
    if (requiresPathBasedRendering())
        return pathForOuterShape(deviceScaleFactor).fastBoundingRect();

    return snappedOuterRect(deviceScaleFactor);
}

FloatRect BorderShapePainter::innerShapeBounds(float deviceScaleFactor) const
{
    if (requiresPathBasedRendering())
        return pathForInnerShape(deviceScaleFactor).fastBoundingRect();

    return snappedInnerRect(deviceScaleFactor);
}

FloatRect BorderShapePainter::snappedInnerRect(float deviceScaleFactor) const
{
    return snapRectToDevicePixels(innerEdgeRect(), deviceScaleFactor);
}

bool BorderShapePainter::innerShapeContains(const LayoutRect& rect) const
{
    // FIXME: Test containment in the border-shape path.
    if (requiresPathBasedRendering())
        return false;

    return m_innerEdgeRect.contains(rect);
}

bool BorderShapePainter::outerShapeContains(const LayoutRect& rect) const
{
    // FIXME: Test containment in the border-shape path.
    if (requiresPathBasedRendering())
        return false;

    return m_borderRect.contains(rect);
}

bool BorderShapePainter::shapeIntersectsHitTestLocation(const HitTestLocation& hitTestLocation, float deviceScaleFactor) const
{
    // FIXME: This needs to handle area hit-testing
    if (!requiresPathBasedRendering() && !hasNonRoundCornerShape())
        return hitTestLocation.intersects(m_borderRect);

    // Corner shapes stay within the border rect, but a border-shape path can extend outside of it, and those parts are hit-testable.
    if (!requiresPathBasedRendering() && !hitTestLocation.intersects(snappedOuterRect(deviceScaleFactor)))
        return false;

    // Non-zero winding, so overlapping concave corners read as covered rather than punching a hole.
    return pathForOuterShape(deviceScaleFactor).contains(hitTestLocation.point());
}

bool BorderShapePainter::hitTestInnerShape(const HitTestLocation& hitTestLocation, float deviceScaleFactor) const
{
    // FIXME: This needs to handle area hit-testing
    if (!requiresPathBasedRendering() && !hasNonRoundCornerShape())
        return hitTestLocation.intersects(m_innerEdgeRect);

    if (!requiresPathBasedRendering() && !hitTestLocation.intersects(snappedInnerRect(deviceScaleFactor)))
        return false;

    return pathForInnerShape(deviceScaleFactor).contains(hitTestLocation.point());
}

bool BorderShapePainter::allCornersClippedOut(const LayoutRect& rect) const
{
    if (!hasNonZeroRadii())
        return true;

    auto borderRect = m_borderRect.rect();
    if (rect.contains(borderRect))
        return false;

    auto radii = m_borderRect.radii();

    LayoutRect topLeftRect(borderRect.location(), radii.topLeft());
    if (rect.intersects(topLeftRect))
        return false;

    LayoutRect topRightRect(borderRect.location(), radii.topRight());
    topRightRect.setX(borderRect.maxX() - topRightRect.width());
    if (rect.intersects(topRightRect))
        return false;

    LayoutRect bottomLeftRect(borderRect.location(), radii.bottomLeft());
    bottomLeftRect.setY(borderRect.maxY() - bottomLeftRect.height());
    if (rect.intersects(bottomLeftRect))
        return false;

    LayoutRect bottomRightRect(borderRect.location(), radii.bottomRight());
    bottomRightRect.setX(borderRect.maxX() - bottomRightRect.width());
    bottomRightRect.setY(borderRect.maxY() - bottomRightRect.height());
    if (rect.intersects(bottomRightRect))
        return false;

    return true;
}

bool BorderShapePainter::outerShapeIsRectangular() const
{
    return !requiresPathBasedRendering() && !hasNonRoundCornerShape() && !m_borderRect.hasNonZeroRadii();
}

bool BorderShapePainter::innerShapeIsRectangular() const
{
    return !requiresPathBasedRendering() && !hasNonRoundCornerShape() && !m_innerEdgeRect.hasNonZeroRadii();
}

void BorderShapePainter::move(LayoutSize offset)
{
    m_borderRect.move(offset);
    m_innerEdgeRect.move(offset);
    m_strokeAreaCache = std::nullopt;
    if (m_offsetReferenceRect)
        m_offsetReferenceRect->move(offset);
    if (m_offsetFromBorderShape) {
        m_offsetFromBorderShape->reference.borderRect.move(offset);
        m_offsetFromBorderShape->reference.paddingRect.move(offset);
    }
}

void BorderShapePainter::inflate(LayoutUnit amount)
{
    m_borderRect.inflateWithRadii(amount);
    m_strokeAreaCache = std::nullopt;
    m_innerEdgeRect = computeInnerEdgeRoundedRect(m_borderRect, m_borderWidths);
}

static void addRoundedRectToPath(const FloatRoundedRect& roundedRect, Path& path)
{
    if (roundedRect.hasNonZeroRadii())
        path.addRoundedRect(roundedRect);
    else
        path.addRect(roundedRect.rect());
}

NODELETE static void buildCornerInputs(const FloatRoundedRect& outerSnapped, const RectCorners<float>& cornerCurvatures,
    double leftWidth, double topWidth, double rightWidth, double bottomWidth, RectCorners<CornerInput>& cornerRects)
{
    auto tr = outerSnapped.topRightCorner();
    auto br = outerSnapped.bottomRightCorner();
    auto bl = outerSnapped.bottomLeftCorner();
    auto tl = outerSnapped.topLeftCorner();

    cornerRects.topRight() = { tr.x(), tr.y(), tr.width(), tr.height(), cornerCurvatures.topRight(), topWidth, rightWidth, BoxCorner::TopRight };
    cornerRects.bottomRight() = { br.x(), br.y(), br.width(), br.height(), cornerCurvatures.bottomRight(), rightWidth, bottomWidth, BoxCorner::BottomRight };
    cornerRects.bottomLeft() = { bl.x(), bl.y(), bl.width(), bl.height(), cornerCurvatures.bottomLeft(), bottomWidth, leftWidth, BoxCorner::BottomLeft };
    cornerRects.topLeft() = { tl.x(), tl.y(), tl.width(), tl.height(), cornerCurvatures.topLeft(), leftWidth, topWidth, BoxCorner::TopLeft };
}

// Bevel, notch and square corners have no radius to expand or inset the way round and superellipse corners do.
NODELETE static bool cornerIsRebuiltFromReference(float curvature)
{
    return curvature == 0.0f || std::isinf(curvature);
}

// Bevel, notch, and square have no radius to expand or inset (the way round/superellipse corners are offset), so they're rebuilt by offsetting the border-box corner to the moved rect.
// Returns true if any corner was rebuilt.
NODELETE static bool rebuildOffsetCornersFromReference(RectCorners<CornerInput>& contourCorners, const std::optional<FloatRoundedRect>& borderBoxReference, const RectCorners<float>& cornerCurvatures, const FloatRect& contourRect)
{
    if (!borderBoxReference)
        return false;

    bool hasCornerNeedingRebuild = cornerIsRebuiltFromReference(cornerCurvatures.topLeft()) || cornerIsRebuiltFromReference(cornerCurvatures.topRight())
        || cornerIsRebuiltFromReference(cornerCurvatures.bottomLeft()) || cornerIsRebuiltFromReference(cornerCurvatures.bottomRight());
    if (!hasCornerNeedingRebuild)
        return false;

    auto snappedReference = *borderBoxReference;
    auto snappedReferenceRect = snappedReference.rect();

    double leftOffset = snappedReferenceRect.x() - contourRect.x();
    double topOffset = snappedReferenceRect.y() - contourRect.y();
    double rightOffset = contourRect.maxX() - snappedReferenceRect.maxX();
    double bottomOffset = contourRect.maxY() - snappedReferenceRect.maxY();

    RectCorners<CornerInput> rebuiltCorners;
    buildCornerInputs(snappedReference, cornerCurvatures, -leftOffset, -topOffset, -rightOffset, -bottomOffset, rebuiltCorners);

    if (cornerIsRebuiltFromReference(cornerCurvatures.topLeft()))
        contourCorners.topLeft() = rebuiltCorners.topLeft();
    if (cornerIsRebuiltFromReference(cornerCurvatures.topRight()))
        contourCorners.topRight() = rebuiltCorners.topRight();
    if (cornerIsRebuiltFromReference(cornerCurvatures.bottomLeft()))
        contourCorners.bottomLeft() = rebuiltCorners.bottomLeft();
    if (cornerIsRebuiltFromReference(cornerCurvatures.bottomRight()))
        contourCorners.bottomRight() = rebuiltCorners.bottomRight();

    return true;
}

NODELETE static bool isShaped(float curvature, const LayoutSize& radius, const LayoutSize& shapingRadius)
{
    if (curvature == 1.0f)
        return false;

    return !(cornerIsRebuiltFromReference(curvature) ? shapingRadius : radius).isEmpty();
};

bool BorderShapePainter::hasNonRoundCornerShape() const
{
    const auto& radii = m_borderRect.radii();
    const auto& shapingRadii = m_offsetReferenceRect ? m_offsetReferenceRect->radii() : radii;

    return isShaped(m_cornerCurvatures.topLeft(), radii.topLeft(), shapingRadii.topLeft())
        || isShaped(m_cornerCurvatures.topRight(), radii.topRight(), shapingRadii.topRight())
        || isShaped(m_cornerCurvatures.bottomLeft(), radii.bottomLeft(), shapingRadii.bottomLeft())
        || isShaped(m_cornerCurvatures.bottomRight(), radii.bottomRight(), shapingRadii.bottomRight());
}

Vector<Vector<FloatPoint>> BorderShapePainter::outerShapeAsPolygons(float deviceScaleFactor, float tolerance) const
{
    // border-shape paths are laid out in the same coordinate space as the border rect, and can extend outside it.
    if (requiresPathBasedRendering())
        return PathUtilities::flattenPath(pathForOuterShape(deviceScaleFactor), tolerance);

    if (!hasNonRoundCornerShape())
        return { };

    // This doesn't do pixel snapping, but the result is used for layout purposes, so that's OK.
    auto path = pathForOuterCornerShape(FloatRoundedRect { m_borderRect }, offsetReferenceRect());
    return PathUtilities::flattenPath(path, tolerance);
}

Vector<Vector<FloatPoint>> BorderShapePainter::innerShapeAsPolygons(float deviceScaleFactor, float tolerance) const
{
    if (requiresPathBasedRendering())
        return PathUtilities::flattenPath(pathForInnerShape(deviceScaleFactor), tolerance);

    if (!hasNonRoundCornerShape())
        return { };

    // This doesn't do pixel snapping, but the result is used for layout purposes, so that's OK.
    auto path = pathForInnerCornerShape(FloatRoundedRect { m_borderRect }, FloatRoundedRect { m_innerEdgeRect }, offsetReferenceRect());
    return PathUtilities::flattenPath(path, tolerance);
}

Path BorderShapePainter::pathForOuterRoundedRect(const FloatRoundedRect& outerSnapped) const
{
    Path path;
    addRoundedRectToPath(outerSnapped, path);
    return path;
}

Path BorderShapePainter::pathForInnerRoundedRect(const FloatRoundedRect& innerSnapped) const
{
    ASSERT(innerSnapped.isRenderable());
    Path path;
    addRoundedRectToPath(innerSnapped, path);
    return path;
}

std::optional<FloatRoundedRect> BorderShapePainter::snappedOffsetReferenceRect(float deviceScaleFactor) const
{
    if (!m_offsetReferenceRect)
        return std::nullopt;
    return m_offsetReferenceRect->pixelSnappedRoundedRectForPainting(deviceScaleFactor);
}

std::optional<FloatRoundedRect> BorderShapePainter::offsetReferenceRect() const
{
    if (!m_offsetReferenceRect)
        return std::nullopt;
    return FloatRoundedRect { *m_offsetReferenceRect };
}

static bool cornersHaveConvexSuperellipse(const RectCorners<float>& cornerCurvatures)
{
    auto isConvexSuperellipse = [](float curvature) {
        return std::isfinite(curvature) && curvature > 1.0f;
    };
    return isConvexSuperellipse(cornerCurvatures.topLeft()) || isConvexSuperellipse(cornerCurvatures.topRight())
        || isConvexSuperellipse(cornerCurvatures.bottomLeft()) || isConvexSuperellipse(cornerCurvatures.bottomRight());
}

// "Aligned-to-curve offset" generates the moved contour by offsetting the border-box corner curve at
// constant distance (see addAlignedToCurveOffsetContour), not by scaling radii. Only needed for corners
// whose shape can't be reproduced by scaling: finite superellipses with curvature < 1 and != 0.
static bool cornersUseAlignedToCurveOffset(const RectCorners<float>& cornerCurvatures)
{
    auto usesAlignedOffset = [](float curvature) {
        return std::isfinite(curvature) && curvature < 1.0f && curvature != 0.0f;
    };
    return usesAlignedOffset(cornerCurvatures.topLeft()) || usesAlignedOffset(cornerCurvatures.topRight())
        || usesAlignedOffset(cornerCurvatures.bottomLeft()) || usesAlignedOffset(cornerCurvatures.bottomRight());
}

// Offset the border-box reference curve to targetRect at constant thickness: outset corners miter out to the edges along their tangent, inset corners trim to the rect.
static ContourResult addAlignedToCurveOffsetContour(Path& path, const FloatRoundedRect& referenceSnapped, const RectCorners<float>& cornerCurvatures, const FloatRect& targetRect)
{
    auto referenceRect = referenceSnapped.rect();
    double leftOffset = referenceRect.x() - targetRect.x();
    double topOffset = referenceRect.y() - targetRect.y();
    double rightOffset = targetRect.maxX() - referenceRect.maxX();
    double bottomOffset = targetRect.maxY() - referenceRect.maxY();

    RectCorners<CornerInput> referenceCorners;
    buildCornerInputs(referenceSnapped, cornerCurvatures, -leftOffset, -topOffset, -rightOffset, -bottomOffset, referenceCorners);

    return borderContourPath(path, referenceCorners, &targetRect);
}

static ContourResult addOuterCornerShapeToPath(Path& path, const FloatRoundedRect& outerSnapped, const RectCorners<float>& cornerCurvatures, const std::optional<FloatRoundedRect>& offsetReferenceRect)
{
    auto outerRect = outerSnapped.rect();

    RectCorners<CornerInput> cornerRects;
    buildCornerInputs(outerSnapped, cornerCurvatures, 0, 0, 0, 0, cornerRects);
    bool didRebuildCorners = rebuildOffsetCornersFromReference(cornerRects, offsetReferenceRect, cornerCurvatures, outerRect);
    return borderContourPath(path, cornerRects, didRebuildCorners ? &outerRect : nullptr);
}

std::optional<Path> BorderShapePainter::pathForShapedRect(const FloatRoundedRect& roundedRect, const RectCorners<float>& cornerCurvatures)
{
    auto& radii = roundedRect.radii();
    auto isRound = [](float curvature, const FloatSize& radius) {
        return curvature == 1.0f || radius.isEmpty();
    };
    if (isRound(cornerCurvatures.topLeft(), radii.topLeft())
        && isRound(cornerCurvatures.topRight(), radii.topRight())
        && isRound(cornerCurvatures.bottomLeft(), radii.bottomLeft())
        && isRound(cornerCurvatures.bottomRight(), radii.bottomRight()))
        return std::nullopt;

    RectCorners<CornerInput> cornerRects;
    buildCornerInputs(roundedRect, cornerCurvatures, 0, 0, 0, 0, cornerRects);

    Path path;
    borderContourPath(path, cornerRects, nullptr, ContourStart::TopEdge);
    return path;
}

Path BorderShapePainter::pathForOuterCornerShape(const FloatRoundedRect& outerSnapped, const std::optional<FloatRoundedRect>& snappedOffsetReference) const
{
    Path path;
    bool useAlignedToCurve = snappedOffsetReference && (cornersUseAlignedToCurveOffset(m_cornerCurvatures) || cornersHaveConvexSuperellipse(m_cornerCurvatures));
    if (useAlignedToCurve) {
        if (addAlignedToCurveOffsetContour(path, *snappedOffsetReference, m_cornerCurvatures, outerSnapped.rect()) == ContourResult::Empty)
            return path;

        if (!path.isEmpty())
            return path;
    }

    if (addOuterCornerShapeToPath(path, outerSnapped, m_cornerCurvatures, snappedOffsetReference) == ContourResult::Empty)
        return path;

    if (!path.isEmpty())
        return path;

    return pathForOuterRoundedRect(outerSnapped);
}

static ContourResult addInnerCornerShapeToPath(Path& path, const FloatRoundedRect& outerSnapped, const FloatRoundedRect& innerSnapped, const RectCorners<float>& cornerCurvatures, const std::optional<FloatRoundedRect>& offsetReferenceRect)
{
    auto outerRect = outerSnapped.rect();
    auto innerRect = innerSnapped.rect();

    double leftWidth = innerRect.x() - outerRect.x();
    double topWidth = innerRect.y() - outerRect.y();
    double rightWidth = outerRect.maxX() - innerRect.maxX();
    double bottomWidth = outerRect.maxY() - innerRect.maxY();

    RectCorners<CornerInput> cornerRects;
    buildCornerInputs(outerSnapped, cornerCurvatures, leftWidth, topWidth, rightWidth, bottomWidth, cornerRects);
    rebuildOffsetCornersFromReference(cornerRects, offsetReferenceRect, cornerCurvatures, innerRect);
    return borderContourPath(path, cornerRects, &innerRect);
}

Path BorderShapePainter::pathForInnerCornerShape(const FloatRoundedRect& outerSnapped, const FloatRoundedRect& innerSnapped, const std::optional<FloatRoundedRect>& snappedOffsetReference) const
{
    Path path;
    bool useAlignedToCurve = snappedOffsetReference && (cornersUseAlignedToCurveOffset(m_cornerCurvatures) || cornersHaveConvexSuperellipse(m_cornerCurvatures));
    if (useAlignedToCurve) {
        if (addAlignedToCurveOffsetContour(path, *snappedOffsetReference, m_cornerCurvatures, innerSnapped.rect()) == ContourResult::Empty)
            return path;

        if (!path.isEmpty())
            return path;
    }

    if (addInnerCornerShapeToPath(path, outerSnapped, innerSnapped, m_cornerCurvatures, snappedOffsetReference) == ContourResult::Empty)
        return path;

    if (path.isEmpty())
        return pathForInnerRoundedRect(innerSnapped);

    return path;
}

// https://drafts.csswg.org/css-borders-4/#border-shape-geometry-box
BorderShapePainter::BorderShapeReference BorderShapePainter::borderShapeReference() const
{
    if (m_offsetFromBorderShape)
        return m_offsetFromBorderShape->reference;

    return { borderRect(), innerEdgeRect(), m_borderWidths, m_margins, m_padding };
}

FloatRect BorderShapePainter::borderShapeReferenceRect(const PathOperation& operation, bool isInnerShape, float deviceScaleFactor) const
{
    auto reference = borderShapeReference();
    auto snappedBorderBox = snapRectToDevicePixels(reference.borderRect, deviceScaleFactor);
    auto snappedPaddingBox = snapRectToDevicePixels(reference.paddingRect, deviceScaleFactor);

    auto snappedMarginBox = [&] {
        auto marginBox = reference.borderRect;
        marginBox.expand(reference.margins);
        return snapRectToDevicePixels(marginBox, deviceScaleFactor);
    };

    auto snappedContentBox = [&] {
        auto contentBox = reference.paddingRect;
        contentBox.contract(reference.padding);
        return snapRectToDevicePixels(contentBox, deviceScaleFactor);
    };

    auto snappedHalfBorderBox = [&] {
        auto halfBorderBox = reference.borderRect;
        halfBorderBox.shiftXEdgeTo(halfBorderBox.x() + reference.borderWidths.left() / 2);
        halfBorderBox.shiftMaxXEdgeTo(halfBorderBox.maxX() - reference.borderWidths.right() / 2);
        halfBorderBox.shiftYEdgeTo(halfBorderBox.y() + reference.borderWidths.top() / 2);
        halfBorderBox.shiftMaxYEdgeTo(halfBorderBox.maxY() - reference.borderWidths.bottom() / 2);
        return snapRectToDevicePixels(halfBorderBox, deviceScaleFactor);
    };

    switch (operation.referenceBox()) {
    case CSSBoxType::BoxMissing:
        // A single shape defaults to half-border-box, so that the stroke is centered on the border.
        if (hasSingleBorderShape() && !isInnerShape)
            return snappedHalfBorderBox();
        // Two shapes default to the border box (outer) and the padding box (inner).
        return isInnerShape ? snappedPaddingBox : snappedBorderBox;
    case CSSBoxType::HalfBorderBox:
        return snappedHalfBorderBox();
    case CSSBoxType::PaddingBox:
        return snappedPaddingBox;
    case CSSBoxType::BorderBox:
        return snappedBorderBox;
    case CSSBoxType::MarginBox:
        return snappedMarginBox();
    case CSSBoxType::ContentBox:
        return snappedContentBox();
    case CSSBoxType::FillBox:
    case CSSBoxType::StrokeBox:
    case CSSBoxType::ViewBox:
        return snappedBorderBox;
    }

    ASSERT_NOT_REACHED();
    return snappedBorderBox;
}

Path BorderShapePainter::pathForBorderShape(const PathOperation& operation, bool isInnerShape, float deviceScaleFactor) const
{
    if (auto* shapeOperation = dynamicDowncast<ShapePathOperation>(operation))
        return shapeOperation->pathForReferenceRect(borderShapeReferenceRect(operation, isInnerShape, deviceScaleFactor), m_zoom);

    ASSERT_NOT_REACHED();
    return { };
}

Path BorderShapePainter::pathForStrokeCenterline(float deviceScaleFactor) const
{
    ASSERT(hasSingleBorderShape());
    return pathForBorderShape(protect(*m_outerPathOperation), false, deviceScaleFactor);
}

std::optional<Path> BorderShapePainter::strokeAreaPath(float deviceScaleFactor) const
{
    ASSERT(hasSingleBorderShape());

    if (!m_strokeAreaCache || m_strokeAreaCache->deviceScaleFactor != deviceScaleFactor)
        m_strokeAreaCache = StrokeAreaCache { deviceScaleFactor, computeStrokeAreaPath(deviceScaleFactor) };
    return m_strokeAreaCache->path;
}

// The spec doesn't say how to join the segments of a border-shape (https://github.com/w3c/csswg-drafts/issues/14952).
// For now, match Chromium, which uses the default miter limit (4) for paths containing curves, to avoid huge miter spikes at sharp cusps,
// but a large finite limit for purely linear paths so that acute polygon corners remain sharp miters rather than being cut off into bevels.
float BorderShapePainter::miterLimitForPath(const Path& path)
{
    constexpr float polygonMiterLimit = 1e10f;

    bool hasCurves = false;
    path.applyElements([&](const PathElement& element) {
        switch (element.type) {
        case PathElement::Type::AddQuadCurveToPoint:
        case PathElement::Type::AddCurveToPoint:
            hasCurves = true;
            break;
        case PathElement::Type::MoveToPoint:
        case PathElement::Type::AddLineToPoint:
        case PathElement::Type::CloseSubpath:
            break;
        }
    });
    return hasCurves ? defaultMiterLimit : polygonMiterLimit;
}

std::optional<Path> BorderShapePainter::computeStrokeAreaPath(float deviceScaleFactor) const
{
    float strokeWidth = borderShapeReference().borderWidths[m_relevantSideForBorderShape].toFloat();
    if (strokeWidth <= 0)
        return Path { };

    auto centerline = pathForStrokeCenterline(deviceScaleFactor);
    auto outline = centerline.strokeOutline([&](GraphicsContext& context) {
        context.setStrokeThickness(strokeWidth);
        context.setLineJoin(LineJoin::Miter);
        context.setMiterLimit(miterLimitForPath(centerline));
    });
    if (!outline)
        return std::nullopt;

    // The outline can overlap itself, so normalize it into a path that fills the same way with any winding rule.
    return outline->combinedWith({ }, PathBooleanOperation::Union);
}

static std::optional<Path> offsetPath(const Path& path, float distance)
{
    if (!distance)
        return path;

    auto outline = path.strokeOutline([&](GraphicsContext& context) {
        context.setStrokeThickness(2 * std::abs(distance));
        context.setLineJoin(LineJoin::Miter);
        context.setMiterLimit(BorderShapePainter::miterLimitForPath(path));
    });
    if (!outline)
        return std::nullopt;

    return path.combinedWith(*outline, distance > 0 ? PathBooleanOperation::Union : PathBooleanOperation::Difference);
}

// FIXME: On platforms which can't offset paths, this is the unoffset path.
static Path offsetPathOrUnchanged(const Path& path, float distance)
{
    if (auto offset = offsetPath(path, distance))
        return *offset;
    return path;
}

Path BorderShapePainter::pathForBorderShapeOuterEdge(float deviceScaleFactor) const
{
    auto outerPath = pathForBorderShape(protect(*m_outerPathOperation), false, deviceScaleFactor);

    // With a single shape, the outer edge is the outer edge of the stroke.
    if (hasSingleBorderShape()) {
        if (auto strokeArea = strokeAreaPath(deviceScaleFactor); strokeArea && !strokeArea->isEmpty()) {
            if (auto combinedPath = outerPath.combinedWith(*strokeArea, PathBooleanOperation::Union))
                return *combinedPath;
        }
        // FIXME: This is the center of the stroke on platforms which can't combine paths.
    }
    return outerPath;
}

static std::optional<Path> offsetEllipseRect(FloatRect rect, float distance)
{
    rect.inflate(distance);
    if (rect.isEmpty())
        return std::nullopt;

    Path path;
    path.addEllipseInRect(rect);
    return path;
}

static std::optional<Path> offsetInsetByExpandingRadii(const Style::Inset& inset, const FloatRect& referenceRect, Style::ZoomFactor zoom, float distance)
{
    auto roundedRect = Style::roundedRect(inset, referenceRect, zoom);
    roundedRect.inflate(distance);
    if (roundedRect.isEmpty())
        return std::nullopt;

    auto radii = roundedRect.radii();
    radii.expand(distance);
    radii.scale(calcBorderRadiiConstraintScaleFor(roundedRect.rect(), radii));
    roundedRect.setRadii(radii);

    Path path;
    path.addRoundedRect(roundedRect, PathRoundedRect::Strategy::PreferBezier);
    return path;
}

std::optional<Path> BorderShapePainter::offsetBorderShapeAnalytically(float distance, float deviceScaleFactor) const
{
    RefPtr shapeOperation = dynamicDowncast<ShapePathOperation>(*m_outerPathOperation);
    if (!shapeOperation)
        return std::nullopt;

    auto referenceRect = borderShapeReferenceRect(*shapeOperation, false, deviceScaleFactor);

    return WTF::switchOn(shapeOperation->shape(),
        [&](const Style::CircleFunction& circle) { return offsetEllipseRect(Style::boundingRect(*circle, referenceRect, m_zoom), distance); },
        [&](const Style::EllipseFunction& ellipse) { return offsetEllipseRect(Style::boundingRect(*ellipse, referenceRect, m_zoom), distance); },
        [&](const Style::InsetFunction& inset) { return offsetInsetByExpandingRadii(*inset, referenceRect, m_zoom, distance); },
        [](const auto&) -> std::optional<Path> { return std::nullopt; }
    );
}

Path BorderShapePainter::pathForBorderShapeOuterEdgeOffsetBy(float distance, float deviceScaleFactor) const
{
    if (!distance)
        return pathForBorderShapeOuterEdge(deviceScaleFactor);

    // With a single shape, the outer edge is the outer edge of the stroke, which is the shape offset by half the stroke width
    // (with miter joins, square corners stay square).
    auto distanceFromShape = distance;
    if (hasSingleBorderShape())
        distanceFromShape += borderShapeReference().borderWidths[m_relevantSideForBorderShape].toFloat() / 2;

    if (auto offset = offsetBorderShapeAnalytically(distanceFromShape, deviceScaleFactor))
        return *offset;

    return offsetPathOrUnchanged(pathForBorderShapeOuterEdge(deviceScaleFactor), distance);
}

Path BorderShapePainter::pathForBorderShapeInnerEdge(float deviceScaleFactor) const
{
    if (m_innerPathOperation)
        return pathForBorderShape(protect(*m_innerPathOperation), true, deviceScaleFactor);

    // With a single shape, the inner edge is the inner edge of the stroke.
    if (auto strokeArea = strokeAreaPath(deviceScaleFactor)) {
        // Without a stroke, the inner edge is the centerline; avoid a boolean operation, which can reconstruct the curves.
        if (strokeArea->isEmpty())
            return pathForStrokeCenterline(deviceScaleFactor);
        if (auto innerPath = pathForStrokeCenterline(deviceScaleFactor).combinedWith(*strokeArea, PathBooleanOperation::Difference))
            return *innerPath;
    }

    // On platforms which can't combine paths, approximate the inner edge by evaluating the shape against the padding box.
    return pathForBorderShape(protect(*m_outerPathOperation), true, deviceScaleFactor);
}

Path BorderShapePainter::pathForOuterShape(float deviceScaleFactor) const
{
    if (m_outerPathOperation) {
        if (m_offsetFromBorderShape)
            return pathForBorderShapeOuterEdgeOffsetBy(m_offsetFromBorderShape->outerEdgeOffset, deviceScaleFactor);
        return pathForBorderShapeOuterEdge(deviceScaleFactor);
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape())
        return pathForOuterCornerShape(outerSnapped, snappedOffsetReferenceRect(deviceScaleFactor));
    return pathForOuterRoundedRect(outerSnapped);
}

FloatRect BorderShapePainter::outerShapeBoundsExpandedBy(float distance, float deviceScaleFactor) const
{
    ASSERT(requiresPathBasedRendering());

    // The outer edge of a single shape is the outer edge of the stroke, so expanding it by `distance` is the same as stroking with
    // `distance` added to half the stroke width. With two shapes, the outer edge is the first path.
    float expansion = std::max(distance, 0.f);
    Path path;
    if (hasSingleBorderShape()) {
        path = pathForStrokeCenterline(deviceScaleFactor);
        expansion += borderShapeReference().borderWidths[m_relevantSideForBorderShape].toFloat() / 2;
    } else
        path = pathForBorderShape(protect(*m_outerPathOperation), false, deviceScaleFactor);

    // Antialiasing of sharp miter tips can touch pixels just outside the geometric bounds, so pad the result by a device pixel.
    float antialiasingPadding = 1 / deviceScaleFactor;

    auto bounds = path.fastBoundingRect();
    if (expansion <= 0) {
        bounds.inflate(antialiasingPadding);
        return bounds;
    }

    auto outline = path.strokeOutline([&](GraphicsContext& context) {
        context.setStrokeThickness(2 * expansion);
        context.setLineJoin(LineJoin::Miter);
        context.setMiterLimit(miterLimitForPath(path));
    });
    if (!outline) {
        // FIXME: On platforms which can't stroke paths to outlines, this doesn't account for miters.
        bounds.inflate(expansion + antialiasingPadding);
        return bounds;
    }

    bounds.unite(outline->fastBoundingRect());
    bounds.inflate(antialiasingPadding);
    return bounds;
}

Path BorderShapePainter::pathForOuterShapeExpandedForBleed(float bleed, float deviceScaleFactor) const
{
    auto outerPath = pathForOuterShape(deviceScaleFactor);
    if (auto expandedPath = offsetPath(outerPath, bleed))
        return *expandedPath;

    // FIXME: On platforms which can't offset paths, this doesn't extend beyond the outer edge.
    return outerPath;
}

Path BorderShapePainter::pathForInnerShape(float deviceScaleFactor) const
{
    if (m_outerPathOperation) {
        // The inner edge of an offset shape is also derived from the outer edge of the border-shape.
        if (m_offsetFromBorderShape)
            return pathForBorderShapeOuterEdgeOffsetBy(m_offsetFromBorderShape->innerEdgeOffset, deviceScaleFactor);

        auto innerPath = pathForBorderShapeInnerEdge(deviceScaleFactor);
        if (m_innerEdgeOffset) {
            if (auto offset = offsetPath(innerPath, m_innerEdgeOffset))
                return *offset;
        }
        return innerPath;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape())
        return pathForInnerCornerShape(outerSnapped, innerSnapped, snappedOffsetReferenceRect(deviceScaleFactor));

    return pathForInnerRoundedRect(innerSnapped);
}

void BorderShapePainter::addOuterShapeToPath(Path& path, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        path.addPath(pathForOuterShape(deviceScaleFactor), AffineTransform());
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        path.addPath(pathForOuterCornerShape(outerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)), AffineTransform());
        return;
    }
    addRoundedRectToPath(outerSnapped, path);
}

void BorderShapePainter::addInnerShapeToPath(Path& path, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        path.addPath(pathForInnerShape(deviceScaleFactor), AffineTransform());
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        path.addPath(pathForInnerCornerShape(outerSnapped, innerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)), AffineTransform());
        return;
    }
    ASSERT(innerSnapped.isRenderable());
    addRoundedRectToPath(innerSnapped, path);
}

void BorderShapePainter::addOuterEdgeInsetToPath(Path& path, float inset, float deviceScaleFactor) const
{
    ASSERT(isOffsetBorderShape());

    path.addPath(pathForBorderShapeOuterEdgeOffsetBy(m_offsetFromBorderShape->outerEdgeOffset - inset, deviceScaleFactor), AffineTransform());
}

std::optional<Path> BorderShapePainter::pathForBorderArea(float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        // The border area of a single shape is the area covered by its stroke. This is null if it can't be computed.
        if (hasSingleBorderShape())
            return strokeAreaPath(deviceScaleFactor);

        Path path;
        addOuterShapeToPath(path, deviceScaleFactor);
        addInnerShapeToPath(path, deviceScaleFactor);
        return path;
    }

    if (hasNonRoundCornerShape()) {
        Path path;
        addOuterShapeToPath(path, deviceScaleFactor);
        addInnerShapeToPath(path, deviceScaleFactor);
        return path;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);

    ASSERT(innerSnapped.isRenderable());

    Path path;
    addRoundedRectToPath(outerSnapped, path);
    addRoundedRectToPath(innerSnapped, path);
    return path;
}

void BorderShapePainter::clipToOuterShape(GraphicsContext& context, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.clipPath(pathForOuterShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        context.clipPath(pathForOuterCornerShape(outerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    if (outerSnapped.hasNonZeroRadii())
        context.clipRoundedRect(outerSnapped);
    else
        context.clip(outerSnapped.rect());
}

void BorderShapePainter::clipToInnerShape(GraphicsContext& context, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.clipPath(pathForInnerShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        context.clipPath(pathForInnerCornerShape(outerSnapped, innerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    ASSERT(innerSnapped.isRenderable());
    if (innerSnapped.hasNonZeroRadii())
        context.clipRoundedRect(innerSnapped);
    else
        context.clip(innerSnapped.rect());
}

void BorderShapePainter::clipOutOuterShape(GraphicsContext& context, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.clipOut(pathForOuterShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (outerSnapped.isEmpty())
        return;

    if (hasNonRoundCornerShape()) {
        context.clipOut(pathForOuterCornerShape(outerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    if (outerSnapped.hasNonZeroRadii())
        context.clipOutRoundedRect(outerSnapped);
    else
        context.clipOut(outerSnapped.rect());
}

void BorderShapePainter::clipOutInnerShape(GraphicsContext& context, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.clipOut(pathForInnerShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (innerSnapped.isEmpty())
        return;

    if (hasNonRoundCornerShape()) {
        context.clipOut(pathForInnerCornerShape(outerSnapped, innerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    if (innerSnapped.hasNonZeroRadii())
        context.clipOutRoundedRect(innerSnapped);
    else
        context.clipOut(innerSnapped.rect());
}

void BorderShapePainter::fillOuterShape(GraphicsContext& context, const Color& color, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.setFillColor(color);
        context.fillPath(pathForOuterShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        context.setFillColor(color);
        context.fillPath(pathForOuterCornerShape(outerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    if (outerSnapped.hasNonZeroRadii())
        context.fillRoundedRect(outerSnapped, color);
    else
        context.fillRect(outerSnapped.rect(), color);
}

void BorderShapePainter::fillInnerShape(GraphicsContext& context, const Color& color, float deviceScaleFactor) const
{
    if (requiresPathBasedRendering()) {
        context.setFillColor(color);
        context.fillPath(pathForInnerShape(deviceScaleFactor));
        return;
    }

    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    if (hasNonRoundCornerShape()) {
        context.setFillColor(color);
        context.fillPath(pathForInnerCornerShape(outerSnapped, innerSnapped, snappedOffsetReferenceRect(deviceScaleFactor)));
        return;
    }

    ASSERT(innerSnapped.isRenderable());
    if (innerSnapped.hasNonZeroRadii())
        context.fillRoundedRect(innerSnapped, color);
    else
        context.fillRect(innerSnapped.rect(), color);
}

void BorderShapePainter::fillRectWithInnerHoleShape(GraphicsContext& context, const LayoutRect& outerRect, const Color& color, float deviceScaleFactor) const
{
    auto outerSnapped = snapRectToDevicePixels(outerRect, deviceScaleFactor);

    if (requiresPathBasedRendering() || hasNonRoundCornerShape()) {
        Path path;
        path.addRect(outerSnapped);
        // Draw a circular or elliptical hole the same way as a border-radius hole, so that they antialias identically (to reduce pixel tolerance in tests).
        auto addEllipticalHole = [&] {
            if (!requiresPathBasedRendering())
                return false;

            auto innerShapePath = pathForInnerShape(deviceScaleFactor);
            auto* segment = innerShapePath.singleSegmentIfExists();
            auto* ellipse = segment ? std::get_if<PathEllipseInRect>(&segment->data()) : nullptr;
            if (!ellipse)
                return false;

            auto radii = ellipse->rect.size() / 2;
            path.addRoundedRect(FloatRoundedRect { ellipse->rect, radii, radii, radii, radii });
            return true;
        };

        if (!addEllipticalHole())
            addInnerShapeToPath(path, deviceScaleFactor);

        context.setFillRule(WindRule::EvenOdd);
        context.setFillColor(color);
        context.fillPath(path);
        return;
    }

    auto innerSnapped = snappedInnerEdgeRectForPainting(deviceScaleFactor);
    ASSERT(innerSnapped.isRenderable());
    context.fillRectWithRoundedHole(outerSnapped, innerSnapped, color);
}

FloatRoundedRect BorderShapePainter::snappedInnerEdgeRectForPainting(float deviceScaleFactor) const
{
    // Derive the inner rect from the already-snapped outer rect, insetting each side by the width
    // rounded to whole device pixels, so the gap (border/spread thickness) is equal on every side
    // regardless of sub-pixel position.
    auto outerSnapped = m_borderRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    auto outerRect = outerSnapped.rect();

    auto topWidth = roundToDevicePixel(m_borderWidths.top(), deviceScaleFactor);
    auto rightWidth = roundToDevicePixel(m_borderWidths.right(), deviceScaleFactor);
    auto bottomWidth = roundToDevicePixel(m_borderWidths.bottom(), deviceScaleFactor);
    auto leftWidth = roundToDevicePixel(m_borderWidths.left(), deviceScaleFactor);

    FloatRect innerRect {
        outerRect.x() + leftWidth,
        outerRect.y() + topWidth,
        std::max(0.0f, outerRect.width() - leftWidth - rightWidth),
        std::max(0.0f, outerRect.height() - topWidth - bottomWidth),
    };

    auto innerSnapped = m_innerEdgeRect.pixelSnappedRoundedRectForPainting(deviceScaleFactor);
    innerSnapped.setRect(innerRect);
    if (!innerSnapped.isRenderable())
        innerSnapped.adjustRadii();
    return innerSnapped;
}

LayoutRoundedRect BorderShapePainter::computeInnerEdgeRoundedRect(const LayoutRoundedRect& borderRoundedRect, const RectEdges<LayoutUnit>& borderWidths)
{
    auto borderRect = borderRoundedRect.rect();
    auto width = std::max(0_lu, borderRect.width() - borderWidths.left() - borderWidths.right());
    auto height = std::max(0_lu, borderRect.height() - borderWidths.top() - borderWidths.bottom());
    auto innerRect = LayoutRect {
        borderRect.x() + borderWidths.left(),
        borderRect.y() + borderWidths.top(),
        width,
        height
    };

    auto innerEdgeRect = LayoutRoundedRect { innerRect };
    if (borderRoundedRect.hasNonZeroRadii()) {
        auto innerRadii = borderRoundedRect.radii();
        innerRadii.shrink(borderWidths.top(), borderWidths.bottom(), borderWidths.left(), borderWidths.right());
        innerEdgeRect.setRadii(innerRadii);

        if (!innerEdgeRect.isRenderable())
            innerEdgeRect.adjustRadii();
    }

    return innerEdgeRect;
}

} // namespace Paint
} // namespace WebCore
