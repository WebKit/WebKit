/*
 * Copyright (C) 2021, 2022, 2023, 2024 Igalia S.L.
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
#include "NativeImage.h"
#include "PatternAttributes.h"
#include "RenderSVGResourcePaintServer.h"
#include "SVGPatternElement.h"
#include <wtf/Vector.h>
#include <wtf/WeakHashMap.h>

class Pattern;

namespace WebCore {

class RenderSVGResourcePattern final : public RenderSVGResourcePaintServer {
    WTF_MAKE_TZONE_ALLOCATED(RenderSVGResourcePattern);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSVGResourcePattern);
public:
    RenderSVGResourcePattern(SVGElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderSVGResourcePattern();

    inline SVGPatternElement& patternElement() const;

    bool prepareFillOperation(GraphicsContext&, const RenderLayerModelObject&, const Style::ComputedStyle&) final;
    bool prepareStrokeOperation(GraphicsContext&, const RenderLayerModelObject&, const Style::ComputedStyle&) final;

    enum class SuppressRepaint { Yes, No };
    void invalidatePattern(SuppressRepaint suppressRepaint = SuppressRepaint::No)
    {
        m_attributes = std::nullopt;
        m_tiles.clear();
        if (suppressRepaint == SuppressRepaint::No)
            repaintAllClients();
    }

    void invalidateCache() final { invalidatePattern(SuppressRepaint::Yes); }

private:
    bool requiresLayer() const final { return true; }
    void styleDidChange(Style::Difference, const Style::ComputedStyle* oldStyle) final;

protected:
    RefPtr<const Pattern> buildPattern(GraphicsContext&, const RenderLayerModelObject&, const std::optional<AffineTransform>& nonScalingStrokeTransform = std::nullopt);

    void collectPatternAttributesIfNeeded();

    bool buildTileImageTransform(const RenderElement&, const PatternAttributes&, const SVGPatternElement&, FloatRect& patternBoundaries, AffineTransform& tileImageTransform) const;

    RefPtr<ImageBuffer> createTileImage(GraphicsContext&, const PatternAttributes&, const FloatSize&, const FloatSize& scale, const AffineTransform& tileImageTransform) const;

    void removeReferencingCSSClient(const RenderElement&) override;

    std::optional<PatternAttributes> m_attributes;

    struct CachedTile {
        FloatSize absoluteScale;
        Ref<NativeImage> image;
        AffineTransform patternSpaceTransform;
    };
    struct CachedTiles {
        FloatRect objectBoundingBox;
        Vector<CachedTile, 1> tiles;
    };
    SingleThreadWeakHashMap<const RenderLayerModelObject, CachedTiles> m_tiles;
};

}

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSVGResourcePattern, isRenderSVGResourcePattern())
