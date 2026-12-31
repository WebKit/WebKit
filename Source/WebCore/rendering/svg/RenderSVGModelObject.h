/*
 * Copyright (c) 2009 Google Inc. All rights reserved.
 * Copyright (C) 2020, 2021, 2022 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/FloatPoint3D.h>
#include <WebCore/RenderBox.h>
#include <WebCore/RenderLayerModelObject.h>
#include <WebCore/SVGBoundingBoxComputation.h>
#include <WebCore/SVGRenderSupport.h>

namespace WebCore {

// Most renderers in the SVG rendering tree will inherit from this class
// but not all. LegacyRenderSVGForeignObject, RenderSVGBlock, etc. inherit from
// existing RenderBlock classes, that all inherit from RenderLayerModelObject
// directly, without RenderSVGModelObject inbetween. Therefore code which
// needs to be shared between all SVG renderers goes to RenderLayerModelObject.
class SVGElement;

class RenderSVGModelObject : public RenderLayerModelObject {
    WTF_MAKE_TZONE_ALLOCATED(RenderSVGModelObject);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSVGModelObject);
public:
    virtual void paint(PaintInfo&, const LayoutPoint&) = 0;
    virtual bool nodeAtPoint(const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction) = 0;

    virtual ~RenderSVGModelObject();

    bool requiresLayer() const override;

    static bool clipsSubtree(const RenderElement&); // Defined in RenderSVGModelObjectInlines.h.

    static bool checkIntersection(RenderElement*, const FloatRect&);
    static bool checkEnclosure(RenderElement*, const FloatRect&);

    inline SVGElement& element() const;

    void updateCachedNominalTransform() final;

    LayoutRect currentSVGLayoutRect() const { return m_layoutRect; }
    void setCurrentSVGLayoutRect(const LayoutRect& layoutRect) { m_layoutRect = layoutRect; }

    LayoutPoint currentSVGLayoutLocation() const final { return m_layoutRect.location(); }
    void setCurrentSVGLayoutLocation(const LayoutPoint& location) final { m_layoutRect.setLocation(location); }

    // Mimic the RenderBox accessors - by sharing the same terminology the painting / hit testing / layout logic is
    // similar to read compared to non-SVG renderers such as RenderBox & friends.
    LayoutRect borderBoxRectEquivalent() const { return { LayoutPoint(), m_layoutRect.size() }; }
    LayoutRect frameRectEquivalent() const { return m_layoutRect; }
    LayoutSize locationOffsetEquivalent() const { return toLayoutSize(currentSVGLayoutLocation()); }

    LayoutRect visualOverflowRectEquivalent() const { return cachedVisualOverflowRects().repaintBoundingBoxClippedToViewport; }

    std::optional<LayoutRect> cachedVisualOverflowRectIfAvailable() const
    {
        if (!m_cachedVisualOverflowRect)
            return std::nullopt;
        return m_cachedVisualOverflowRect->repaintBoundingBoxClippedToViewport;
    }

    void updateCachedVisualOverflowRect() const
    {
        auto repaintBoundingBox = SVGBoundingBoxComputation::computeVisualOverflowRectIgnoringViewportClip(*this);
        auto repaintBoundingBoxClippedToViewport = repaintBoundingBox;
        bool hasForeignObjectWithVisibleOverflow = false;
        if (hasNonVisibleOverflow()) {
            repaintBoundingBoxClippedToViewport.intersect(overflowClipRect(LayoutPoint()));
            hasForeignObjectWithVisibleOverflow = containsForeignObjectWithVisibleOverflow();
        }
        m_cachedVisualOverflowRect = CachedVisualOverflowRects { repaintBoundingBoxClippedToViewport, repaintBoundingBox, hasForeignObjectWithVisibleOverflow };
    }

    bool hasVisualOverflow() const { return !borderBoxRectEquivalent().contains(visualOverflowRectEquivalent()); }

    // For RenderLayer only
    LayoutPoint topLeftLocationEquivalent() const { return currentSVGLayoutLocation(); }
    virtual LayoutRect overflowClipRect(const LayoutPoint& location, OverlayScrollbarSizeRelevancy = OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize, PaintPhase = PaintPhase::BlockBackground) const;
    LayoutRect overflowClipRectForPainting(const LayoutPoint& location, OverlayScrollbarSizeRelevancy = OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize, PaintPhase = PaintPhase::BlockBackground) const;
    LayoutRect overflowClipRectForChildLayers(const LayoutPoint& location, OverlayScrollbarSizeRelevancy relevancy) { return overflowClipRectForPainting(location, relevancy); }

    Path computeClipPathGeometry() const;
    AffineTransform computeClipChildUserSpaceTransform() const;
    virtual void addFocusRingRects(Vector<LayoutRect>&, const LayoutPoint& additionalOffset, const RenderLayerModelObject* paintContainer) const;

    void invalidateCachedVisualOverflowRect() override { m_cachedVisualOverflowRect = std::nullopt; }

    std::optional<FloatPoint3D> cachedTransformOriginForReferenceBox(const Style::ComputedStyle&, const FloatRect& referenceBox) const override;
    void invalidateCachedTransformOrigin() const { m_cachedTransformOrigin = std::nullopt; }

protected:
    RenderSVGModelObject(Type, Document&, UniqueRef<Style::ComputedStyle>&&, OptionSet<SVGModelObjectFlag> = { });
    RenderSVGModelObject(Type, SVGElement&, UniqueRef<Style::ComputedStyle>&&, OptionSet<SVGModelObjectFlag> = { });

    void updateFromStyle() override;

    RepaintRects localRectsForRepaint(RepaintOutlineBounds) const override;
    std::optional<RepaintRects> computeVisibleRectsInContainer(const RepaintRects&, const RenderLayerModelObject* container, const VisibleRectContext&, VisibleRectState) const override;
    void mapAbsoluteToLocalPoint(OptionSet<MapCoordinatesMode>, TransformState&) const override;
    void mapLocalToContainer(const RenderLayerModelObject* ancestorContainer, TransformState&, OptionSet<MapCoordinatesMode>, bool* wasFixed) const final;
    LayoutRect outlineBoundsForRepaint(const RenderLayerModelObject* repaintContainer, const RenderGeometryMap* = nullptr) const final;
    CheckedPtr<const RenderElement> pushMappingToContainer(const RenderLayerModelObject*, RenderGeometryMap&) const override;
    LayoutSize offsetFromContainer(const RenderElement&, const LayoutPoint&, bool* offsetDependsOnPoint = nullptr) const override;

    void boundingRects(Vector<LayoutRect>&, const LayoutPoint& accumulatedOffset) const override;
    void absoluteQuads(Vector<FloatQuad>&, bool* wasFixed) const override;

    void paintSVGOutline(PaintInfo&, const LayoutPoint& adjustedPaintOffset);

    // Returns false if the rect has no intersection with the applied clip rect. When the context specifies edge-inclusive
    // intersection, this return value allows distinguishing between no intersection and zero-area intersection.
    bool applyCachedClipAndScrollPosition(RepaintRects&, const RenderLayerModelObject* container, const VisibleRectContext&) const final;

    struct CachedVisualOverflowRects {
        LayoutRect repaintBoundingBoxClippedToViewport;
        LayoutRect repaintBoundingBox;
        bool hasForeignObjectWithVisibleOverflow { false };
    };
    mutable std::optional<CachedVisualOverflowRects> m_cachedVisualOverflowRect;

private:
    NODELETE LayoutSize cachedSizeForOverflowClip() const;
    const CachedVisualOverflowRects& cachedVisualOverflowRects() const
    {
        if (!m_cachedVisualOverflowRect)
            updateCachedVisualOverflowRect();
        return *m_cachedVisualOverflowRect;
    }
    bool containsForeignObjectWithVisibleOverflow() const;

    bool isInsideSVGResourceContainer() const;

    std::optional<AffineTransform> cachedNominalTransform() const final { return m_cachedNominalTransform; }

    LayoutRect m_layoutRect;
    std::optional<AffineTransform> m_cachedNominalTransform;

    mutable std::optional<FloatPoint3D> m_cachedTransformOrigin;
    mutable FloatRect m_cachedTransformOriginBox;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSVGModelObject, isRenderSVGModelObject())
