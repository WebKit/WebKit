/*
 * Copyright (C) 2004, 2005, 2007, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006 Rob Buis <buis@kde.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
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

#include "config.h"
#include "SVGAngleValue.h"

#include "CSSParserContext.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPropertyParserConsumer+AngleDefinitions.h"
#include "CSSPropertyParserConsumer+MetaParser.h"
#include "CSSPropertyParserConsumer+NumberDefinitions.h"
#include "ExceptionOr.h"
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGAngleValue);

float SVGAngleValue::value() const
{
    switch (m_unitType) {
    case SVGAngleType::Grad:
        return grad2deg(m_valueInSpecifiedUnits);
    case SVGAngleType::Rad:
        return rad2deg(m_valueInSpecifiedUnits);
    case SVGAngleType::Turn:
        return turn2deg(m_valueInSpecifiedUnits);
    case SVGAngleType::Unspecified:
    case SVGAngleType::Unknown:
    case SVGAngleType::Deg:
        return m_valueInSpecifiedUnits;
    }
    ASSERT_NOT_REACHED();
    return 0;
}

void SVGAngleValue::setValue(float value)
{
    switch (m_unitType) {
    case SVGAngleType::Grad:
        m_valueInSpecifiedUnits = deg2grad(value);
        return;
    case SVGAngleType::Rad:
        m_valueInSpecifiedUnits = deg2rad(value);
        return;
    case SVGAngleType::Turn:
        m_valueInSpecifiedUnits = deg2turn(value);
        return;
    case SVGAngleType::Unspecified:
    case SVGAngleType::Unknown:
    case SVGAngleType::Deg:
        m_valueInSpecifiedUnits = value;
        return;
    }
    ASSERT_NOT_REACHED();
}

static inline ASCIILiteral svgAngleTypeToUnitString(SVGAngleType type)
{
    switch (type) {
    case SVGAngleType::Deg:  return CSS::unitString(CSS::AngleUnit::Deg);
    case SVGAngleType::Rad:  return CSS::unitString(CSS::AngleUnit::Rad);
    case SVGAngleType::Grad: return CSS::unitString(CSS::AngleUnit::Grad);
    case SVGAngleType::Turn: return CSS::unitString(CSS::AngleUnit::Turn);
    case SVGAngleType::Unspecified:
    case SVGAngleType::Unknown:
        break;
    }
    return { };
}

String SVGAngleValue::valueAsString() const
{
    return CSS::formatCSSNumberValue(CSS::SerializableNumber { m_valueInSpecifiedUnits, svgAngleTypeToUnitString(m_unitType) });
}

NODELETE static inline SVGAngleType cssAngleUnitToSVGAngleType(CSS::AngleUnit unit)
{
    switch (unit) {
    case CSS::AngleUnit::Deg:   return SVGAngleType::Deg;
    case CSS::AngleUnit::Rad:   return SVGAngleType::Rad;
    case CSS::AngleUnit::Grad:  return SVGAngleType::Grad;
    case CSS::AngleUnit::Turn:  return SVGAngleType::Turn;
    }
    ASSERT_NOT_REACHED();
    return SVGAngleType::Unknown;
}

ExceptionOr<void> SVGAngleValue::setValueAsString(StringView value)
{
    if (value.isEmpty()) {
        m_unitType = SVGAngleType::Unspecified;
        return { };
    }

    // Unresolved CSS primitive numeric types always hold their value as a double, and
    // CSS::All neither rejects nor clamps, so guard against values that are not
    // representable as the float this stores.
    auto isFloatOverflow = [](double value) {
        return value > FLT_MAX || value < -FLT_MAX;
    };

    auto parserContext = CSSParserContext { SVGAttributeMode };
    auto parserState = CSS::PropertyParserState {
        .context = parserContext
    };

    // A unitless value must stay SVG_ANGLETYPE_UNSPECIFIED rather than becoming
    // SVG_ANGLETYPE_DEG, so consume <number> ahead of <angle>. The raw types are used
    // so that calc() is not consumed at all.
    // FIXME: Add support for calculated angles.
    auto result = CSSPropertyParserHelpers::MetaParser<CSS::NumberRaw<>, CSS::AngleRaw<>>::parse(value, parserState,
        [&](const CSS::NumberRaw<>& number) -> ExceptionOr<void> {
            if (isFloatOverflow(number.value))
                return Exception { ExceptionCode::SyntaxError };
            m_unitType = SVGAngleType::Unspecified;
            m_valueInSpecifiedUnits = number.value;
            return { };
        },
        [&](const CSS::AngleRaw<>& angle) -> ExceptionOr<void> {
            if (isFloatOverflow(angle.value))
                return Exception { ExceptionCode::SyntaxError };
            m_unitType = cssAngleUnitToSVGAngleType(angle.unit);
            m_valueInSpecifiedUnits = angle.value;
            return { };
        }
    );
    if (!result)
        return Exception { ExceptionCode::SyntaxError };
    return WTF::move(*result);
}

// Checked before the cast: SVGAngleType is one byte, so a cast of 260 would give Grad.
static bool isValidUnitTypeForBindings(unsigned short unitType)
{
    return unitType != std::to_underlying(SVGAngleType::Unknown) && unitType <= std::to_underlying(SVGAngleType::Grad);
}

ExceptionOr<void> SVGAngleValue::newValueSpecifiedUnits(unsigned short unitType, float valueInSpecifiedUnits)
{
    if (!isValidUnitTypeForBindings(unitType))
        return Exception { ExceptionCode::NotSupportedError };

    m_unitType = static_cast<SVGAngleType>(unitType);
    m_valueInSpecifiedUnits = valueInSpecifiedUnits;
    return { };
}

ExceptionOr<void> SVGAngleValue::convertToSpecifiedUnits(unsigned short unitType)
{
    if (!isValidUnitTypeForBindings(unitType) || m_unitType == SVGAngleType::Unknown)
        return Exception { ExceptionCode::NotSupportedError };

    auto targetType = static_cast<SVGAngleType>(unitType);
    if (targetType == m_unitType)
        return { };

    switch (m_unitType) {
    case SVGAngleType::Turn:
        switch (targetType) {
        case SVGAngleType::Grad:
            m_valueInSpecifiedUnits = turn2grad(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Unspecified:
        case SVGAngleType::Deg:
            m_valueInSpecifiedUnits = turn2deg(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Rad:
            m_valueInSpecifiedUnits = deg2rad(turn2deg(m_valueInSpecifiedUnits));
            break;
        case SVGAngleType::Turn:
        case SVGAngleType::Unknown:
            ASSERT_NOT_REACHED();
            break;
        }
        break;
    case SVGAngleType::Rad:
        switch (targetType) {
        case SVGAngleType::Grad:
            m_valueInSpecifiedUnits = rad2grad(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Unspecified:
        case SVGAngleType::Deg:
            m_valueInSpecifiedUnits = rad2deg(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Turn:
            m_valueInSpecifiedUnits = deg2turn(rad2deg(m_valueInSpecifiedUnits));
            break;
        case SVGAngleType::Rad:
        case SVGAngleType::Unknown:
            ASSERT_NOT_REACHED();
            break;
        }
        break;
    case SVGAngleType::Grad:
        switch (targetType) {
        case SVGAngleType::Rad:
            m_valueInSpecifiedUnits = grad2rad(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Unspecified:
        case SVGAngleType::Deg:
            m_valueInSpecifiedUnits = grad2deg(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Turn:
            m_valueInSpecifiedUnits = grad2turn(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Grad:
        case SVGAngleType::Unknown:
            ASSERT_NOT_REACHED();
            break;
        }
        break;
    case SVGAngleType::Unspecified:
        // Spec: For angles, a unitless value is treated the same as if degrees were specified.
    case SVGAngleType::Deg:
        switch (targetType) {
        case SVGAngleType::Rad:
            m_valueInSpecifiedUnits = deg2rad(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Grad:
            m_valueInSpecifiedUnits = deg2grad(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Turn:
            m_valueInSpecifiedUnits = deg2turn(m_valueInSpecifiedUnits);
            break;
        case SVGAngleType::Unspecified:
        case SVGAngleType::Deg:
            break;
        case SVGAngleType::Unknown:
            ASSERT_NOT_REACHED();
            break;
        }
        break;
    case SVGAngleType::Unknown:
        ASSERT_NOT_REACHED();
        break;
    }

    m_unitType = targetType;

    return { };
}

}
