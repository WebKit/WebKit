/*
 * Copyright (C) 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#include "ImageBuffer.h"
#include "LegacyRenderSVGResourceContainer.h"
#include "Pattern.h"
#include "PatternAttributes.h"
#include "SVGPatternElement.h"
#include <memory>
#include <wtf/HashMap.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

class PatternData : public RefCounted<PatternData> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(PatternData);
public:
    static Ref<PatternData> create(Ref<const Pattern>&& pattern, const AffineTransform& transform)
    {
        return adoptRef(*new PatternData(WTF::move(pattern), transform));
    }

    const Pattern& pattern() const LIFETIME_BOUND { return m_pattern; }
    const AffineTransform& transform() const LIFETIME_BOUND { return m_transform; }

    // The pattern for a non-scaling stroke. The fill keeps using pattern().
    const Pattern* nonScalingStrokePattern() const LIFETIME_BOUND { return m_nonScalingStrokePattern.get(); }
    void setNonScalingStrokePattern(Ref<const Pattern>&& pattern) { m_nonScalingStrokePattern = WTF::move(pattern); }

private:
    PatternData(Ref<const Pattern>&& pattern, const AffineTransform& transform)
        : m_pattern(WTF::move(pattern))
        , m_transform(transform)
    {
    }

    const Ref<const Pattern> m_pattern;
    const AffineTransform m_transform;
    RefPtr<const Pattern> m_nonScalingStrokePattern;
};

class LegacyRenderSVGResourcePattern final : public LegacyRenderSVGResourceContainer {
    WTF_MAKE_TZONE_ALLOCATED(LegacyRenderSVGResourcePattern);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(LegacyRenderSVGResourcePattern);
public:
    LegacyRenderSVGResourcePattern(SVGPatternElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~LegacyRenderSVGResourcePattern();

    NODELETE SVGPatternElement& patternElement() const;

    void removeAllClientsFromCache() override;
    void removeAllClientsFromCacheAndMarkForInvalidationIfNeeded(bool markForInvalidation, SingleThreadWeakHashSet<RenderObject>* visitedRenderers) override;
    void removeClientFromCache(RenderElement&) override;

    OptionSet<ApplyResult> applyResource(RenderElement&, const Style::ComputedStyle&, GraphicsContext*&, OptionSet<RenderSVGResourceMode>) override;
    void postApplyResource(RenderElement&, GraphicsContext*&, OptionSet<RenderSVGResourceMode>, const Path*, const RenderElement*) override;
    FloatRect resourceBoundingBox(const RenderObject&, RepaintRectCalculation) override { return FloatRect(); }

    RenderSVGResourceType resourceType() const override { return PatternResourceType; }

    void collectPatternAttributes(PatternAttributes&) const;

private:
    void element() const = delete;
    ASCIILiteral renderName() const override { return "RenderSVGResourcePattern"_s; }

    bool buildTileImageTransform(RenderElement&, const PatternAttributes&, const SVGPatternElement&, FloatRect& patternBoundaries, AffineTransform& tileImageTransform) const;

    RefPtr<ImageBuffer> createTileImage(GraphicsContext&, const FloatSize&, const FloatSize& scale, const AffineTransform& tileImageTransform, const PatternAttributes&) const;

    PatternData* buildPattern(RenderElement&, OptionSet<RenderSVGResourceMode>, GraphicsContext&);

    PatternAttributes m_attributes;
    HashMap<SingleThreadWeakRef<RenderElement>, Ref<PatternData>> m_patternMap;
    bool m_shouldCollectPatternAttributes { true };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::LegacyRenderSVGResourcePattern)
    static bool isType(const WebCore::LegacyRenderSVGResource& resource) { return resource.resourceType() == WebCore::PatternResourceType; }
    static bool isType(const WebCore::LegacyRenderSVGResourceContainer& resource) { return resource.resourceType() == WebCore::PatternResourceType; }
SPECIALIZE_TYPE_TRAITS_END()
