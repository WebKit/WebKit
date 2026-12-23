/*
 * Copyright (C) 2004, 2005, 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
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
#include "SVGLengthValue.h"

#include "AnimationUtilities.h"
#include "CSSParserContext.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPropertyParserConsumer+LengthPercentageDefinitions.h"
#include "CSSPropertyParserConsumer+MetaParser.h"
#include "CSSPropertyParserConsumer+NumberDefinitions.h"
#include "CSSSerializationContext.h"
#include "CSSToLengthConversionData.h"
#include "CSSUnits.h"
#include "ExceptionOr.h"
#include "SVGElement.h"
#include "SVGLengthContext.h"
#include "SVGParsingError.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGLengthValue);

NODELETE static inline SVGLengthType cssLengthUnitToSVGLengthType(CSS::LengthPercentageUnit unit)
{
    switch (unit) {
    case CSS::LengthPercentageUnit::Px:                 return SVGLengthType::Pixels;
    case CSS::LengthPercentageUnit::Percentage:         return SVGLengthType::Percentage;
    case CSS::LengthPercentageUnit::Em:                 return SVGLengthType::Ems;
    case CSS::LengthPercentageUnit::Ex:                 return SVGLengthType::Exs;
    case CSS::LengthPercentageUnit::Cm:                 return SVGLengthType::Centimeters;
    case CSS::LengthPercentageUnit::Mm:                 return SVGLengthType::Millimeters;
    case CSS::LengthPercentageUnit::In:                 return SVGLengthType::Inches;
    case CSS::LengthPercentageUnit::Pt:                 return SVGLengthType::Points;
    case CSS::LengthPercentageUnit::Pc:                 return SVGLengthType::Picas;
    case CSS::LengthPercentageUnit::Lh:                 return SVGLengthType::Lh;
    case CSS::LengthPercentageUnit::Ch:                 return SVGLengthType::Ch;
    default:                                            return SVGLengthType::Unknown;
    }
}

NODELETE static inline CSS::LengthPercentageUnit svgLengthTypeToCSSLengthUnit(SVGLengthType type)
{
    switch (type) {
    case SVGLengthType::Number:       return CSS::LengthPercentageUnit::Px;
    case SVGLengthType::Pixels:       return CSS::LengthPercentageUnit::Px;
    case SVGLengthType::Percentage:   return CSS::LengthPercentageUnit::Percentage;
    case SVGLengthType::Ems:          return CSS::LengthPercentageUnit::Em;
    case SVGLengthType::Exs:          return CSS::LengthPercentageUnit::Ex;
    case SVGLengthType::Centimeters:  return CSS::LengthPercentageUnit::Cm;
    case SVGLengthType::Millimeters:  return CSS::LengthPercentageUnit::Mm;
    case SVGLengthType::Inches:       return CSS::LengthPercentageUnit::In;
    case SVGLengthType::Points:       return CSS::LengthPercentageUnit::Pt;
    case SVGLengthType::Picas:        return CSS::LengthPercentageUnit::Pc;
    case SVGLengthType::Lh:           return CSS::LengthPercentageUnit::Lh;
    case SVGLengthType::Ch:           return CSS::LengthPercentageUnit::Ch;
    default:                          return CSS::LengthPercentageUnit::Px;
    }
}

NODELETE static Variant<CSS::Number<>, CSS::LengthPercentage<>> createVariantForLengthType(float value, SVGLengthType lengthType)
{
    if (lengthType == SVGLengthType::Number)
        return CSS::Number<>(value);

    if (lengthType == SVGLengthType::Unknown) {
        // For unknown types (like container units), fall back to Number
        // FIXME: Add support for container units
        return CSS::Number<>(value);
    }

    return CSS::LengthPercentage<>(svgLengthTypeToCSSLengthUnit(lengthType), value);
}


SVGLengthValue::SVGLengthValue(SVGLengthMode lengthMode, const String& valueAsString)
    : m_value(CSS::Number<>(0))
    , m_lengthMode(lengthMode)
{
    setValueAsString(valueAsString);
}

SVGLengthValue::SVGLengthValue(float valueInSpecifiedUnits, SVGLengthType lengthType, SVGLengthMode lengthMode)
    : m_value(createVariantForLengthType(valueInSpecifiedUnits, lengthType))
    , m_lengthMode(lengthMode)
{
}

SVGLengthValue::SVGLengthValue(const SVGLengthContext& context, float value, SVGLengthType lengthType, SVGLengthMode lengthMode)
    : m_value(createVariantForLengthType(0, lengthType))
    , m_lengthMode(lengthMode)
{
    setValue(context, value);
}

SVGLengthValue SVGLengthValue::construct(SVGLengthMode lengthMode, StringView valueAsString, SVGParsingError& parseError, SVGLengthNegativeValuesMode negativeValuesMode, ASCIILiteral fallbackValue)
{
    SVGLengthValue length(lengthMode);

    parseError = SVGParsingError::None;

    // Empty string should use fallback.
    if (valueAsString.isEmpty()) {
        if (!fallbackValue.isNull())
            return SVGLengthValue(lengthMode, fallbackValue);
        return length;
    }

    if (length.setValueAsString(valueAsString).hasException())
        parseError = SVGParsingError::ParsingFailed;
    else if (negativeValuesMode == SVGLengthNegativeValuesMode::Forbid && length.valueInSpecifiedUnits() < 0)
        parseError = SVGParsingError::ForbiddenNegativeValue;

    // If parsing failed and we have a fallback, use it.
    if (!fallbackValue.isNull() && parseError != SVGParsingError::None)
        return SVGLengthValue(lengthMode, fallbackValue);

    // A forbidden negative value must be ignored even without an explicit fallback.
    if (parseError == SVGParsingError::ForbiddenNegativeValue)
        return SVGLengthValue(lengthMode);

    return length;
}

ExceptionOr<void> SVGLengthValue::setValueAsString(StringView valueAsString, SVGLengthMode lengthMode)
{
    m_lengthMode = lengthMode;
    return setValueAsString(valueAsString);
}

SVGLengthType SVGLengthValue::lengthType() const
{
    return WTF::switchOn(m_value,
        [](const CSS::Number<>&) -> SVGLengthType {
            return SVGLengthType::Number;
        },
        [](const CSS::LengthPercentage<>& length) -> SVGLengthType {
            if (auto raw = length.raw())
                return cssLengthUnitToSVGLengthType(raw->unit);

            return SVGLengthType::Unknown;
        }
    );
}

bool SVGLengthValue::isZero() const
{
    return WTF::switchOn(m_value,
        [](const auto& value) {
            return value.isKnownZero();
        }
    );
}

bool SVGLengthValue::isRelative() const
{
    return WTF::switchOn(m_value,
        [](const CSS::Number<>&) {
            return false;
        },
        [](const CSS::LengthPercentage<>& length) {
            if (auto raw = length.raw()) {
                using Unit = CSS::LengthPercentageUnit;
                switch (raw->unit) {
                case Unit::Percentage:
                case Unit::Em:
                case Unit::Ex:
                case Unit::Ch:
                case Unit::Lh:
                case Unit::Rem:
                case Unit::Rex:
                case Unit::Rlh:
                case Unit::Rch:
                    return true;
                default:
                    return false;
                }
            }

            // A calc() value may contain percentages or font-relative units.
            return true;
        }
    );
}

bool SVGLengthValue::isCalculated() const
{
    return WTF::switchOn(m_value,
        [](const auto& value) {
            return !value.raw();
        }
    );
}

float SVGLengthValue::value(const SVGLengthContext& context) const
{
    auto result = valueForBindings(context);
    if (result.hasException())
        return 0;
    return result.releaseReturnValue();
}

NODELETE static float convertToPixels(float value, CSS::LengthPercentageUnit unit)
{
    switch (unit) {
    case CSS::LengthPercentageUnit::Px:
        return value;
    case CSS::LengthPercentageUnit::Cm:
        return value * CSS::pixelsPerCm;
    case CSS::LengthPercentageUnit::Mm:
        return value * CSS::pixelsPerMm;
    case CSS::LengthPercentageUnit::Q:
        return value * CSS::pixelsPerQ;
    case CSS::LengthPercentageUnit::In:
        return value * CSS::pixelsPerInch;
    case CSS::LengthPercentageUnit::Pt:
        return value * CSS::pixelsPerPt;
    case CSS::LengthPercentageUnit::Pc:
        return value * CSS::pixelsPerPc;
    default:
        return value;
    }
}

// FIXME: Returning float loses precision for callers that multiply by a viewport dimension
// (e.g. resolveRectangle with objectBoundingBox units). Consider returning double to keep
// the division by 100 in double precision. See https://bugs.webkit.org/show_bug.cgi?id=309035
float SVGLengthValue::valueAsPercentage() const
{
    return WTF::switchOn(m_value,
        [](const CSS::Number<>& number) -> float {
            if (auto raw = number.raw())
                return raw->value;

            return 0.0f;
        },
        [](const CSS::LengthPercentage<>& length) -> float {
            if (auto raw = length.raw()) {
                if (raw->unit == CSS::LengthPercentageUnit::Percentage)
                    return raw->value / 100.0f;

                return convertToPixels(raw->value, raw->unit);
            }

            return 0.0f;
        }
    );
}

// Same as valueAsPercentage(), but also resolves calc(), for lengths in objectBoundingBox units.
float SVGLengthValue::valueAsPercentage(const SVGLengthContext& context) const
{
    return WTF::switchOn(m_value,
        [&](const CSS::Number<>&) -> float {
            return valueAsPercentage();
        },
        [&](const CSS::LengthPercentage<>& length) -> float {
            if (!length.raw())
                return context.resolveCalcValueInObjectBoundingBoxUnits(length);

            return valueAsPercentage();
        }
    );
}

float SVGLengthValue::valueInSpecifiedUnits() const
{
    // Per SVG spec: return 0 for non-scalar values like calc()
    // https://svgwg.org/svg2-draft/types.html#__svg__SVGLength__valueInSpecifiedUnits

    return WTF::switchOn(m_value,
        [](const auto& value) {
            if (auto raw = value.raw())
                return clampTo<float>(raw->value);

            return 0.f;
        }
    );
}

String SVGLengthValue::valueAsString() const
{
    return WTF::switchOn(m_value,
        [](const auto& value) {
            if (auto raw = value.raw()) {
                // FIXME: Consider exponential notation for very large/small values
                float numericValue = clampTo<float>(raw->value);
                return formatCSSNumberValue(CSS::SerializableNumber { numericValue, CSS::unitString(raw->unit) });
            }

            return CSS::serializationForCSS(CSS::defaultSerializationContext(), value);
        }
    );
}

AtomString SVGLengthValue::valueAsAtomString() const
{
    return makeAtomString(valueAsString());
}

ExceptionOr<float> SVGLengthValue::valueForBindings(const SVGLengthContext& context) const
{
    return WTF::switchOn(m_value,
        [&](const CSS::Number<>& number) -> ExceptionOr<float> {
            if (auto raw = number.raw())
                return raw->value;

            return Exception { ExceptionCode::NotFoundError };
        },
        [&](const CSS::LengthPercentage<>& length) -> ExceptionOr<float> {
            if (auto raw = length.raw())
                return context.resolveValueToUserUnits(raw->value, raw->unit, m_lengthMode);

            return context.resolveCalcValueToUserUnits(length, m_lengthMode);
        }
    );
}

void SVGLengthValue::setValueInSpecifiedUnits(float value)
{
    m_value = WTF::switchOn(m_value,
        [&](const CSS::Number<>&) -> decltype(m_value) {
            return CSS::Number<>(value);
        },
        [&](const CSS::LengthPercentage<>& current) -> decltype(m_value) {
            if (auto raw = current.raw())
                return CSS::LengthPercentage<>(raw->unit, value);

            return CSS::Number<>(value);
        }
    );
}

ExceptionOr<void> SVGLengthValue::setValue(const SVGLengthContext& context, float value)
{
    return WTF::switchOn(m_value,
        [&](const CSS::Number<>&) -> ExceptionOr<void> {
            m_value = CSS::Number<>(value);
            return { };
        },
        [&](const CSS::LengthPercentage<>& current) -> ExceptionOr<void> {
            if (auto raw = current.raw()) {
                auto resolvedValue = context.resolveValueFromUserUnits(value, raw->unit, m_lengthMode);
                if (resolvedValue.hasException())
                    return resolvedValue.releaseException();

                m_value = resolvedValue.releaseReturnValue();
                return { };
            }

            m_value = CSS::Number<>(value);
            return { };
        }
    );
}

ExceptionOr<void> SVGLengthValue::setValue(const SVGLengthContext& context, float value, SVGLengthType lengthType, SVGLengthMode lengthMode)
{
    // FIXME: Seems like a bug that we change the value of m_unit even if setValue throws an exception.
    m_lengthMode = lengthMode;
    m_value = createVariantForLengthType(value, lengthType);

    return setValue(context, value);
}

ExceptionOr<void> SVGLengthValue::setValueAsString(StringView string)
{
    if (string.isEmpty())
        return Exception { ExceptionCode::SyntaxError };

    // CSS::Range only clamps to boundaries, but we historically handled
    // overflow values like "-45e58" to 0 instead of FLT_MAX.
    // FIXME: Consider setting to a proper value
    auto isFloatOverflow = [](const auto& value) {
        return value > FLT_MAX || value < -FLT_MAX;
    };

    auto parserContext = CSSParserContext { SVGAttributeMode };
    auto parserState = CSS::PropertyParserState {
        .context = parserContext
    };

    // Scalar values are tried first as raw types, so their storage is unchanged.
    // Anything left that is a valid <length-percentage> (calc() and the other
    // math functions) is kept unevaluated, and resolved when it is read.
    auto parsedValue = CSSPropertyParserHelpers::MetaParser<CSS::NumberRaw<>, CSS::LengthPercentageRaw<>, CSS::LengthPercentage<>>::parse(string, parserState,
        [&](CSS::NumberRaw<> number) -> decltype(m_value) {
            if (isFloatOverflow(number.value))
                return CSS::Number<>(0);
            return CSS::Number<> { number };
        },
        [](CSS::LengthPercentageRaw<> length) -> decltype(m_value) {
            return CSS::LengthPercentage<> { length };
        },
        [](CSS::LengthPercentage<> length) -> decltype(m_value) {
            return length;
        }
    );
    if (!parsedValue)
        return Exception { ExceptionCode::SyntaxError };

    m_value = WTF::move(*parsedValue);
    return { };
}

ExceptionOr<void> SVGLengthValue::convertToSpecifiedUnits(const SVGLengthContext& context, SVGLengthType targetType)
{
    auto valueInUserUnits = valueForBindings(context);
    if (valueInUserUnits.hasException())
        return valueInUserUnits.releaseException();

    float userUnits = valueInUserUnits.releaseReturnValue();

    if (targetType == SVGLengthType::Number) {
        m_value = CSS::Number<>(userUnits);
        return { };
    }

    auto convertedValue = context.resolveValueFromUserUnits(userUnits, svgLengthTypeToCSSLengthUnit(targetType), m_lengthMode);

    if (convertedValue.hasException())
        return convertedValue.releaseException();

    m_value = convertedValue.releaseReturnValue();
    return { };
}

TextStream& operator<<(TextStream& ts, const SVGLengthValue& length)
{
    ts << length.valueAsString();
    return ts;
}

}
