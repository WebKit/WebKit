/*
 * Copyright (C) 2009 Dirk Schulze <krit@webkit.org>
 * Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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

#include "CommonAtomStrings.h"
#include "FEConvolveMatrix.h"
#include "SVGFilterPrimitiveStandardAttributes.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

template<>
struct SVGPropertyTraits<EdgeModeType> {
    static unsigned highestEnumValue() { return static_cast<unsigned>(EdgeModeType::None); }

    static RefPtr<StringImpl> toString(EdgeModeType type)
    {
        switch (type) {
        case EdgeModeType::Unknown:
            return emptyString();
        case EdgeModeType::Duplicate:
            return "duplicate"_si;
        case EdgeModeType::Wrap:
            return "wrap"_si;
        case EdgeModeType::None:
            return noneAtom();
        }

        ASSERT_NOT_REACHED();
        return emptyString();
    }

    static EdgeModeType fromString(SVGElement&, StringImpl* value)
    {
        if (equal(value, "duplicate"_s))
            return EdgeModeType::Duplicate;
        if (equal(value, "wrap"_s))
            return EdgeModeType::Wrap;
        if (equal(value, noneAtom()))
            return EdgeModeType::None;
        return EdgeModeType::Unknown;
    }
};

class SVGFEConvolveMatrixElement final : public SVGFilterPrimitiveStandardAttributes {
    WTF_MAKE_TZONE_ALLOCATED(SVGFEConvolveMatrixElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGFEConvolveMatrixElement);
public:
    static Ref<SVGFEConvolveMatrixElement> create(const QualifiedName&, Document&);

    void setOrder(float orderX, float orderY);
    void setKernelUnitLength(float kernelUnitLengthX, float kernelUnitLengthY);

    RefPtr<StringImpl> in1() const { return m_in1->currentValue(); }
    int orderX() const { return m_orderX->currentValue(); }
    int orderY() const { return m_orderY->currentValue(); }
    const SVGNumberList& kernelMatrix() const LIFETIME_BOUND { return m_kernelMatrix->currentValue(); }
    float divisor() const { return m_divisor->currentValue(); }
    float bias() const { return m_bias->currentValue(); }
    int targetX() const { return m_targetX->currentValue(); }
    int targetY() const { return m_targetY->currentValue(); }
    EdgeModeType edgeMode() const { return m_edgeMode->currentValue<EdgeModeType>(); }
    float kernelUnitLengthX() const { return m_kernelUnitLengthX->currentValue(); }
    float kernelUnitLengthY() const { return m_kernelUnitLengthY->currentValue(); }
    bool preserveAlpha() const { return m_preserveAlpha->currentValue(); }

    SVGAnimatedString& in1Animated() LIFETIME_BOUND { return m_in1; }
    SVGAnimatedInteger& orderXAnimated() LIFETIME_BOUND { return m_orderX; }
    SVGAnimatedInteger& orderYAnimated() LIFETIME_BOUND { return m_orderY; }
    SVGAnimatedNumberList& kernelMatrixAnimated() LIFETIME_BOUND { return m_kernelMatrix; }
    SVGAnimatedNumber& divisorAnimated() LIFETIME_BOUND { return m_divisor; }
    SVGAnimatedNumber& biasAnimated() LIFETIME_BOUND { return m_bias; }
    SVGAnimatedInteger& targetXAnimated() LIFETIME_BOUND { return m_targetX; }
    SVGAnimatedInteger& targetYAnimated() LIFETIME_BOUND { return m_targetY; }
    SVGAnimatedEnumeration& edgeModeAnimated() LIFETIME_BOUND { return m_edgeMode; }
    SVGAnimatedNumber& kernelUnitLengthXAnimated() LIFETIME_BOUND { return m_kernelUnitLengthX; }
    SVGAnimatedNumber& kernelUnitLengthYAnimated() LIFETIME_BOUND { return m_kernelUnitLengthY; }
    SVGAnimatedBoolean& preserveAlphaAnimated() LIFETIME_BOUND { return m_preserveAlpha; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGFEConvolveMatrixElement, SVGFilterPrimitiveStandardAttributes>;

private:
    SVGFEConvolveMatrixElement(const QualifiedName&, Document&);

    static constexpr int initialOrderValue = 3;
    static constexpr float initialDivisorValue = 1;

    void attributeChanged(const QualifiedName&, AtomStringImpl* oldValue, AtomStringImpl* newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;

    IntSize effectiveOrder() const;
    float effectiveDivisor() const;
    IntPoint effectiveTargetOffset(const IntSize& order) const;
    FloatPoint effectiveKernelUnitLength() const;
    bool setFilterEffectAttribute(FilterEffect&, const QualifiedName&) override;
    Vector<RefPtr<AtomStringImpl>> filterEffectInputsNames() const override { return { AtomStringImpl::add(in1()) }; }
    RefPtr<FilterEffect> createFilterEffect(const FilterEffectVector&, const GraphicsContext& destinationContext) const override;

    const Ref<SVGAnimatedString> m_in1 { SVGAnimatedString::create(this) };
    const Ref<SVGAnimatedInteger> m_orderX { SVGAnimatedInteger::create(this, initialOrderValue) };
    const Ref<SVGAnimatedInteger> m_orderY { SVGAnimatedInteger::create(this, initialOrderValue) };
    const Ref<SVGAnimatedNumberList> m_kernelMatrix { SVGAnimatedNumberList::create(this) };
    const Ref<SVGAnimatedNumber> m_divisor { SVGAnimatedNumber::create(this, initialDivisorValue) };
    const Ref<SVGAnimatedNumber> m_bias { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedInteger> m_targetX { SVGAnimatedInteger::create(this) };
    const Ref<SVGAnimatedInteger> m_targetY { SVGAnimatedInteger::create(this) };
    const Ref<SVGAnimatedEnumeration> m_edgeMode { SVGAnimatedEnumeration::create(this, EdgeModeType::Duplicate) };
    const Ref<SVGAnimatedNumber> m_kernelUnitLengthX { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedNumber> m_kernelUnitLengthY { SVGAnimatedNumber::create(this) };
    const Ref<SVGAnimatedBoolean> m_preserveAlpha { SVGAnimatedBoolean::create(this) };
};

} // namespace WebCore
