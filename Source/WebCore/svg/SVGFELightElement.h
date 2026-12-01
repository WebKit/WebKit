/*
 * Copyright (C) 2004, 2005 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006 Rob Buis <buis@kde.org>
 * Copyright (C) 2005 Oliver Hunt <oliver@nerget.com>
 * Copyright (C) 2018-2022 Apple Inc. All rights reserved.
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

#include "LightSource.h"
#include "SVGAnimatedPropertyImpl.h"
#include "SVGElement.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class SVGFELightElement : public SVGElement {
    WTF_MAKE_TZONE_ALLOCATED(SVGFELightElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGFELightElement);
public:
    virtual Ref<LightSource> lightSource() const = 0;
    NODELETE static SVGFELightElement* findLightElement(const SVGElement*);

    float azimuth() const { return m_azimuth->currentValue(); }
    float elevation() const { return m_elevation->currentValue(); }
    float x() const { return m_x->currentValue(); }
    float y() const { return m_y->currentValue(); }
    float z() const { return m_z->currentValue(); }
    float pointsAtX() const { return m_pointsAtX->currentValue(); }
    float pointsAtY() const { return m_pointsAtY->currentValue(); }
    float pointsAtZ() const { return m_pointsAtZ->currentValue(); }
    float specularExponent() const { return m_specularExponent->currentValue(); }
    float limitingConeAngle() const { return m_limitingConeAngle->currentValue(); }

    SVGAnimatedNumber& azimuthAnimated() LIFETIME_BOUND { return m_azimuth; }
    SVGAnimatedNumber& elevationAnimated() LIFETIME_BOUND { return m_elevation; }
    SVGAnimatedNumber& xAnimated() LIFETIME_BOUND { return m_x; }
    SVGAnimatedNumber& yAnimated() LIFETIME_BOUND { return m_y; }
    SVGAnimatedNumber& zAnimated() LIFETIME_BOUND { return m_z; }
    SVGAnimatedNumber& pointsAtXAnimated() LIFETIME_BOUND { return m_pointsAtX; }
    SVGAnimatedNumber& pointsAtYAnimated() LIFETIME_BOUND { return m_pointsAtY; }
    SVGAnimatedNumber& pointsAtZAnimated() LIFETIME_BOUND { return m_pointsAtZ; }
    SVGAnimatedNumber& specularExponentAnimated() LIFETIME_BOUND { return m_specularExponent; }
    SVGAnimatedNumber& limitingConeAngleAnimated() LIFETIME_BOUND { return m_limitingConeAngle; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGFELightElement, SVGElement>;

protected:
    SVGFELightElement(const QualifiedName&, Document&);

    bool rendererIsNeeded(const Style::ComputedStyle&) override { return false; }

private:
    static constexpr float initialSpecularExponentValue = 1;

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;
    void childrenChanged(const ChildChange&) override;

    const Ref<SVGAnimatedNumber> m_azimuth { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_elevation { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_x { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_y { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_z { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_pointsAtX { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_pointsAtY { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_pointsAtZ { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_specularExponent { SVGAnimatedNumber::create(this, initialSpecularExponentValue) };
    const Ref<SVGAnimatedNumber> m_limitingConeAngle { SVGAnimatedNumber::create(this) };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::SVGFELightElement)
    static bool isType(const WebCore::SVGElement& element)
    {
        return element.hasTagName(WebCore::SVGNames::feDistantLightTag)
            || element.hasTagName(WebCore::SVGNames::fePointLightTag)
            || element.hasTagName(WebCore::SVGNames::feSpotLightTag);
    }
SPECIALIZE_TYPE_TRAITS_END()
