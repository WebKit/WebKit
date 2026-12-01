/*
 * Copyright (C) Research In Motion Limited 2009-2010. All rights reserved.
 * Copyright (C) 2021, 2022, 2023 Igalia S.L.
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

#include "AffineTransform.h"
#include "FloatRect.h"
#include "ImageBuffer.h"
#include "RenderSVGResourceContainer.h"
#include "SVGUnitTypes.h"
#include <wtf/Vector.h>
#include <wtf/WeakHashMap.h>

namespace WebCore {

class GraphicsContext;
class SVGMaskElement;

struct ImageDrawDescriptor;

class RenderSVGResourceMasker final : public RenderSVGResourceContainer {
    WTF_MAKE_TZONE_ALLOCATED(RenderSVGResourceMasker);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSVGResourceMasker);
public:
    RenderSVGResourceMasker(SVGMaskElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderSVGResourceMasker();

    inline SVGMaskElement& maskElement() const;

    void applyMask(PaintInfo&, const RenderLayerModelObject& targetRenderer, const LayoutPoint& adjustedPaintOffset);

    FloatRect resourceBoundingBox(const RenderObject&, RepaintRectCalculation);

    inline SVGUnitTypes::SVGUnitType maskUnits() const;
    inline SVGUnitTypes::SVGUnitType maskContentUnits() const;

    void invalidateMask()
    {
        m_masker.clear();
    }

    void clearRenderingCaches() final
    {
        RenderSVGResourceContainer::clearRenderingCaches();
        invalidateMask();
        repaintAllClients();
    }

    void removeReferencingCSSClient(const RenderElement&) final;

    bool drawContentIntoContext(GraphicsContext&, const FloatRect& objectBoundingBox);
    bool drawContentIntoContext(GraphicsContext&, const FloatRect& destinationRect, const FloatRect& sourceRect, const ImageDrawDescriptor&);

private:
    void element() const = delete;

    FloatRect maskBoundsInLocalCoordinates(const FloatRect& targetBoundingBox, RepaintRectCalculation);

    void clearCacheBeforeLayout() final { invalidateMask(); }

    bool requiresLayer() const final { return true; }
    ASCIILiteral renderName() const final { return "RenderSVGResourceMasker"_s; }
    struct CachedMask {
        AffineTransform absoluteTransformWithoutTranslation;
        Ref<ImageBuffer> image;
    };
    struct CachedMasks {
        FloatRect objectBoundingBox;
        FloatRect decoratedBounds;
        Vector<CachedMask, 1> masks;
    };
    SingleThreadWeakHashMap<const RenderLayerModelObject, CachedMasks> m_masker;
};

}

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSVGResourceMasker, isRenderSVGResourceMasker())
