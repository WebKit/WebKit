/*
// Copyright (C) 2016-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Samuel Weinig <sam@webkit.org>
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

#include "config.h"
#include "CSSPropertyParserConsumer+Transform.h"

#include "CSSCalcTree+Copy.h"
#include "CSSCalcValue.h"
#include "CSSFunctionValue.h"
#include "CSSKeywordValue.h"
#include "CSSParserContext.h"
#include "CSSParserTokenRange.h"
#include "CSSPortalStageValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSPropertyParserConsumer+AngleDefinitions.h"
#include "CSSPropertyParserConsumer+Background.h"
#include "CSSPropertyParserConsumer+CSSPrimitiveValueResolver.h"
#include "CSSPropertyParserConsumer+Ident.h"
#include "CSSPropertyParserConsumer+LengthDefinitions.h"
#include "CSSPropertyParserConsumer+LengthPercentageDefinitions.h"
#include "CSSPropertyParserConsumer+MetaConsumer.h"
#include "CSSPropertyParserConsumer+NumberDefinitions.h"
#include "CSSPropertyParserConsumer+Percentage.h"
#include "CSSPropertyParserConsumer+PercentageDefinitions.h"
#include "CSSPropertyParserConsumer+Primitives.h"
#include "CSSPropertyParserState.h"
#include "CSSPropertyParsing.h"
#include "CSSTransformListValue.h"
#include "CSSValueList.h"
#include "CSSValuePool.h"
#include "StyleBuilderState.h"
#include "StyleComputedStyle.h"
#include "StyleTransform.h"
#include "StyleValueTypes+CSSValueConversion.h"

namespace WebCore::CSSPropertyParserHelpers {

RefPtr<CSSValue> consumeRotate3dFunction(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-2/#funcdef-rotate3d
    // rotate3d() = rotate3d( <number> , <number> , <number> , [ <angle> | <zero> ] )

    auto consumeParameters = [](auto& args, auto& state) -> std::optional<CSSValueListBuilder> {
        auto firstValue = CSSPrimitiveValueResolver<CSS::Number<>>::consumeAndResolve(args, state);
        if (!firstValue)
            return { };

        if (!consumeCommaIncludingWhitespace(args))
            return { };

        auto secondValue = CSSPrimitiveValueResolver<CSS::Number<>>::consumeAndResolve(args, state);
        if (!secondValue)
            return { };

        if (!consumeCommaIncludingWhitespace(args))
            return { };

        auto thirdValue = CSSPrimitiveValueResolver<CSS::Number<>>::consumeAndResolve(args, state);
        if (!thirdValue)
            return { };

        if (!consumeCommaIncludingWhitespace(args))
            return { };

        auto angle = CSSPrimitiveValueResolver<CSS::Angle<>>::consumeAndResolve(args, state, { .unitlessZeroAngle = UnitlessZeroQuirk::Allow });
        if (!angle)
            return { };

        CSSValueListBuilder parameters;
        parameters.append(firstValue.releaseNonNull());
        parameters.append(secondValue.releaseNonNull());
        parameters.append(thirdValue.releaseNonNull());
        parameters.append(angle.releaseNonNull());
        return { WTF::move(parameters) };
    };

    auto functionId = range.peek().functionId();
    if (functionId != CSSValueID::Rotate3d)
        return { };

    auto rangeCopy = range;
    auto args = consumeFunction(rangeCopy);
    if (args.atEnd())
        return { };

    auto parameters = consumeParameters(args, state);
    if (!parameters || !args.atEnd())
        return { };

    range = rangeCopy;
    return CSSFunctionValue::create(functionId, WTF::move(*parameters));
}

RefPtr<CSSValue> consumeTranslateFunction(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-1/#funcdef-transform-translate
    // translate() = translate( <length-percentage> , <length-percentage>? )

    auto consumeParameters = [](auto& args, auto& state) -> std::optional<CSSValueListBuilder> {
        CSSValueListBuilder arguments;

        auto firstValue = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(args, state);
        if (!firstValue)
            return { };
        arguments.append(firstValue.releaseNonNull());

        if (consumeCommaIncludingWhitespace(args)) {
            auto secondValue = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(args, state);
            if (!secondValue)
                return { };
            // A second value of `0` is the same as no second argument, so there is no need to store one if we know it is `0`.
            if (secondValue->isZero() != true)
                arguments.append(secondValue.releaseNonNull());
        }

        return { WTF::move(arguments) };
    };

    auto functionId = range.peek().functionId();
    if (functionId != CSSValueID::Translate)
        return { };

    auto rangeCopy = range;
    auto args = consumeFunction(rangeCopy);
    if (args.atEnd())
        return { };

    auto parameters = consumeParameters(args, state);
    if (!parameters || !args.atEnd())
        return { };

    range = rangeCopy;
    return CSSFunctionValue::create(functionId, WTF::move(*parameters));
}

RefPtr<CSSValue> consumeTranslate3dFunction(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-2/#funcdef-translate3d
    // translate3d() = translate3d( <length-percentage> , <length-percentage> , <length> )

    auto consumeParameters = [](auto& args, auto& state) -> std::optional<CSSValueListBuilder> {
        auto firstValue = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(args, state);
        if (!firstValue)
            return { };

        if (!consumeCommaIncludingWhitespace(args))
            return { };

        auto secondValue = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(args, state);
        if (!secondValue)
            return { };

        if (!consumeCommaIncludingWhitespace(args))
            return { };

        auto thirdValue = CSSPrimitiveValueResolver<CSS::Length<>>::consumeAndResolve(args, state);
        if (!thirdValue)
            return { };

        CSSValueListBuilder parameters;
        parameters.append(firstValue.releaseNonNull());
        parameters.append(secondValue.releaseNonNull());
        parameters.append(thirdValue.releaseNonNull());
        return { WTF::move(parameters) };
    };

    auto functionId = range.peek().functionId();
    if (functionId != CSSValueID::Translate3d)
        return { };

    auto rangeCopy = range;
    auto args = consumeFunction(rangeCopy);
    if (args.atEnd())
        return { };

    auto parameters = consumeParameters(args, state);
    if (!parameters || !args.atEnd())
        return { };

    range = rangeCopy;
    return CSSFunctionValue::create(functionId, WTF::move(*parameters));
}

RefPtr<CSSValue> consumeTranslate(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-2/#propdef-translate
    // none | <length-percentage> [ <length-percentage> <length>? ]?

    if (range.peek().id() == CSSValueID::None)
        return consumeIdent(range);

    // https://drafts.csswg.org/css-transforms-2/#propdef-translate
    //
    // The translate property accepts 1-3 values, each specifying a translation against one axis, in the order X, Y, then Z.
    // If only one or two values are given, this specifies a 2d translation, equivalent to the translate() function. If the second
    // value is missing, it defaults to 0px. If three values are given, this specifies a 3d translation, equivalent to the
    // translate3d() function.

    auto x = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(range, state);
    if (!x)
        return nullptr;

    range.consumeWhitespace();

    if (range.atEnd())
        return CSSValueList::createSpaceSeparated(x.releaseNonNull());

    auto y = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(range, state);
    if (!y)
        return nullptr;

    range.consumeWhitespace();

    // If we have a calc() or non-zero y value, we can directly add it to the list. We only
    // want to add a zero y value if a non-zero z value is specified.
    // Always include 0% in serialization per-spec.
    bool haveNonZeroY = y->isCalculated() || y->isPercentage() || !*y->isZero();

    if (range.atEnd()) {
        if (!haveNonZeroY)
            return CSSValueList::createSpaceSeparated(x.releaseNonNull());
        return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull());
    }

    auto z = CSSPrimitiveValueResolver<CSS::Length<>>::consumeAndResolve(range, state);
    if (!z)
        return nullptr;

    // If the z value is a zero value and not a percent value, we have nothing left to add to the list.
    bool haveNonZeroZ = z->isCalculated() || z->isPercentage() || !*z->isZero();

    if (!haveNonZeroY && !haveNonZeroZ)
        return CSSValueList::createSpaceSeparated(x.releaseNonNull());
    if (!haveNonZeroZ)
        return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull());
    return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull(), z.releaseNonNull());
}

static Ref<CSSPrimitiveValue> negatedCalc(const CSSCalc::Value& value)
{
    auto tree = CSSCalc::copy(value.tree());
    auto type = tree.type;
    tree.root = CSSCalc::makeChild(CSSCalc::multiply(CSSCalc::makeChild(CSSCalc::Number { .value = -1 }), WTF::move(tree.root)), type);
    return CSSPrimitiveValue::create(CSS::UnevaluatedCalcBase { CSSCalc::Value::create(value.category(), value.range(), WTF::move(tree)) });
}

RefPtr<CSSValue> consumeRotate(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-2/#propdef-rotate
    // none | <angle> | [ x | y | z | <number>{3} ] && <angle>

    if (range.peek().id() == CSSValueID::None)
        return consumeIdent(range);

    // https://www.w3.org/TR/css-transforms-2/#propdef-rotate
    //
    // The rotate property accepts an angle to rotate an element, and optionally an axis to rotate it around.
    //
    // If the axis is omitted, this specifies a 2d rotation, equivalent to the rotate() function.
    //
    // Otherwise, it specifies a 3d rotation: if x, y, or z is given, it specifies a rotation around that axis,
    // equivalent to the rotateX()/etc 3d transform functions. Alternately, the axis can be specified explicitly
    // by giving three numbers representing the x, y, and z components of an origin-centered vector, equivalent
    // to the rotate3d() function.

    CSSValueListBuilder list;
    RefPtr<CSSPrimitiveValue> angle;
    RefPtr<CSSKeywordValue> axisIdentifier;

    while (!range.atEnd()) {
        // First, attempt to parse a number, which might be in a series of 3 specifying the rotation axis.
        if (auto parsedNumber = CSSPrimitiveValueResolver<CSS::Number<>>::consumeAndResolve(range, state)) {
            // If we've encountered an axis identifier, then this value is invalid.
            if (axisIdentifier)
                return nullptr;
            list.append(parsedNumber.releaseNonNull());
            range.consumeWhitespace();
            continue;
        }

        // Then, attempt to parse an angle. We try this as a fallback rather than the first option because
        // a unitless 0 angle would be consumed as an angle.
        if (auto parsedAngle = CSSPrimitiveValueResolver<CSS::Angle<>>::consumeAndResolve(range, state)) {
            // If we had already parsed an angle or numbers but not 3 in a row, this value is invalid.
            if (angle || (!list.isEmpty() && list.size() != 3))
                return nullptr;
            angle = WTF::move(parsedAngle);
            range.consumeWhitespace();
            continue;
        }

        // Finally, attempt to parse one of the axis identifiers.
        auto parsedIdent = consumeIdent<CSSValueID::X, CSSValueID::Y, CSSValueID::Z>(range);
        // If we failed to find one of those identifiers or one was already specified, or we'd previously
        // encountered numbers to specify a rotation axis, then this value is invalid.
        if (!parsedIdent || axisIdentifier || !list.isEmpty())
            return nullptr;
        axisIdentifier = WTF::move(parsedIdent);
        range.consumeWhitespace();
    }

    // We must have an angle to have a valid value.
    if (!angle)
        return nullptr;

    auto knownToBeZero = [](std::optional<bool> value) -> bool {
        return value && *value;
    };

    auto knownToBeNotZero = [](std::optional<bool> value) -> bool {
        return value && !*value;
    };

    auto knownToBeNegative = [](std::optional<bool> value) -> bool {
        return value && *value;
    };

    if (list.size() == 3) {
        // The first valid case is if we have 3 items in the list, meaning we parsed three consecutive number values
        // to specify the rotation axis. In that case, we must not also have encountered an axis identifier.
        ASSERT(!axisIdentifier);

        // Now we must check the values since if we have a vector in the x, y or z axis alone we must serialize to the
        // matching identifier.
        Ref x = downcast<CSSPrimitiveValue>(list[0].get());
        Ref y = downcast<CSSPrimitiveValue>(list[1].get());
        Ref z = downcast<CSSPrimitiveValue>(list[2].get());
        auto xIsZero = x->isZero();
        auto yIsZero = y->isZero();
        auto zIsZero = z->isZero();

        // If the axis points in the reverse direction of a named axis, it still serializes to the matching keyword
        // (or is omitted, for z), but the angle is negated so that the same rotation is represented.
        // https://drafts.csswg.org/css-transforms-2/#individual-transform-serialization
        auto angleAlong = [&](const CSSPrimitiveValue& axis) -> Ref<CSSPrimitiveValue> {
            if (knownToBeNegative(axis.isNegative())) {
                return angle->switchOn(
                    [](const CSS::UnevaluatedCalcBase& calc) -> Ref<CSSPrimitiveValue> {
                        return negatedCalc(calc.calcValue());
                    },
                    [](const CSSPrimitiveValue::Raw& raw) -> Ref<CSSPrimitiveValue> {
                        return CSSPrimitiveValue::create(-raw.value, raw.unit);
                    }
                );
            }
            return angle.releaseNonNull();
        };

        if (knownToBeNotZero(xIsZero) && knownToBeZero(yIsZero) && knownToBeZero(zIsZero))
            return CSSValueList::createSpaceSeparated(CSSKeywordValue::create(CSSValueID::X), angleAlong(x));
        if (knownToBeZero(xIsZero) && knownToBeNotZero(yIsZero) && knownToBeZero(zIsZero))
            return CSSValueList::createSpaceSeparated(CSSKeywordValue::create(CSSValueID::Y), angleAlong(y));
        if (knownToBeZero(xIsZero) && knownToBeZero(yIsZero) && knownToBeNotZero(zIsZero))
            return CSSValueList::createSpaceSeparated(angleAlong(z));

        list.append(angle.releaseNonNull());
        return CSSValueList::createSpaceSeparated(WTF::move(list));
    }

    if (list.isEmpty()) {
        // The second valid case is if we have no item in the list, meaning we have either an optional rotation axis
        // using an identifier. In that case, we must add the axis identifier is specified and then add the angle.
        if (axisIdentifier && axisIdentifier->valueID() != CSSValueID::Z)
            return CSSValueList::createSpaceSeparated(axisIdentifier.releaseNonNull(), angle.releaseNonNull());
        return CSSValueList::createSpaceSeparated(angle.releaseNonNull());
    }

    return nullptr;
}

RefPtr<CSSValue> consumeScale(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // https://drafts.csswg.org/css-transforms-2/#propdef-scale
    // none | [ <number> | <percentage> ]{1,3}

    if (range.peek().id() == CSSValueID::None)
        return consumeIdent(range);

    // https://www.w3.org/TR/css-transforms-2/#propdef-scale
    //
    // The scale property accepts 1-3 values, each specifying a scale along one axis, in order X, Y, then Z.
    //
    // If only the X value is given, the Y value defaults to the same value.
    //
    // If one or two values are given, this specifies a 2d scaling, equivalent to the scale() function.
    // If three values are given, this specifies a 3d scaling, equivalent to the scale3d() function.

    auto x = consumePercentageDividedBy100OrNumber(range, state);
    if (!x)
        return nullptr;

    range.consumeWhitespace();

    if (range.atEnd())
        return CSSValueList::createSpaceSeparated(x.releaseNonNull());

    auto y = consumePercentageDividedBy100OrNumber(range, state);
    if (!y)
        return nullptr;

    range.consumeWhitespace();

    auto xRaw = x->raw();
    auto yRaw = y->raw();

    if (range.atEnd()) {
        if (!xRaw || !yRaw || *xRaw != *yRaw)
            return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull());

        return CSSValueList::createSpaceSeparated(x.releaseNonNull());
    }

    auto z = consumePercentageDividedBy100OrNumber(range, state);
    if (!z)
        return nullptr;

    auto zRaw = z->raw();

    if (!zRaw || zRaw->value != 1.0)
        return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull(), z.releaseNonNull());

    if (!xRaw || !yRaw || *xRaw != *yRaw)
        return CSSValueList::createSpaceSeparated(x.releaseNonNull(), y.releaseNonNull());

    return CSSValueList::createSpaceSeparated(x.releaseNonNull());
}

std::optional<Style::Transform> parseTransformRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    auto tokenizer = CSSTokenizer(string);
    auto range = tokenizer.tokenRange();

    // Handle leading whitespace.
    range.consumeWhitespace();

    auto state = CSS::PropertyParserState { .context = context, .absoluteLengthUnitsOnly = true };
    auto parsedValue = CSSPropertyParsing::consumeTransform(range, state);
    if (!parsedValue)
        return { };

    // Handle trailing whitespace.
    range.consumeWhitespace();

    if (!range.atEnd())
        return { };

    auto dummyStyle = Style::ComputedStyle::create();
    auto dummyState = Style::BuilderState::create(dummyStyle, Style::BuilderContext { document });

    ASSERT(parsedValue->computedStyleDependencies().isAbsolute());

    return Style::toStyleFromCSSValue<Style::Transform>(*CheckedPtr { dummyState.ptr() }, *parsedValue);
}

#if ENABLE(SPATIAL_PORTAL)

static void flattenTransformListValues(CSSValueListBuilder& builder, CSSValue& transformList)
{
    builder.appendVector(downcast<CSSTransformListValue>(transformList).copyValues());
}

RefPtr<CSSValue> consumePortalTransform(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'portal-transform'> = none | auto | auto? <transform-list> | <transform-list> auto <transform-list>?
    // https://webkit.github.io/explainers/css-spatial/Overview.html#stage-transform

    if (range.peek().id() == CSSValueID::None)
        return consumeIdent(range);

    RefPtr leadingAuto = consumeIdent<CSSValueID::Auto>(range);
    RefPtr firstList = CSSPropertyParsing::consumeTransformList(range, state);

    if (leadingAuto) {
        // `auto` | `auto <transform-list>`
        if (!firstList)
            return leadingAuto;

        CSSValueListBuilder builder;
        builder.append(leadingAuto.releaseNonNull());
        flattenTransformListValues(builder, *firstList);
        return CSSValueList::createSpaceSeparated(WTF::move(builder));
    }

    if (!firstList)
        return nullptr;

    RefPtr trailingAuto = consumeIdent<CSSValueID::Auto>(range);
    if (!trailingAuto)
        return firstList; // `<transform-list>`

    // `<transform-list> auto` | `<transform-list> auto <transform-list>`
    CSSValueListBuilder builder;
    flattenTransformListValues(builder, *firstList);
    builder.append(trailingAuto.releaseNonNull());

    if (RefPtr secondList = CSSPropertyParsing::consumeTransformList(range, state))
        flattenTransformListValues(builder, *secondList);

    return CSSValueList::createSpaceSeparated(WTF::move(builder));
}

static std::optional<CSS::PortalStage> consumeUnresolvedPortalStage(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'portal-stage'> = [ auto | <length> ]{1,4} [ / [ auto | <length> ]{1,2} ]?
    // https://drafts.csswg.org/css-spatial-1/#propdef-portal-stage

    auto consumeEdge = [&] -> std::optional<CSS::PortalStageEdge> {
        if (auto autoKeyword = consumeSpecificUnresolvedIdent<CSS::Keyword::Auto>(range))
            return CSS::PortalStageEdge { *autoKeyword };
        return MetaConsumer<CSS::PortalStageEdge::Length>::consume(range, state);
    };

    std::array<std::optional<CSS::PortalStageEdge>, 4> sides;
    for (auto& side : sides) {
        side = consumeEdge();
        if (!side)
            break;
    }
    if (!sides[0])
        return std::nullopt;

    auto completedSides = completeQuadFromArray<CSS::PortalStage::Sides>(WTF::move(sides));

    if (!consumeSlashIncludingWhitespace(range))
        return CSS::PortalStage { WTF::move(completedSides), std::nullopt };

    auto back = consumeEdge();
    if (!back)
        return std::nullopt;

    return CSS::PortalStage { WTF::move(completedSides), CSS::PortalStageDepth { WTF::move(*back), consumeEdge() } };
}

RefPtr<CSSValue> consumePortalStage(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    if (auto unresolved = consumeUnresolvedPortalStage(range, state))
        return CSSPortalStageValue::create(WTF::move(*unresolved));
    return nullptr;
}

#endif // ENABLE(SPATIAL_PORTAL)

} // namespace WebCore::CSSPropertyParserHelpers
