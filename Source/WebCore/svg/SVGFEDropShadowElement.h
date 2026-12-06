/*
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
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

#include "FEDropShadow.h"
#include <wtf/TZoneMalloc.h>
#include "SVGFilterPrimitiveStandardAttributes.h"

namespace WebCore {

class SVGFEDropShadowElement final : public SVGFilterPrimitiveStandardAttributes {
    WTF_MAKE_TZONE_ALLOCATED(SVGFEDropShadowElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGFEDropShadowElement);
public:
    static Ref<SVGFEDropShadowElement> create(const QualifiedName&, Document&);
    
    void setStdDeviation(float stdDeviationX, float stdDeviationY);

    RefPtr<StringImpl> in1() const { return m_in1->currentValue(); }
    float dx() const { return m_dx->currentValue(); }
    float dy() const { return m_dy->currentValue(); }
    float stdDeviationX() const { return m_stdDeviationX->currentValue(); }
    float stdDeviationY() const { return m_stdDeviationY->currentValue(); }

    SVGAnimatedString& in1Animated() LIFETIME_BOUND { return m_in1; }
    SVGAnimatedNumber& dxAnimated() LIFETIME_BOUND { return m_dx; }
    SVGAnimatedNumber& dyAnimated() LIFETIME_BOUND { return m_dy; }
    SVGAnimatedNumber& stdDeviationXAnimated() LIFETIME_BOUND { return m_stdDeviationX; }
    SVGAnimatedNumber& stdDeviationYAnimated() LIFETIME_BOUND { return m_stdDeviationY; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGFEDropShadowElement, SVGFilterPrimitiveStandardAttributes>;

private:
    SVGFEDropShadowElement(const QualifiedName&, Document&);

    static constexpr float initialDxValue = 2;
    static constexpr float initialDyValue = 2;
    static constexpr float initialStdDeviationValue = 2;

    void attributeChanged(const QualifiedName&, AtomStringImpl* oldValue, AtomStringImpl* newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;

    bool setFilterEffectAttribute(FilterEffect&, const QualifiedName&) override;
    Vector<RefPtr<AtomStringImpl>> filterEffectInputsNames() const override { return { AtomStringImpl::add(in1()) }; }
    bool isIdentity() const override;
    bool taintsOrigin() const override;
    IntOutsets outsets(const FloatRect& targetBoundingBox, SVGUnitTypes::SVGUnitType primitiveUnits) const override;
    RefPtr<FilterEffect> createFilterEffect(const FilterEffectVector&, const GraphicsContext& destinationContext) const override;

    const Ref<SVGAnimatedString> m_in1 { SVGAnimatedString::create(this) };
    const Ref<SVGAnimatedNumber> m_dx { SVGAnimatedNumber::create(this, initialDxValue) };
    const Ref<SVGAnimatedNumber> m_dy { SVGAnimatedNumber::create(this, initialDyValue) };
    const Ref<SVGAnimatedNumber> m_stdDeviationX { SVGAnimatedNumber::create(this, initialStdDeviationValue) };
    const Ref<SVGAnimatedNumber> m_stdDeviationY { SVGAnimatedNumber::create(this, initialStdDeviationValue) };
};
    
} // namespace WebCore
