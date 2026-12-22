/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#pragma once

#include "FloatRoundedRect.h"
#include "LayoutRoundedRect.h"
#include "PathOperation.h"
#include "PathUtilities.h"
#include "RectCorners.h"
#include "RectEdges.h"
#include "RenderStyleConstants.h"
#include "StyleZoomPrimitives.h"
#include <optional>
#include <wtf/Vector.h>

namespace WebCore {

class Color;
class GraphicsContext;
class FloatRect;
class HitTestLocation;
class Path;

class UsedStyle;

namespace Paint {

// BorderShapePainter is used to fill and clip to the shape formed by the border and padding boxes with border-radius.
// In future, this may be a more complex shape than a rounded rect, so accessors that return rounded rects
// are deprecated.
class BorderShapePainter {
public:
    static BorderShapePainter shapeForBorderRect(const UsedStyle&, const LayoutRect& borderRect, RectEdges<bool> closedEdges = { true });
    // overrideBorderWidths describe custom insets from the border box, used instead of the border widths from the style.
    static BorderShapePainter shapeForBorderRect(const UsedStyle&, const LayoutRect& borderRect, const RectEdges<LayoutUnit>& overrideBorderWidths, RectEdges<bool> closedEdges = { true });

    // Create a BorderShapePainter suitable for rendering an outline or shadow. borderRect is provided to
    // allow for scaling the corner radii; radii expand outward or shrink inward based on the offset
    // between borderRect and offsetRect.
    static BorderShapePainter shapeForOffsetRect(const UsedStyle&, const LayoutRect& borderRect, const LayoutRect& offsetRect, const RectEdges<LayoutUnit>& edgeWidths, RectEdges<bool> closedEdges = { true });

    BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths);
    BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths, const LayoutRoundedRectRadii&);
    BorderShapePainter(const LayoutRect& borderRect, const RectEdges<LayoutUnit>& borderWidths, const LayoutRoundedRectRadii&, const RectCorners<float>& cornerCurvatures);

    BorderShapePainter(const BorderShapePainter&) = default;

    // Applies the `border-shape` property; subsequent painting and clipping uses its path(s) instead of the rounded rect.
    void setBorderShapePathOperations(RefPtr<PathOperation>&& outer, RefPtr<PathOperation>&& inner, Style::ZoomFactor);

    // Takes the border-shape (but not the radii or corner shapes) from `other`.
    void copyBorderShapeFrom(const BorderShapePainter& other);

    // The corners of a path made only of straight lines (like a polygon) are always mitered, however sharp they are, which is how the stroke
    // and the offsets of a polygon behave in other engines. A path with curves uses the default stroke miter limit.
    static float miterLimitForPath(const Path&);

    // True when `border-shape` is not `none`.
    bool requiresPathBasedRendering() const { return !!m_outerPathOperation; }
    // True for the single-shape ("stroke") form of `border-shape`.
    bool hasSingleBorderShape() const { return m_outerPathOperation && !m_innerPathOperation; }

    // True for a shape made by shapeForOffsetRect() from a border-shape. Its outer and inner edges are the outer edge of the
    // border-shape offset by a distance, so that the offset is the same all the way around the shape.
    bool isOffsetBorderShape() const { return m_offsetFromBorderShape.has_value(); }

    // Moves the inner edge by `offset`; positive is outwards. Only affects a border-shape.
    void setInnerEdgeOffset(float offset) { m_innerEdgeOffset = offset; }

    BorderShapePainter shapeWithBorderWidths(const RectEdges<LayoutUnit>&) const;

    LayoutRect borderRect() const { return m_borderRect.rect(); }
    LayoutRect innerEdgeRect() const { return m_innerEdgeRect.rect(); }

    // Takes `closedEdges` into account.
    const RectEdges<LayoutUnit>& borderWidths() const LIFETIME_BOUND { return m_borderWidths; }

    NODELETE LayoutRoundedRect deprecatedRoundedRect() const;
    NODELETE LayoutRoundedRect deprecatedInnerRoundedRect() const;
    FloatRoundedRect deprecatedPixelSnappedRoundedRect(float deviceScaleFactor) const;
    FloatRoundedRect deprecatedPixelSnappedInnerRoundedRect(float deviceScaleFactor) const;

    // Returns true if the given rect is entirely inside the inner/outer shape.
    NODELETE bool innerShapeContains(const LayoutRect&) const;
    // True if the location is inside the inner edge of the shape, which is what clips the contents of a box with non-visible overflow.
    bool hitTestInnerShape(const HitTestLocation&, float deviceScaleFactor) const;
    NODELETE bool outerShapeContains(const LayoutRect&) const;

    bool shapeIntersectsHitTestLocation(const HitTestLocation&, float deviceScaleFactor) const;

    static std::optional<Path> pathForShapedRect(const FloatRoundedRect&, const RectCorners<float>& cornerCurvatures);

    // https://drafts.csswg.org/css-borders-4/#corner-shape-constrain-radii, combined with the
    // adjacent-corner constraint. Callers building radii by hand must scale them by this.
    static float constrainedRadiiScale(const LayoutRect& borderRect, const LayoutRoundedRectRadii&, const RectCorners<float>& cornerCurvatures);

    // Polyline approximations of the border and padding edges, in layout coordinates, accurate to within
    // `tolerance`. Returns no contours when every corner is round, since callers can use rounded rect functions in that case.
    // A border-shape can have several subpaths, so there can be more than one contour.
    Vector<Vector<FloatPoint>> outerShapeAsPolygons(float deviceScaleFactor, float tolerance = defaultPathFlatteningTolerance) const;
    Vector<Vector<FloatPoint>> innerShapeAsPolygons(float deviceScaleFactor, float tolerance = defaultPathFlatteningTolerance) const;

    // Returns true if no corner regions of the outer border intersect the given rect,
    // meaning border painting can use simpler rectangular paths.
    NODELETE bool allCornersClippedOut(const LayoutRect&) const;

    const LayoutRoundedRectRadii& radii() const LIFETIME_BOUND { return m_borderRect.radii(); }
    void setRadii(const LayoutRoundedRectRadii& radii) { m_borderRect.setRadii(radii); }

    const RectCorners<float>& cornerCurvatures() const LIFETIME_BOUND { return m_cornerCurvatures; }

    // Note that the inner edge isn't necessarily a rounded rect, but the radii still represent where the straight edge sections terminate.
    const LayoutRoundedRectRadii& innerEdgeRadii() const LIFETIME_BOUND { return m_innerEdgeRect.radii(); }

    FloatRect snappedOuterRect(float deviceScaleFactor) const;
    FloatRect snappedInnerRect(float deviceScaleFactor) const;

    // The bounds of the outer edge. For a border-shape, these can extend beyond the border box.
    FloatRect outerShapeBounds(float deviceScaleFactor) const;
    // The bounds of the inner edge, which can also extend beyond the border box.
    FloatRect innerShapeBounds(float deviceScaleFactor) const;

    bool hasNonZeroRadii() const { return m_borderRect.hasNonZeroRadii(); }

    NODELETE bool outerShapeIsRectangular() const;
    NODELETE bool innerShapeIsRectangular() const;

    NODELETE bool hasNonRoundCornerShape() const;

    bool isEmpty() const { return m_borderRect.rect().isEmpty(); }

    NODELETE void move(LayoutSize);

    // This will inflate the m_borderRect, and scale the radii up accordingly. Note that this changes the meaning of "inner shape" which will no longer correspond to the padding box.
    void inflate(LayoutUnit);

    // For a single border-shape, the path along which the border is stroked. The stroke width is the border width of the relevant side.
    Path pathForStrokeCenterline(float deviceScaleFactor) const;

    Path pathForOuterShape(float deviceScaleFactor) const;
    // The bounds of the outer shape, expanded outwards by `distance` with the same miter joins as offsetting it. Only for a border-shape.
    // This is cheaper than the bounds of pathForOuterShape() expanded, because it doesn't need path boolean operations.
    FloatRect outerShapeBoundsExpandedBy(float distance, float deviceScaleFactor) const;
    // The outer shape, expanded by `bleed`. This is used when the outer edge is going to be clipped to the outer shape, so that antialiasing
    // of the clip is the only thing that produces a partially covered edge.
    Path pathForOuterShapeExpandedForBleed(float bleed, float deviceScaleFactor) const;
    Path pathForInnerShape(float deviceScaleFactor) const;

    void addOuterShapeToPath(Path&, float deviceScaleFactor) const;
    void addInnerShapeToPath(Path&, float deviceScaleFactor) const;
    // For an offset border-shape, adds the outer edge moved inwards by `inset`. This is used to paint the stripes of a double outline.
    void addOuterEdgeInsetToPath(Path&, float inset, float deviceScaleFactor) const;

    // Returns nullopt for a single `border-shape`, which has no well-defined border area path.
    std::optional<Path> pathForBorderArea(float deviceScaleFactor) const;

    void clipToOuterShape(GraphicsContext&, float deviceScaleFactor) const;
    void clipToInnerShape(GraphicsContext&, float deviceScaleFactor) const;

    void clipOutOuterShape(GraphicsContext&, float deviceScaleFactor) const;
    void clipOutInnerShape(GraphicsContext&, float deviceScaleFactor) const;

    void fillOuterShape(GraphicsContext&, const Color&, float deviceScaleFactor) const;
    void fillInnerShape(GraphicsContext&, const Color&, float deviceScaleFactor) const;

    void fillRectWithInnerHoleShape(GraphicsContext&, const LayoutRect& outerRect, const Color&, float deviceScaleFactor) const;

private:
    static LayoutRoundedRect computeInnerEdgeRoundedRect(const LayoutRoundedRect& borderRoundedRect, const RectEdges<LayoutUnit>& borderWidths);

    // Insets the snapped outer rect by device-rounded widths so opposite sides stay equal thickness.
    FloatRoundedRect snappedInnerEdgeRectForPainting(float deviceScaleFactor) const;

    std::optional<FloatRoundedRect> snappedOffsetReferenceRect(float deviceScaleFactor) const;
    // Only for use in contexts where pixel snapping doesn't matter.
    std::optional<FloatRoundedRect> offsetReferenceRect() const;

    Path pathForOuterRoundedRect(const FloatRoundedRect& outerSnapped) const;
    Path pathForInnerRoundedRect(const FloatRoundedRect& innerSnapped) const;

    Path pathForOuterCornerShape(const FloatRoundedRect& outerSnapped, const std::optional<FloatRoundedRect>& snappedOffsetReference) const;
    Path pathForInnerCornerShape(const FloatRoundedRect& outerSnapped, const FloatRoundedRect& innerSnapped, const std::optional<FloatRoundedRect>& snappedOffsetReference) const;

    LayoutRoundedRect m_borderRect;
    LayoutRoundedRect m_innerEdgeRect;
    RectEdges<LayoutUnit> m_borderWidths;
    // Only set when border-shape is not none; used to resolve the margin-box and content-box geometry boxes.
    RectEdges<LayoutUnit> m_margins;
    RectEdges<LayoutUnit> m_padding;
    RectCorners<float> m_cornerCurvatures { 1.0f, 1.0f, 1.0f, 1.0f };

    std::optional<LayoutRoundedRect> m_offsetReferenceRect;

    void applyBorderShapeStyle(const UsedStyle&);
    // The geometry which a border-shape's paths are resolved against. These are the border box, padding box and border widths of the
    // element, which for an offset shape differ from the shape's own rects.
    struct BorderShapeReference {
        LayoutRect borderRect;
        LayoutRect paddingRect;
        RectEdges<LayoutUnit> borderWidths;
        RectEdges<LayoutUnit> margins;
        RectEdges<LayoutUnit> padding;
    };
    // How the edges of an offset border-shape are derived from the outer edge of the border-shape.
    struct OffsetFromBorderShape {
        BorderShapeReference reference;
        float outerEdgeOffset { 0 };
        float innerEdgeOffset { 0 };
    };

    BorderShapeReference borderShapeReference() const;
    // The edges of the border-shape, before any offsetting.
    Path pathForBorderShapeOuterEdge(float deviceScaleFactor) const;
    Path pathForBorderShapeInnerEdge(float deviceScaleFactor) const;
    // The outer edge of the border-shape, offset outwards by `distance` (inwards if negative).
    Path pathForBorderShapeOuterEdgeOffsetBy(float distance, float deviceScaleFactor) const;
    std::optional<Path> offsetBorderShapeAnalytically(float distance, float deviceScaleFactor) const;
    FloatRect borderShapeReferenceRect(const PathOperation&, bool isInnerShape, float deviceScaleFactor) const;
    Path pathForBorderShape(const PathOperation&, bool isInnerShape, float deviceScaleFactor) const;
    // For a single border-shape, the area covered by the stroke. Null if the platform can't compute it.
    std::optional<Path> strokeAreaPath(float deviceScaleFactor) const;
    std::optional<Path> computeStrokeAreaPath(float deviceScaleFactor) const;

    // From the `border-shape` property. Both null when the property is `none`; the inner one is only set for the two-shape form.
    RefPtr<PathOperation> m_outerPathOperation;
    RefPtr<PathOperation> m_innerPathOperation;
    Style::ZoomFactor m_zoom { Style::ZoomFactor::none() };
    // https://drafts.csswg.org/css-borders-4/#border-shape-relevant-side
    BoxSide m_relevantSideForBorderShape { BoxSide::Top };

    // Computing the stroke area involves path stroking and boolean operations, and is needed several times when painting,
    // so cache it. Reset whenever the geometry or border-shape changes.
    struct StrokeAreaCache {
        float deviceScaleFactor;
        std::optional<Path> path;
    };
    mutable std::optional<StrokeAreaCache> m_strokeAreaCache;

    std::optional<OffsetFromBorderShape> m_offsetFromBorderShape;
    float m_innerEdgeOffset { 0 };
};

} // namespace Paint
} // namespace WebCore
