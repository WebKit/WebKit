/*
 * Copyright (C) 2004, 2005, 2007 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2009-2016 Google, Inc. All rights reserved.
 * Copyright (C) 2009 Apple Inc. All rights reserved.
 * Copyright (C) 2020, 2021, 2022 Igalia S.L.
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

#pragma once

#include "FloatRect.h"
#include "RenderReplaced.h"
#include "SVGBoundingBoxComputation.h"

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorSVGClassifier.h>
#endif

namespace WebCore {

class RenderSVGViewportContainer;
class SVGSVGElement;

class RenderSVGRoot final : public RenderReplaced {
    WTF_MAKE_TZONE_ALLOCATED(RenderSVGRoot);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSVGRoot);
public:
    void paint(PaintInfo&, const LayoutPoint&);
    bool nodeAtPoint(const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction);

    RenderSVGRoot(SVGSVGElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderSVGRoot();

    NODELETE SVGSVGElement& svgSVGElement() const;
    FloatSize computeViewportSize() const;

    bool isEmbeddedThroughSVGImage() const;
    NODELETE bool isEmbeddedThroughFrameContainingSVGDocument() const;

    FloatSize computeIntrinsicSize() const;
    void naturalSizeAttributeChanged();
    FloatSize preferredAspectRatioAsSize() const final;
    bool hasIntrinsicAspectRatio() const final;

    bool isLayoutSizeChanged() const { return m_isLayoutSizeChanged; }
    bool isInLayout() const { return m_inLayout; }

    IntSize containerSize() const { return m_containerSize; }
    void setContainerSize(const IntSize& containerSize) { m_containerSize = containerSize; }

    NODELETE bool hasRelativeDimensions() const final;

    NODELETE bool shouldApplyViewportClip() const;

    FloatRect objectBoundingBox() const final
    {
        updateSVGTransformDependentBoundingBoxesIfNeeded();
        return m_objectBoundingBox;
    }
    FloatRect objectBoundingBoxWithoutTransforms() const final { return m_objectBoundingBoxWithoutTransforms; }
    FloatRect strokeBoundingBox() const final;

    void invalidateCachedSVGTransformDependentBoundingBoxes() final { m_transformDependentBoundingBoxesDirty = true; }
    FloatRect repaintRectInLocalCoordinates(RepaintRectCalculation = RepaintRectCalculation::Fast) const final { return SVGBoundingBoxComputation::computeRepaintBoundingBox(*this); }
    FloatRect decoratedBoundingBox() const final { return SVGBoundingBoxComputation::computeDecoratedBoundingBox(*this); }

    LayoutRect visualOverflowRectEquivalent() const
    {
        if (!m_cachedVisualOverflowRect)
            m_cachedVisualOverflowRect = SVGBoundingBoxComputation::computeVisualOverflowRect(*this);
        return *m_cachedVisualOverflowRect;
    }

    void invalidateCachedVisualOverflowRect() final { m_cachedVisualOverflowRect = std::nullopt; }

    NODELETE RenderSVGViewportContainer* viewportContainer() const;

#if ENABLE(ADAPTIVE_DARK_MODE)
    AXCustomColorSVGClassifier::Characteristics axCustomColorModeCharacteristics() const { return m_axCustomColorModeCharacteristics; }
    void setAXCustomColorModeCharacteristics(const AXCustomColorSVGClassifier::Characteristics& characteristics) { m_axCustomColorModeCharacteristics = characteristics; }
#endif

private:
    LayoutSize intrinsicSizeWithDefaults() const;

    void paintContentsAndDecorations(PaintInfo&, const LayoutPoint&);
    void element() const = delete;

    ASCIILiteral renderName() const final { return "RenderSVGRoot"_s; }

    NaturalDimensions zoomedNaturalDimensions() const final;

    bool requiresLayer() const final { return true; }

    bool updateLayoutSizeIfNeeded();
    bool paintingAffectedByExternalOffset() const;

    // To prevent certain legacy code paths to hit assertions in debug builds, when switching off LBSE (during the teardown of the LBSE tree).
    NODELETE std::optional<FloatRect> computeFloatVisibleRectInContainer(const FloatRect&, const RenderLayerModelObject*, const VisibleRectContext&, VisibleRectState) const final;

    LayoutUnit computeReplacedLogicalWidth(IsComputingIntrinsicSize  = IsComputingIntrinsicSize::No) const final;
    LayoutUnit computeReplacedLogicalHeight(std::optional<LayoutUnit> estimatedUsedWidth = std::nullopt) const final;
    void layout() final;
    void layoutChildren();
    void paintContents(PaintInfo&, const LayoutPoint&);

    void willBeDestroyed() final;

    void updateFromStyle() final;
    bool needsHasSVGTransformFlags() const final;
    void updateLayerTransform() final;

    LayoutRect overflowClipRect(const LayoutPoint& location, OverlayScrollbarSizeRelevancy = OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize, PaintPhase = PaintPhase::BlockBackground) const final;

    void mapLocalToContainer(const RenderLayerModelObject* ancestorContainer, TransformState&, OptionSet<MapCoordinatesMode>, bool* wasFixed) const final;

    void absoluteQuads(Vector<FloatQuad>&, bool* wasFixed) const final;

    bool canBeSelectionLeaf() const final { return false; }
    bool canHaveChildren() const final { return true; }

    bool m_inLayout { false };
    bool m_isLayoutSizeChanged { false };
    mutable bool m_transformDependentBoundingBoxesDirty { false };

    // See RenderSVGContainer: lazily recompute the transform-dependent bounding boxes when a
    // descendant transform changed via the deferred (layout-free) SVG transform-attribute flush.
    void updateSVGTransformDependentBoundingBoxesIfNeeded() const;

    IntSize m_containerSize;
    mutable FloatRect m_objectBoundingBox;
    FloatRect m_objectBoundingBoxWithoutTransforms;
    mutable Markable<FloatRect> m_strokeBoundingBox;
    mutable std::optional<LayoutRect> m_cachedVisualOverflowRect;
#if ENABLE(ADAPTIVE_DARK_MODE)
    AXCustomColorSVGClassifier::Characteristics m_axCustomColorModeCharacteristics;
#endif
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSVGRoot, isRenderSVGRoot())
