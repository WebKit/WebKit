/*
 * Copyright (C) 2004, 2005, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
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
#include "SVGAnimatedPropertyImpl.h"
#include "SVGElement.h"
#include "SVGTests.h"
#include "SVGTransformList.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class Path;
class SVGRect;
class SVGMatrix;

enum class CTMScope : bool {
    NearestViewportScope, // Used for getCTM()
    ScreenScope // Used for getScreenCTM()
};

enum class StyleUpdateStrategy : bool { Disallow, Allow };

class SVGGraphicsElement : public SVGElement, public SVGTests {
    WTF_MAKE_TZONE_ALLOCATED(SVGGraphicsElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGGraphicsElement);
public:
    virtual ~SVGGraphicsElement();

    Ref<SVGMatrix> getCTMForBindings();
    AffineTransform getCTM(StyleUpdateStrategy = StyleUpdateStrategy::Allow);

    Ref<SVGMatrix> getScreenCTMForBindings();
    AffineTransform getScreenCTM(StyleUpdateStrategy = StyleUpdateStrategy::Allow);

    AffineTransform localCoordinateSpaceTransform(CTMScope) const override { return animatedLocalTransform(); }
    AffineTransform animatedLocalTransform() const;
    AffineTransform* ensureSupplementalTransform() override;
    AffineTransform* supplementalTransform() const LIFETIME_BOUND override { return m_supplementalTransform.get(); }

    const AffineTransform& concatenatedTransform() const LIFETIME_BOUND
    {
        if (!m_cachedConcatenatedTransform)
            m_cachedConcatenatedTransform = transform().concatenate().value_or(AffineTransform { });
        return *m_cachedConcatenatedTransform;
    }
    void invalidateConcatenatedTransformCache() const { m_cachedConcatenatedTransform = std::nullopt; }

    virtual bool hasTransformRelatedAttributes() const { return !concatenatedTransform().isIdentity() || m_supplementalTransform; }
    virtual bool mapsTransformAttributeToStyle() const { return true; }

    Ref<SVGRect> getBBoxForBindings();
    virtual FloatRect getBBox(StyleUpdateStrategy = StyleUpdateStrategy::Allow);

    NODELETE static SVGElement* nearestViewportElement(const SVGElement*);

    bool shouldIsolateBlending() const { return m_shouldIsolateBlending; }
    void setShouldIsolateBlending(bool isolate) { m_shouldIsolateBlending = isolate; }

    // "base class" methods for all the elements which render as paths
    virtual Path toClipPath();
    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) override;

    size_t approximateMemoryCost() const override { return sizeof(*this); }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGGraphicsElement, SVGElement, SVGTests>;

    const SVGTransformList& transform() const LIFETIME_BOUND { return m_transform->currentValue(); }
    SVGAnimatedTransformList& transformAnimated() LIFETIME_BOUND { return m_transform; }

protected:
    SVGGraphicsElement(const QualifiedName&, Document&, const SVGPropertyRegistry&, OptionSet<TypeFlag> = { });

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;
    void collectExtraStyleForPresentationalHints(MutableStyleProperties&) override;
    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) override;
    void didAttachRenderers() override;

    void invalidateResourceImageBuffersIfNeeded();

private:
    bool isSVGGraphicsElement() const override { return true; }

    static FloatRect computeBBox(SVGElement*, StyleUpdateStrategy);
    static AffineTransform computeCTM(SVGElement*, CTMScope, StyleUpdateStrategy);

    // Used by <animateMotion>
    const std::unique_ptr<AffineTransform> m_supplementalTransform;

    mutable std::optional<AffineTransform> m_cachedConcatenatedTransform;

    // Used to isolate blend operations caused by masking.
    bool m_shouldIsolateBlending { false };

    const Ref<SVGAnimatedTransformList> m_transform;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::SVGGraphicsElement)
    static bool isType(const WebCore::SVGElement& element) { return element.isSVGGraphicsElement(); }
    static bool isType(const WebCore::Node& node)
    {
        auto* svgElement = dynamicDowncast<WebCore::SVGElement>(node);
        return svgElement && isType(*svgElement);
    }
SPECIALIZE_TYPE_TRAITS_END()
