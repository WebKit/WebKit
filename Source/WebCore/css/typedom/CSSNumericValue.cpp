/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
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
#include "CSSNumericValue.h"

#include "CSSCalcSymbolTable.h"
#include "CSSCalcTree+Parser.h"
#include "CSSCalcTree+Simplification.h"
#include "CSSCalcTree.h"
#include "CSSCalcValue.h"
#include "CSSMathClamp.h"
#include "CSSMathInvert.h"
#include "CSSMathMax.h"
#include "CSSMathMin.h"
#include "CSSMathNegate.h"
#include "CSSMathProduct.h"
#include "CSSMathSum.h"
#include "CSSNumericArray.h"
#include "CSSNumericFactory.h"
#include "CSSNumericType.h"
#include "CSSParserContext.h"
#include "CSSParserTokenRange.h"
#include "CSSPrimitiveNumericCategory.h"
#include "CSSPropertyParserState.h"
#include "CSSTokenizer.h"
#include "CSSUnitValue.h"
#include "ExceptionOr.h"
#include <algorithm>
#include <ranges>
#include <wtf/FixedVector.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSSNumericValue);

// Explicitly prefixed name used to avoid conflicts with existing macros that can be indirectly #included.
#define CSS_NUMERIC_RETURN_IF_EXCEPTION(resultVariable, expression) \
    auto resultOrException_##resultVariable = expression; \
    if (resultOrException_##resultVariable.hasException()) \
        return resultOrException_##resultVariable.releaseException(); \
    auto resultVariable = resultOrException_##resultVariable.releaseReturnValue()

template<typename T> static ExceptionOr<Ref<CSSNumericValue>> convertToExceptionOrNumericValue(ExceptionOr<Ref<T>>&& input)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(result, WTF::move(input));
    return upcast<CSSNumericValue>(WTF::move(result));
}

template<typename T> static ExceptionOr<Ref<CSSNumericValue>> convertToExceptionOrNumericValue(Ref<T>&& input)
{
    return upcast<CSSNumericValue>(WTF::move(input));
}

static ExceptionOr<Vector<Ref<CSSNumericValue>>> reifyMathExpressions(const CSSCalc::Children& nodes)
{
    Vector<Ref<CSSNumericValue>> values(ReserveCapacityTag { }, nodes.size());
    for (auto& node : nodes) {
        CSS_NUMERIC_RETURN_IF_EXCEPTION(value, CSSNumericValue::reifyMathExpression(node));
        values.append(WTF::move(value));
    }
    return values;
}

template<CSSCalc::Numeric T> static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const T& root)
{
    return convertToExceptionOrNumericValue(CSSUnitValue::create(root.value, CSSCalc::toCSSUnit(root)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::Symbol&)
{
    // CSS Typed OM doesn't currently support unresolved symbols.
    return Exception { ExceptionCode::UnknownError };
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::SiblingCount&)
{
    // CSS Typed OM doesn't currently support unresolved sibling-count() functions.
    return Exception { ExceptionCode::UnknownError };
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::SiblingIndex&)
{
    // CSS Typed OM doesn't currently support unresolved sibling-index() functions.
    return Exception { ExceptionCode::UnknownError };
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Sum>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(values, reifyMathExpressions(root->children));
    return convertToExceptionOrNumericValue(CSSMathSum::create(WTF::move(values)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Product>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(values, reifyMathExpressions(root->children));
    return convertToExceptionOrNumericValue(CSSMathProduct::create(WTF::move(values)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Negate>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(child, CSSNumericValue::reifyMathExpression(root->a));
    return convertToExceptionOrNumericValue(CSSMathNegate::create(WTF::move(child)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Invert>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(child, CSSNumericValue::reifyMathExpression(root->a));
    return convertToExceptionOrNumericValue(CSSMathInvert::create(WTF::move(child)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Min>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(values, reifyMathExpressions(root->children));
    return convertToExceptionOrNumericValue(CSSMathMin::create(WTF::move(values)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Max>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(values, reifyMathExpressions(root->children));
    return convertToExceptionOrNumericValue(CSSMathMax::create(WTF::move(values)));
}

static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<CSSCalc::Clamp>& root)
{
    CSS_NUMERIC_RETURN_IF_EXCEPTION(min, CSSNumericValue::reifyMathExpression(root->min));
    CSS_NUMERIC_RETURN_IF_EXCEPTION(val, CSSNumericValue::reifyMathExpression(root->val));
    CSS_NUMERIC_RETURN_IF_EXCEPTION(max, CSSNumericValue::reifyMathExpression(root->max));
    return convertToExceptionOrNumericValue(CSSMathClamp::create(WTF::move(min), WTF::move(val), WTF::move(max)));
}

template<typename Op> static ExceptionOr<Ref<CSSNumericValue>> reifyMathExpression(const CSSCalc::IndirectNode<Op>&)
{
    return Exception { ExceptionCode::UnknownError };
}

// https://drafts.css-houdini.org/css-typed-om/#reify-a-math-expression
ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyMathExpression(const CSS::UnevaluatedCalcBase& calc)
{
    return CSSNumericValue::reifyMathExpression(calc.calcValue().tree().root);
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyMathExpression(const CSSCalc::Tree& tree)
{
    return CSSNumericValue::reifyMathExpression(tree.root);
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyMathExpression(const CSSCalc::Child& root)
{
    return WTF::switchOn(root, [](const auto& child) { return WebCore::reifyMathExpression(child); });
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyMathExpression(const CSSCalc::ChildOrNone& root)
{
    return WTF::switchOn(root,
        [](const CSSCalc::Child& child) -> ExceptionOr<Ref<CSSNumericValue>> { return CSSNumericValue::reifyMathExpression(child); },
        [](const CSS::Keyword::None&) -> ExceptionOr<Ref<CSSNumericValue>> { return Exception { ExceptionCode::UnknownError }; }
    );
}

static Ref<CSSNumericValue> negate(Ref<CSSNumericValue>&& value)
{
    // https://drafts.css-houdini.org/css-typed-om/#cssmath-negate-a-cssnumericvalue
    if (auto* mathNegate = dynamicDowncast<CSSMathNegate>(value.get()))
        return mathNegate->value();
    if (RefPtr unitValue = dynamicDowncast<CSSUnitValue>(value))
        return CSSUnitValue::create(-unitValue->value(), unitValue->unitEnum());
    return CSSMathNegate::create(WTF::move(value));
}

static ExceptionOr<Ref<CSSNumericValue>> invert(Ref<CSSNumericValue>&& value)
{
    // https://drafts.css-houdini.org/css-typed-om/#cssmath-invert-a-cssnumericvalue
    if (RefPtr mathInvert = dynamicDowncast<CSSMathInvert>(value))
        return protect(mathInvert->value());

    if (RefPtr unitValue = dynamicDowncast<CSSUnitValue>(value)) {
        if (unitValue->unitEnum() == CSSUnitType::Number) {
            if (unitValue->value() == 0.0 || unitValue->value() == -0.0)
                return Exception { ExceptionCode::RangeError };
            return Ref<CSSNumericValue> { CSSUnitValue::create(1.0 / unitValue->value(), unitValue->unitEnum()) };
        }
    }

    return Ref<CSSNumericValue> { CSSMathInvert::create(WTF::move(value)) };
}

template<typename T>
static RefPtr<CSSNumericValue> operationOnValuesOfSameUnit(NOESCAPE const T& operation, const Vector<Ref<CSSNumericValue>>& values)
{
    bool allValuesHaveSameUnit = values.size() && std::ranges::all_of(values, [&](auto& value) {
        auto* unitValue = dynamicDowncast<CSSUnitValue>(value.get());
        return unitValue && unitValue->unitEnum() == downcast<CSSUnitValue>(values[0].get()).unitEnum();
    });
    if (allValuesHaveSameUnit) {
        Ref firstUnitValue = downcast<CSSUnitValue>(values[0]);
        auto unit = firstUnitValue->unitEnum();
        double result = firstUnitValue->value();
        for (size_t i = 1; i < values.size(); ++i)
            result = operation(result, downcast<CSSUnitValue>(values[i].get()).value());
        return CSSUnitValue::create(result, unit);
    }
    return nullptr;
}

template<typename T> Vector<Ref<CSSNumericValue>> CSSNumericValue::prependItemsOfTypeOrThis(Vector<Ref<CSSNumericValue>>&& numericValues)
{
    Vector<Ref<CSSNumericValue>> values;
    if (T* t = dynamicDowncast<T>(*this))
        values.appendVector(t->values().array());
    else
        values.append(*this);
    values.appendVector(numericValues);
    return values;
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::addInternal(Vector<Ref<CSSNumericValue>>&& numericValues)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-add
    auto values = prependItemsOfTypeOrThis<CSSMathSum>(WTF::move(numericValues));

    if (auto result = operationOnValuesOfSameUnit(std::plus<double>(), values))
        return { *result };

    return convertToExceptionOrNumericValue(CSSMathSum::create(WTF::move(values)));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::add(FixedVector<CSSNumberish>&& values)
{
    return addInternal(WTF::map(WTF::move(values), rectifyNumberish));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::sub(FixedVector<CSSNumberish>&& values)
{
    return addInternal(WTF::map(WTF::move(values), [] (CSSNumberish&& numberish) {
        return WebCore::negate(rectifyNumberish(WTF::move(numberish)));
    }));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::multiplyInternal(Vector<Ref<CSSNumericValue>>&& numericValues)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-mul
    auto values = prependItemsOfTypeOrThis<CSSMathProduct>(WTF::move(numericValues));

    bool allUnitValues = std::ranges::all_of(values, [](auto& value) {
        return is<CSSUnitValue>(value.get());
    });
    if (allUnitValues) {
        bool multipleUnitsFound { false };
        std::optional<size_t> nonNumberUnitIndex;
        for (size_t i = 0; i < values.size(); ++i) {
            auto unit = downcast<CSSUnitValue>(values[i].get()).unitEnum();
            if (unit == CSSUnitType::Number)
                continue;
            if (nonNumberUnitIndex) {
                multipleUnitsFound = true;
                break;
            }
            nonNumberUnitIndex = i;
        }
        if (!multipleUnitsFound) {
            double product = 1;
            for (const Ref<CSSNumericValue>& value : values)
                product *= downcast<CSSUnitValue>(value.get()).value();
            auto unit = nonNumberUnitIndex ? downcast<CSSUnitValue>(values[*nonNumberUnitIndex].get()).unitEnum() : CSSUnitType::Number;
            return { CSSUnitValue::create(product, unit) };
        }
    }

    return convertToExceptionOrNumericValue(CSSMathProduct::create(WTF::move(values)));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::mul(FixedVector<CSSNumberish>&& values)
{
    return multiplyInternal(WTF::map(WTF::move(values), rectifyNumberish));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::div(FixedVector<CSSNumberish>&& values)
{
    Vector<Ref<CSSNumericValue>> invertedValues(ReserveCapacityTag { }, values.size());
    for (auto&& value : WTF::move(values)) {
        CSS_NUMERIC_RETURN_IF_EXCEPTION(inverted, invert(rectifyNumberish(WTF::move(value))));
        invertedValues.append(WTF::move(inverted));
    }
    return multiplyInternal(WTF::move(invertedValues));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::min(FixedVector<CSSNumberish>&& numberishes)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-min
    auto values = prependItemsOfTypeOrThis<CSSMathMin>(WTF::map(WTF::move(numberishes), rectifyNumberish));
    
    if (auto result = operationOnValuesOfSameUnit<const double&(*)(const double&, const double&)>(std::min<double>, values))
        return { *result };

    return convertToExceptionOrNumericValue(CSSMathMin::create(WTF::move(values)));
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::max(FixedVector<CSSNumberish>&& numberishes)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-max
    auto values = prependItemsOfTypeOrThis<CSSMathMax>(WTF::map(WTF::move(numberishes), rectifyNumberish));
    
    if (auto result = operationOnValuesOfSameUnit<const double&(*)(const double&, const double&)>(std::max<double>, values))
        return { *result };

    return convertToExceptionOrNumericValue(CSSMathMax::create(WTF::move(values)));
}

Ref<CSSNumericValue> CSSNumericValue::rectifyNumberish(CSSNumberish&& numberish)
{
    // https://drafts.css-houdini.org/css-typed-om/#rectify-a-numberish-value
    return WTF::switchOn(numberish,
        [](Ref<CSSNumericValue>& value) {
            return value;
        },
        [](double value) {
            return Ref<CSSNumericValue> { CSSNumericFactory::number(value) };
        }
    );
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyValue(Document& document, const CSSValue& cssValue)
{
    auto* primitiveValue = dynamicDowncast<CSSPrimitiveValue>(cssValue);
    if (!primitiveValue)
        return Exception { ExceptionCode::TypeError };
    return reifyValue(document, *primitiveValue);
}

ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::reifyValue(Document&, const CSSPrimitiveValue& primitiveValue)
{
    return WTF::switchOn(primitiveValue,
        [&](const CSSPrimitiveValue::Calc& calc) -> ExceptionOr<Ref<CSSNumericValue>> {
            return reifyMathExpression(calc);
        },
        [&](const CSSPrimitiveValue::Raw& raw) -> ExceptionOr<Ref<CSSNumericValue>> {
            if (raw.unit == CSSUnitType::Integer) {
                // Integer is special cased to resolved the same as <number>.
                return upcast<CSSNumericValue>(CSSUnitValue::create(raw.value, CSSUnitType::Number));
            } else {
                return upcast<CSSNumericValue>(CSSUnitValue::create(raw.value, raw.unit));
            }
        }
    );
}

bool CSSNumericValue::equals(FixedVector<CSSNumberish>&& values)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-equals
    auto numericValues = WTF::map(WTF::move(values), rectifyNumberish);
    return std::ranges::all_of(numericValues, [&](auto& value) {
        return this->equals(value.get());
    });
}

ExceptionOr<Ref<CSSUnitValue>> CSSNumericValue::to(RefPtr<StringImpl>&& unit)
{
    return to(CSSUnitValue::parseUnit(unit));
}

// https://drafts.css-houdini.org/css-typed-om/#create-a-cssunitvalue-from-a-sum-value-item
static RefPtr<CSSUnitValue> createCSSUnitValueFromAddend(CSSNumericValue::Addend addend)
{
    if (addend.units.size() > 1)
        return nullptr;
    if (addend.units.isEmpty())
        return CSSUnitValue::create(addend.value, CSSUnitType::Number);
    auto unit = addend.units.begin();
    if (unit->value != 1)
        return nullptr;
    return CSSUnitValue::create(addend.value, unit->key);
}

ExceptionOr<Ref<CSSUnitValue>> CSSNumericValue::to(CSSUnitType unit)
{
    // https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-to
    auto type = CSSNumericType::create(unit);
    if (!type)
        return Exception { ExceptionCode::SyntaxError };

    auto sumValue = toSumValue();
    if (!sumValue || sumValue->size() != 1)
        return Exception { ExceptionCode::TypeError };

    auto& addend = (*sumValue)[0];
    auto unconverted = createCSSUnitValueFromAddend(addend);
    if (!unconverted)
        return Exception { ExceptionCode::TypeError };

    auto converted = unconverted->convertTo(unit);
    if (!converted)
        return Exception { ExceptionCode::TypeError };
    return converted.releaseNonNull();
}

// https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-tosum
ExceptionOr<Ref<CSSMathSum>> CSSNumericValue::toSum(FixedVector<RefPtr<StringImpl>>&& units)
{
    UNUSED_PARAM(units);
    Vector<CSSUnitType> parsedUnits(ReserveCapacityTag { }, units.size());
    for (auto& unit : units) {
        auto parsedUnit = CSSUnitValue::parseUnit(unit);
        if (parsedUnit == CSSUnitType::Unknown)
            return Exception { ExceptionCode::SyntaxError, "Invalid unit parameter"_si };
        parsedUnits.append(parsedUnit);
    }
    auto sumValue = toSumValue();
    if (!sumValue)
        return Exception { ExceptionCode::TypeError, "Could not create a sum value"_si };

    Vector<Ref<CSSNumericValue>> values(ReserveCapacityTag { }, sumValue->size());
    for (auto& addend : *sumValue) {
        auto cssUnitValue = createCSSUnitValueFromAddend(addend);
        if (!cssUnitValue)
            return Exception { ExceptionCode::TypeError, "Could not create CSSUnitValue"_si };
        values.append(cssUnitValue.releaseNonNull());
    }

    if (parsedUnits.isEmpty()) {
        std::ranges::sort(values, [](auto& a, auto& b) {
            return is_lt(compareSpans(downcast<CSSUnitValue>(a).unitSerialization().span(), downcast<CSSUnitValue>(b).unitSerialization().span()));
        });
        return CSSMathSum::create(WTF::move(values));
    }

    Vector<Ref<CSSNumericValue>> result;
    for (auto& parsedUnit : parsedUnits) {
        auto temp = CSSUnitValue::create(0, parsedUnit);
        for (size_t i = 0; i < values.size();) {
            Ref value = downcast<CSSUnitValue>(values[i]);
            if (auto convertedValue = value->convertTo(parsedUnit)) {
                temp->setValue(temp->value() + convertedValue->value());
                values.removeAt(i);
            } else
                ++i;
        }
        result.append(WTF::move(temp));
    }

    if (!values.isEmpty())
        return Exception { ExceptionCode::TypeError, "Failed to convert all values"_si };

    return CSSMathSum::create(WTF::move(result));
}

// https://drafts.css-houdini.org/css-typed-om/#dom-cssnumericvalue-parse
ExceptionOr<Ref<CSSNumericValue>> CSSNumericValue::parse(Document& document, RefPtr<StringImpl>&& cssText)
{
    auto reifyNumericToken = [](const auto& token) -> ExceptionOr<Ref<CSSNumericValue>> {
        if (token.type() == CSSParserTokenType::DimensionToken && !CSSNumericType::create(token.unitType()))
            return Exception { ExceptionCode::SyntaxError, "Failed to parse CSS text"_si };
        return convertToExceptionOrNumericValue(CSSUnitValue::create(token.numericValue(), token.unitType()));
    };

    if (auto token = lexNumericToken(StringView { cssText }.trim(isASCIIWhitespace<char16_t>)))
        return reifyNumericToken(*token);

    CSSTokenizer tokenizer(cssText);
    auto range = tokenizer.tokenRange();
    range.consumeWhitespace();
    if (range.atEnd())
        return Exception { ExceptionCode::SyntaxError, "Failed to parse CSS text"_si };
    auto componentValueStart = range;
    range.consumeComponentValue();
    auto componentValueEnd = range;
    range.consumeWhitespace();
    if (!range.atEnd())
        return Exception { ExceptionCode::SyntaxError, "Failed to parse CSS text"_si };

    auto componentValueRange = componentValueStart.rangeUntil(componentValueEnd);
    // https://drafts.css-houdini.org/css-typed-om/#reify-a-numeric-value
    switch (componentValueRange.peek().type()) {
    case CSSParserTokenType::DimensionToken:
    case CSSParserTokenType::NumberToken:
    case CSSParserTokenType::PercentageToken:
        return reifyNumericToken(componentValueRange.consumeIncludingWhitespace());
    case CSSParserTokenType::FunctionToken: {
        auto functionID = componentValueRange.peek().functionId();
        if (functionID == CSSValueID::Calc || functionID == CSSValueID::Min || functionID == CSSValueID::Max || functionID == CSSValueID::Clamp) {
            // FIXME: The spec is unclear on what context to use when parsing in CSSNumericValue so for the time-being, we use `Category::LengthPercentage`, as it is the most permissive.
            // See https://github.com/w3c/csswg-drafts/issues/10753

            auto parserContext = CSSParserContext { document };
            auto parserState = CSS::PropertyParserState {
                .context = parserContext,
            };
            auto parserOptions = CSSCalc::ParserOptions {
                .category = CSS::Category::LengthPercentage,
                .range = CSS::All,
                .allowedSymbols = { },
                .propertyOptions = { },
            };
            auto simplificationOptions = CSSCalc::SimplificationOptions {
                .category = CSS::Category::LengthPercentage,
                .range = CSS::All,
                .conversionData = std::nullopt,
                .symbolTable = { },
                .allowZeroValueLengthRemovalFromSum = false,
            };
            auto tree = CSSCalc::parseAndSimplify(componentValueRange, parserState, parserOptions, simplificationOptions);
            if (!tree)
                return Exception { ExceptionCode::SyntaxError, "Failed to parse CSS text"_si };

            return reifyMathExpression(*tree);
        }
        break;
    }
    default:
        break;
    }
    return Exception { ExceptionCode::SyntaxError, "Failed to parse CSS text"_si };
}

} // namespace WebCore

#undef CSS_NUMERIC_RETURN_IF_EXCEPTION
