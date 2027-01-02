/*
 * Copyright (C) 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "SVGGradientElement.h"
#include "StyleAppleColorFilter.h"
#include <memory>
#include <wtf/HashMap.h>

namespace WebCore {

class GraphicsContext;

class GradientData : public RefCounted<GradientData> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(GradientData);
public:
    static Ref<GradientData> create() { return adoptRef(*new GradientData); }

    struct Inputs {
        friend bool operator==(const Inputs&, const Inputs&) = default;

        std::optional<FloatRect> objectBoundingBox;
        float textPaintingScale = 1;
    };

    bool invalidate(const Inputs& inputs)
    {
        if (m_inputs != inputs) {
            m_gradient = nullptr;
            m_userspaceTransform = AffineTransform();
            m_inputs = inputs;
        }
        return !m_gradient;
    }

    const Inputs& inputs() const LIFETIME_BOUND { return m_inputs; }

    const Gradient* gradient() const LIFETIME_BOUND { return m_gradient.get(); }
    void setGradient(Ref<const Gradient>&& gradient) { m_gradient = WTF::move(gradient); }

    const AffineTransform& userspaceTransform() const LIFETIME_BOUND { return m_userspaceTransform; }
    void setUserspaceTransform(const AffineTransform& userspaceTransform) { m_userspaceTransform = userspaceTransform; }

private:
    GradientData() = default;

    RefPtr<const Gradient> m_gradient;
    AffineTransform m_userspaceTransform;
    Inputs m_inputs;
};

class GradientApplier {
public:
    GradientApplier() = default;
    virtual ~GradientApplier() = default;

    virtual bool applyResource(RenderElement&, const Style::ComputedStyle&, GraphicsContext*&, const GradientData&, OptionSet<RenderSVGResourceMode>) = 0;
    virtual void postApplyResource(RenderElement&, GraphicsContext*&, const GradientData&, SVGUnitTypes::SVGUnitType gradientUnits, const AffineTransform& gradientTransform, OptionSet<RenderSVGResourceMode>, const Path*, const RenderElement*) = 0;
};

class LegacyRenderSVGResourceGradient : public LegacyRenderSVGResourceContainer {
    WTF_MAKE_TZONE_ALLOCATED(LegacyRenderSVGResourceGradient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(LegacyRenderSVGResourceGradient);
public:
    virtual ~LegacyRenderSVGResourceGradient();

    inline SVGGradientElement& gradientElement() const; // Defined in LegacyRenderSVGResourceGradientInlines.h

    void removeAllClientsFromCache() final;
    void removeAllClientsFromCacheAndMarkForInvalidationIfNeeded(bool markForInvalidation, SingleThreadWeakHashSet<RenderObject>* visitedRenderers) override;
    void removeClientFromCache(RenderElement&) final;

    OptionSet<ApplyResult> applyResource(RenderElement&, const Style::ComputedStyle&, GraphicsContext*&, OptionSet<RenderSVGResourceMode>) final;
    void postApplyResource(RenderElement&, GraphicsContext*&, OptionSet<RenderSVGResourceMode>, const Path*, const RenderElement*) final;
    FloatRect resourceBoundingBox(const RenderObject&, RepaintRectCalculation) final { return FloatRect(); }

protected:
    LegacyRenderSVGResourceGradient(Type, SVGGradientElement&, UniqueRef<Style::ComputedStyle>&&);

    static GradientColorStops stopsByApplyingColorFilter(const GradientColorStops&, const Style::ComputedStyle&);
    NODELETE static GradientSpreadMethod platformSpreadMethodFromSVGType(SVGSpreadMethodType);
    NODELETE ColorInterpolationMethod gradientColorInterpolationMethod() const;

private:
    void element() const = delete;

    GradientData::Inputs computeInputs(RenderElement&, OptionSet<RenderSVGResourceMode>);
    GradientData* gradientDataForRenderer(RenderElement&, const Style::ComputedStyle&, OptionSet<RenderSVGResourceMode>);
    Ref<const Gradient> gradientForStyle(const Style::ComputedStyle&);

    virtual SVGUnitTypes::SVGUnitType gradientUnits() const = 0;
    virtual AffineTransform gradientTransform() const = 0;
    virtual bool collectGradientAttributes() = 0;
    virtual Ref<const Gradient> buildGradient(const Style::ComputedStyle&) const = 0;

    HashMap<SingleThreadWeakRef<RenderElement>, Ref<GradientData>> m_gradientMap;
    RefPtr<const Gradient> m_gradient;
    Style::AppleColorFilter m_gradientColorFilter { CSS::Keyword::None { } };

    std::unique_ptr<GradientApplier> m_gradientApplier;
    bool m_shouldCollectGradientAttributes { true };
};

} // namespace WebCore
