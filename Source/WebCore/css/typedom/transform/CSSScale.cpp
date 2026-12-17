/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER “AS IS” AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include "config.h"
#include "CSSScale.h"

#include "CSSFunctionValue.h"
#include "CSSMathValue.h"
#include "CSSNumericFactory.h"
#include "CSSNumericValue.h"
#include "CSSStyleValueFactory.h"
#include "CSSUnitValue.h"
#include "CSSUnits.h"
#include "DOMMatrix.h"
#include "ExceptionOr.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSSScale);

NODELETE static bool isValidScaleCoord(const CSSNumericValue& coord)
{
    return coord.type().matchesNumber();
}

ExceptionOr<Ref<CSSScale>> CSSScale::create(CSSNumberish x, CSSNumberish y, std::optional<CSSNumberish>&& z)
{
    auto rectifiedX = CSSNumericValue::rectifyNumberish(WTF::move(x));
    auto rectifiedY = CSSNumericValue::rectifyNumberish(WTF::move(y));
    auto rectifiedZ = z ? CSSNumericValue::rectifyNumberish(WTF::move(*z)) : Ref<CSSNumericValue> { CSSUnitValue::create(1.0, CSSUnitType::Number) };

    // https://drafts.css-houdini.org/css-typed-om/#dom-cssscale-cssscale
    if (!isValidScaleCoord(rectifiedX) || !isValidScaleCoord(rectifiedY) || !isValidScaleCoord(rectifiedZ))
        return Exception { ExceptionCode::TypeError };

    return adoptRef(*new CSSScale(z ? Is2D::No : Is2D::Yes, WTF::move(rectifiedX), WTF::move(rectifiedY), WTF::move(rectifiedZ)));
}

ExceptionOr<Ref<CSSScale>> CSSScale::create(Ref<const CSSFunctionValue> cssFunctionValue, Document& document)
{
    auto makeScale = [&](NOESCAPE const Function<ExceptionOr<Ref<CSSScale>>(Vector<Ref<CSSNumericValue>>&&)>& create, size_t minNumberOfComponents, std::optional<size_t> maxNumberOfComponents = std::nullopt) -> ExceptionOr<Ref<CSSScale>> {
        Vector<Ref<CSSNumericValue>> components;
        for (Ref componentCSSValue : cssFunctionValue.get()) {
            auto valueOrException = CSSNumericValue::reifyValue(document, componentCSSValue.get());
            if (valueOrException.hasException())
                return valueOrException.releaseException();
            components.append(valueOrException.releaseReturnValue());
        }
        if (!maxNumberOfComponents)
            maxNumberOfComponents = minNumberOfComponents;
        auto numberOfComponents = components.size();
        if (numberOfComponents < minNumberOfComponents || numberOfComponents > maxNumberOfComponents) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::TypeError, "Unexpected number of values."_s };
        }
        return create(WTF::move(components));
    };

    switch (cssFunctionValue->name()) {
    case CSSValueID::ScaleX:
        return makeScale([](Vector<Ref<CSSNumericValue>>&& components) {
            return CSSScale::create(WTF::move(components[0]), CSSNumericFactory::number(1), std::nullopt);
        }, 1);
    case CSSValueID::ScaleY:
        return makeScale([](Vector<Ref<CSSNumericValue>>&& components) {
            return CSSScale::create(CSSNumericFactory::number(1), WTF::move(components[0]), std::nullopt);
        }, 1);
    case CSSValueID::ScaleZ:
        return makeScale([](Vector<Ref<CSSNumericValue>>&& components) {
            return CSSScale::create(CSSNumericFactory::number(1), CSSNumericFactory::number(1), WTF::move(components[0]));
        }, 1);
    case CSSValueID::Scale:
        return makeScale([](Vector<Ref<CSSNumericValue>>&& components) {
            return components.size() == 2
                ? CSSScale::create(WTF::move(components[0]), WTF::move(components[1]), std::nullopt)
                : CSSScale::create(components[0], components[0], std::nullopt);
        }, 1, 2);
    case CSSValueID::Scale3d:
        return makeScale([](Vector<Ref<CSSNumericValue>>&& components) {
            return CSSScale::create(WTF::move(components[0]), WTF::move(components[1]), WTF::move(components[2]));
        }, 3);
    default:
        ASSERT_NOT_REACHED();
        return CSSScale::create(CSSNumericFactory::number(1), CSSNumericFactory::number(1), std::nullopt);
    }
}

CSSScale::CSSScale(CSSTransformComponent::Is2D is2D, Ref<CSSNumericValue>&& x, Ref<CSSNumericValue>&& y, Ref<CSSNumericValue>&& z)
    : CSSTransformComponent(is2D)
    , m_x(WTF::move(x))
    , m_y(WTF::move(y))
    , m_z(WTF::move(z))
{
}

ExceptionOr<void> CSSScale::setX(CSSNumberish x)
{
    auto rectified = CSSNumericValue::rectifyNumberish(WTF::move(x));
    if (!isValidScaleCoord(rectified))
        return Exception { ExceptionCode::TypeError };
    m_x = WTF::move(rectified);
    return { };
}

ExceptionOr<void> CSSScale::setY(CSSNumberish y)
{
    auto rectified = CSSNumericValue::rectifyNumberish(WTF::move(y));
    if (!isValidScaleCoord(rectified))
        return Exception { ExceptionCode::TypeError };
    m_y = WTF::move(rectified);
    return { };
}

ExceptionOr<void> CSSScale::setZ(CSSNumberish z)
{
    auto rectified = CSSNumericValue::rectifyNumberish(WTF::move(z));
    if (!isValidScaleCoord(rectified))
        return Exception { ExceptionCode::TypeError };
    m_z = WTF::move(rectified);
    return { };
}

void CSSScale::serialize(StringBuilder& builder) const
{
    // https://drafts.css-houdini.org/css-typed-om/#serialize-a-cssscale
    builder.append(is2D() ? "scale("_s : "scale3d("_s);
    protect(m_x)->serialize(builder);
    builder.append(", "_s);
    protect(m_y)->serialize(builder);
    if (!is2D()) {
        builder.append(", "_s);
        protect(m_z)->serialize(builder);
    }
    builder.append(')');
}

ExceptionOr<Ref<DOMMatrix>> CSSScale::toMatrix()
{
    RefPtr xUnitValue = dynamicDowncast<CSSUnitValue>(m_x);
    RefPtr yUnitValue = dynamicDowncast<CSSUnitValue>(m_y);
    RefPtr zUnitValue = dynamicDowncast<CSSUnitValue>(m_z);
    if (!xUnitValue || !yUnitValue || !zUnitValue)
        return Exception { ExceptionCode::TypeError };

    TransformationMatrix matrix { };

    auto x = xUnitValue->value();
    auto y = yUnitValue->value();
    auto z = zUnitValue->value();

    if (is2D())
        matrix.scaleNonUniform(x, y);
    else
        matrix.scale3d(x, y, z);

    return { DOMMatrix::create(WTF::move(matrix), is2D() ? DOMMatrixReadOnly::Is2D::Yes : DOMMatrixReadOnly::Is2D::No) };
}

RefPtr<CSSValue> CSSScale::toCSSValue() const
{
    auto x = protect(m_x)->toCSSValue();
    auto y = protect(m_y)->toCSSValue();
    if (!x || !y)
        return nullptr;

    if (is2D())
        return CSSFunctionValue::create(CSSValueID::Scale, x.releaseNonNull(), y.releaseNonNull());

    auto z = protect(m_z)->toCSSValue();
    if (!z)
        return nullptr;

    return CSSFunctionValue::create(CSSValueID::Scale3d, x.releaseNonNull(), y.releaseNonNull(), z.releaseNonNull());
}

} // namespace WebCore
