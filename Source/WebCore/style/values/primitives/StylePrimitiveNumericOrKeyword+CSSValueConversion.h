/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "CSSKeywordValue.h"
#include "StyleBuilderChecking.h"
#include "StylePrimitiveNumericOrKeyword.h"
#include "StylePrimitiveNumericTypes+Conversions.h"

namespace WebCore::Style {

// MARK: - Conversion

// Generic implementation of conversion of keywords and numeric values for length wrapper types.

// MARK: Keyword conversion

template<PrimitiveNumericOrKeywordDerived StyleType, typename K>
auto processKeywordForCSSValueConversion(const K& keyword, CSSValueID valueID, std::optional<StyleType>& result) -> bool
{
    if (valueID == keyword.value) {
        result = StyleType { keyword };
        return true;
    }

    // A few keywords have alternative spellings.
    // FIXME: Find a generic solution to this problem.
    if constexpr (std::same_as<K, CSS::Keyword::MinContent>) {
        if (valueID == CSSValueID::WebkitMinContent) {
            result = StyleType { keyword };
            return true;
        }
    } else if constexpr (std::same_as<K, CSS::Keyword::MaxContent>) {
        if (valueID == CSSValueID::WebkitMaxContent) {
            result = StyleType { keyword };
            return true;
        }
    } else if constexpr (std::same_as<K, CSS::Keyword::FitContent>) {
        if (valueID == CSSValueID::WebkitFitContent) {
            result = StyleType { keyword };
            return true;
        }
    }

    return false;
}

template<PrimitiveNumericOrKeywordDerived StyleType>
auto convertKeywordIDForCSSValueConversion(CSSValueID valueID) -> std::optional<StyleType>
{
    constexpr auto keywordsTuple = StyleType::Keywords::tuple;

    return std::apply([&](const auto& ...keyword) {
        std::optional<StyleType> result;
        (processKeywordForCSSValueConversion<StyleType>(keyword, valueID, result) || ...);
        return result;
    }, keywordsTuple);
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(const CSSKeywordValue& value, Rest&&...) -> std::optional<StyleType>
{
    return convertKeywordIDForCSSValueConversion<StyleType>(value.valueID());
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(const CSSToLengthConversionData&, const CSSKeywordValue& value, Rest&&... rest) -> std::optional<StyleType>
{
    return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(value, std::forward<Rest>(rest)...);
}

template<PrimitiveNumericOrKeywordDerived StyleType>
auto invalidPrimitiveNumericOrKeyword() -> StyleType
{
    using NumericType = brigand::front<typename StyleType::NumericTypes>;
    if constexpr (DimensionPercentageNumeric<NumericType>)
        return StyleType { typename NumericType::Dimension { 0 } };
    else
        return StyleType { NumericType { 0 } };
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(BuilderState& state, const CSSKeywordValue& value, Rest&&... rest) -> StyleType
{
    auto result = convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(value, std::forward<Rest>(rest)...);
    if (result)
        return *result;

    state.setCurrentPropertyInvalidAtComputedValueTime();
    return invalidPrimitiveNumericOrKeyword<StyleType>();
}

// MARK: Numeric conversion

template<Numeric NumericType> bool isMixedCalcUnit(CSSUnitType type)
{
    if constexpr (NumericType::category == CSS::Category::LengthPercentage)
        return type == CSSUnitType::CalcPercentageWithLength;
    else if constexpr (NumericType::category == CSS::Category::AnglePercentage)
        return type == CSSUnitType::CalcPercentageWithAngle;
    else
        return false;
}

template<Numeric NumericType, PrimitiveNumericOrKeywordDerived StyleType, typename ConversionState, typename... Rest>
auto convertFromCSSValueIfUnitMatches(ConversionState& conversionState, const CSSPrimitiveValue& value, Rest&&... rest) -> std::optional<StyleType>
{
    using CSSRaw = typename NumericType::CSS::Raw;

    return WTF::switchOn(value,
        [&](const CSSPrimitiveValue::Calc& calc) -> std::optional<StyleType> {
            if constexpr (StyleType::numericTypeCount > 1) {
                auto type = calc.primitiveType();
                if (!CSSRaw::UnitTraits::validate(type) && !isMixedCalcUnit<NumericType>(type))
                    return std::nullopt;
            }
            return StyleType { toStyle(CSS::UnevaluatedCalc<CSSRaw> { calc }, conversionState, std::forward<Rest>(rest)...) };
        },
        [&](const CSSPrimitiveValue::Raw& raw) -> std::optional<StyleType> {
            if constexpr (DimensionPercentageNumeric<NumericType>) {
                using CSSDimensionRaw = typename NumericType::Dimension::CSS::Raw;
                using CSSPercentageRaw = typename NumericType::Percentage::CSS::Raw;

                if (auto unit = CSSPercentageRaw::UnitTraits::validate(raw.unit))
                    return StyleType { toStyle(CSSPercentageRaw(*unit, raw.value), conversionState, std::forward<Rest>(rest)...) };
                if (auto unit = CSSDimensionRaw::UnitTraits::validate(raw.unit)) {
                    auto dimension = toStyle(CSSDimensionRaw(*unit, raw.value), conversionState, std::forward<Rest>(rest)...);
                    if constexpr (IsLengthPercentage<NumericType>)
                        return StyleType { dimension, *unit == CSS::LengthUnit::QuirkyEm };
                    else
                        return StyleType { dimension };
                }
            } else {
                if (auto unit = CSSRaw::UnitTraits::validate(raw.unit))
                    return StyleType { toStyle(CSSRaw(*unit, raw.value), conversionState, std::forward<Rest>(rest)...) };
            }
            return std::nullopt;
        }
    );
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename ConversionState, typename... Rest>
auto convertNumericAlternativesFromCSSValue(ConversionState& conversionState, const CSSPrimitiveValue& value, Rest&&... rest) -> std::optional<StyleType>
{
    return [&]<typename... NumericTypes>(brigand::list<NumericTypes...>) {
        std::optional<StyleType> result;
        ((result = convertFromCSSValueIfUnitMatches<NumericTypes, StyleType>(conversionState, value, std::forward<Rest>(rest)...)) || ...);
        return result;
    }(typename StyleType::NumericTypes { });
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(const CSSToLengthConversionData& conversionData, const CSSPrimitiveValue& value, Rest&&... rest) -> std::optional<StyleType>
{
    return convertNumericAlternativesFromCSSValue<StyleType>(conversionData, value, std::forward<Rest>(rest)...);
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(BuilderState& state, const CSSPrimitiveValue& value, Rest&&... rest) -> StyleType
{
    if (auto result = convertNumericAlternativesFromCSSValue<StyleType>(state, value, std::forward<Rest>(rest)...))
        return *result;

    ASSERT_NOT_REACHED();
    state.setCurrentPropertyInvalidAtComputedValueTime();
    return invalidPrimitiveNumericOrKeyword<StyleType>();
}

// MARK: Numeric + keyword conversion

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(const CSSToLengthConversionData& conversionData, const CSSValue& value, Rest&&... rest) -> std::optional<StyleType>
{
    if constexpr (!StyleType::Keywords::count) {
        RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value);
        if (!primitiveValue)
            return std::nullopt;
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, *primitiveValue, std::forward<Rest>(rest)...);
    } else {
        if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value))
            return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, *primitiveValue, std::forward<Rest>(rest)...);

        RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value);
        if (!keywordValue)
            return std::nullopt;
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, *keywordValue, std::forward<Rest>(rest)...);
    }
}

template<PrimitiveNumericOrKeywordDerived StyleType, typename... Rest>
auto convertPrimitiveNumericOrKeywordFromCSSValue(BuilderState& state, const CSSValue& value, Rest&&... rest) -> StyleType
{
    if constexpr (!StyleType::Keywords::count) {
        RefPtr primitiveValue = requiredDowncast<CSSPrimitiveValue>(state, value);
        if (!primitiveValue)
            return invalidPrimitiveNumericOrKeyword<StyleType>();
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, *primitiveValue, std::forward<Rest>(rest)...);
    } else {
        if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value))
            return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, *primitiveValue, std::forward<Rest>(rest)...);

        RefPtr keywordValue = requiredDowncast<CSSKeywordValue>(state, value);
        if (!keywordValue)
            return invalidPrimitiveNumericOrKeyword<StyleType>();
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, *keywordValue, std::forward<Rest>(rest)...);
    }
}

// Split out so that specializations can reuse the overloads they do not change.
template<PrimitiveNumericOrKeywordDerived StyleType> struct NumericOrKeywordCSSValueConversion {
    static StyleType invalidValue() { return invalidPrimitiveNumericOrKeyword<StyleType>(); }

    template<typename... Rest> auto operator()(const CSSToLengthConversionData& conversionData, const CSSPrimitiveValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, value, std::forward<Rest>(rest)...).value_or(invalidValue());
    }
    template<typename... Rest> auto operator()(const CSSToLengthConversionData& conversionData, const CSSKeywordValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, value, std::forward<Rest>(rest)...).value_or(invalidValue());
    }
    template<typename... Rest> auto operator()(const CSSToLengthConversionData& conversionData, const CSSValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(conversionData, value, std::forward<Rest>(rest)...).value_or(invalidValue());
    }

    template<typename... Rest> auto operator()(BuilderState& state, const CSSPrimitiveValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, value, std::forward<Rest>(rest)...);
    }
    template<typename... Rest> auto operator()(BuilderState& state, const CSSKeywordValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, value, std::forward<Rest>(rest)...);
    }
    template<typename... Rest> auto operator()(BuilderState& state, const CSSValue& value, Rest&&... rest) -> StyleType
    {
        return convertPrimitiveNumericOrKeywordFromCSSValue<StyleType>(state, value, std::forward<Rest>(rest)...);
    }
};

template<PrimitiveNumericOrKeywordDerived StyleType> struct CSSValueConversion<StyleType> : NumericOrKeywordCSSValueConversion<StyleType> { };

} // namespace WebCore::Style
