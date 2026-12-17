/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2022 Apple Inc. All rights reserved.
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

#pragma once

#include "GraphicsTypes.h"
#include "RenderBoxModelObject.h"
#include "StyleZoomPrimitives.h"

namespace WebCore {

class GraphicsContext;
class FloatRoundedRect;

class UsedStyle;

namespace Style {
class ComputedStyle;
enum class ShadowStyle : bool;
}

namespace Paint {

enum BaseBackgroundColorUsage {
    BaseBackgroundColorUse,
    BaseBackgroundColorOnly,
    BaseBackgroundColorSkip
};

struct BackgroundImageGeometry {
    NODELETE BackgroundImageGeometry(const LayoutRect& destinationRect, const LayoutSize& tileSizeWithoutPixelSnapping, const LayoutSize& tileSize, const LayoutSize& phase, const LayoutSize& spaceSize, bool fixedAttachment);

    LayoutSize relativePhase() const
    {
        LayoutSize relativePhase = phase;
        relativePhase += destinationRect.location() - destinationOrigin;
        return relativePhase;
    }

    void clip(const LayoutRect& clipRect) { destinationRect.intersect(clipRect); }

    LayoutRect destinationRect;
    LayoutPoint destinationOrigin;
    LayoutSize tileSizeWithoutPixelSnapping;
    LayoutSize tileSize;
    LayoutSize phase;
    LayoutSize spaceSize;
    bool hasNonLocalGeometry; // Has background-attachment: fixed. Implies that we can't always cheaply compute destRect.
};

template<typename Layer>
struct FillLayerToPaint {
    const Layer& layer;
    bool isLast;
    Style::ZoomFactor zoom;
};

class BackgroundPainter {
public:
    BackgroundPainter(const RenderBoxModelObject&, const PaintInfo&);

    void setOverrideClip(FillBox overrideClip) { m_overrideClip = overrideClip; }
    void setOverrideOrigin(FillBox overrideOrigin) { m_overrideOrigin = overrideOrigin; }

    void paintBackground(const LayoutRect&, BleedAvoidance) const;

    void paintFillLayers(const Color&, const Style::BackgroundLayers&, Style::ZoomFactor, const LayoutRect&, BleedAvoidance, CompositeOperator, const RenderElement* backgroundObject = nullptr) const;
    void paintFillLayer(const Color&, const FillLayerToPaint<Style::BackgroundLayer>&, const LayoutRect&, BleedAvoidance, const InlineIterator::InlineBoxIterator&, const LayoutRect& backgroundImageStrip = { }, CompositeOperator = CompositeOperator::SourceOver, const RenderElement* backgroundObject = nullptr, BaseBackgroundColorUsage = BaseBackgroundColorUse) const;

    void paintFillLayers(const Color&, const Style::MaskLayers&, Style::ZoomFactor, const LayoutRect&, BleedAvoidance, CompositeOperator, const RenderElement* backgroundObject = nullptr) const;
    void paintFillLayer(const Color&, const FillLayerToPaint<Style::MaskLayer>&, const LayoutRect&, BleedAvoidance, const InlineIterator::InlineBoxIterator&, const LayoutRect& backgroundImageStrip = { }, CompositeOperator = CompositeOperator::SourceOver, const RenderElement* backgroundObject = nullptr, BaseBackgroundColorUsage = BaseBackgroundColorUse) const;

    enum class OuterShadowPainting : bool { Independent, GroupedWithShape };
    void paintBoxShadow(const LayoutRect&, const UsedStyle&, Style::ShadowStyle, RectEdges<bool> closedEdges = { true, true, true, true }, OuterShadowPainting = OuterShadowPainting::Independent) const;

    static bool paintsOwnBackground(const RenderBoxModelObject&);
    static BackgroundImageGeometry calculateFillLayerImageGeometry(const RenderBoxModelObject&, const RenderLayerModelObject* paintContainer, const Style::BackgroundLayer&, Style::ZoomFactor, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect);
    static BackgroundImageGeometry calculateFillLayerImageGeometry(const RenderBoxModelObject&, const RenderLayerModelObject* paintContainer, const Style::MaskLayer&, Style::ZoomFactor, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect);
    static BackgroundImageGeometry calculateFillLayerImageGeometry(const RenderBoxModelObject&, const RenderLayerModelObject* paintContainer, const Style::BackgroundLayer&, Style::ZoomFactor, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, float backingStoreScaleFactor, std::optional<FillBox> overrideOrigin = std::nullopt, const std::optional<LayoutRect>& paintingExtent = std::nullopt);
    static BackgroundImageGeometry calculateFillLayerImageGeometry(const RenderBoxModelObject&, const RenderLayerModelObject* paintContainer, const Style::MaskLayer&, Style::ZoomFactor, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, float backingStoreScaleFactor, std::optional<FillBox> overrideOrigin = std::nullopt, const std::optional<LayoutRect>& paintingExtent = std::nullopt);
    static void clipRoundedInnerRect(GraphicsContext&, const FloatRoundedRect& clipRect);
    static bool hasInsetBoxShadow(const Style::ComputedStyle&);
    static bool hasOuterBoxShadow(const Style::ComputedStyle&);
    static bool boxShadowShouldBeAppliedToBackground(const RenderBoxModelObject&, const LayoutPoint& paintOffset, BleedAvoidance, const InlineIterator::InlineBoxIterator&);

private:
    void paintRootBoxFillLayers() const;

    template<typename LayerList> void paintFillLayersImpl(const Color&, const LayerList&, Style::ZoomFactor, const LayoutRect&, BleedAvoidance, CompositeOperator, const RenderElement* backgroundObject = nullptr) const;
    template<typename Layer> void paintFillLayerImpl(const Color&, const FillLayerToPaint<Layer>&, const LayoutRect&, BleedAvoidance, const InlineIterator::InlineBoxIterator&, const LayoutRect& backgroundImageStrip = { }, CompositeOperator = CompositeOperator::SourceOver, const RenderElement* backgroundObject = nullptr, BaseBackgroundColorUsage = BaseBackgroundColorUse) const;
    template<typename Layer> static BackgroundImageGeometry calculateFillLayerImageGeometryImpl(const RenderBoxModelObject&, const RenderLayerModelObject* paintContainer, const Layer&, Style::ZoomFactor, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, float snappingScaleFactor, std::optional<FillBox> overrideOrigin = std::nullopt, const std::optional<LayoutRect>& paintingExtent = std::nullopt);
    template<typename Layer> static LayoutSize calculateFillTileSize(const RenderBoxModelObject&, const Layer&, Style::ZoomFactor, const LayoutSize& positioningAreaSize);

    NODELETE const Document& document() const;
    NODELETE const RenderView& view() const;
    NODELETE const RenderTreeDocumentState& documentState() const;

    const CheckedRef<const RenderBoxModelObject> m_renderer;
    const PaintInfo& m_paintInfo;
    std::optional<FillBox> m_overrideClip;
    std::optional<FillBox> m_overrideOrigin;
};

} // namespace Paint

// FIXME: Remove once all clients use Paint::BackgroundPainter.
using BackgroundPainter = Paint::BackgroundPainter;

} // namespace WebCore
