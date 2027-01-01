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

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/StyleMargin.h>
#include <WebCore/StylePrimitiveNumericTypes.h>
#include <WebCore/StyleSizeOrKeyword.h>

namespace TestWebKitAPI {

using namespace WebCore::CSS::Literals;
namespace CSS = WebCore::CSS;
namespace Style = WebCore::Style;

using LengthPercentage = Style::LengthPercentage<CSS::Nonnegative>;
using Flex = Style::Flex<CSS::Nonnegative>;

// <length-percentage [0,inf]> | <flex [0,inf]> | min-content | max-content | auto
using TrackBreadth = Style::PrimitiveNumericOrKeyword<LengthPercentage, Flex, CSS::Keyword::MinContent, CSS::Keyword::MaxContent, CSS::Keyword::Auto>;

static_assert(std::same_as<LengthPercentage::ResolvedValueType, float>);
static_assert(std::same_as<Flex::ResolvedValueType, double>);
static_assert(sizeof(LengthPercentage) == 8);
static_assert(sizeof(TrackBreadth) == 16);
static_assert(Style::PrimitiveNumericOrKeywordDerived<TrackBreadth>);
static_assert(!Style::LengthPercentageOrKeywordDerived<TrackBreadth>);
static_assert(Style::LengthPercentageOrKeywordDerived<Style::PrimitiveNumericOrKeyword<LengthPercentage, CSS::Keyword::Auto>>);

static_assert(std::same_as<TrackBreadth::LengthPercentage, LengthPercentage>);
static_assert(std::same_as<TrackBreadth::Flex, Flex>);

template<typename T> concept HasCalcSizeName = requires { typename T::CalcSize; };
static_assert(!HasCalcSizeName<TrackBreadth>);
static_assert(HasCalcSizeName<Style::SizeOrKeyword<CSS::Keyword::Auto>>);
static_assert(sizeof(Style::SizeOrKeyword<CSS::Keyword::Auto>) == sizeof(LengthPercentage));

static ASCIILiteral alternativeName(const TrackBreadth& value)
{
    return value.switchOn(
        [](const TrackBreadth::Dimension&) { return "dimension"_s; },
        [](const TrackBreadth::Percentage&) { return "percentage"_s; },
        [](const TrackBreadth::Calc&) { return "calc"_s; },
        [](const Flex&) { return "flex"_s; },
        [](const CSS::Keyword::MinContent&) { return "min-content"_s; },
        [](const CSS::Keyword::MaxContent&) { return "max-content"_s; },
        [](const CSS::Keyword::Auto&) { return "auto"_s; }
    );
}

static ASCIILiteral numericAlternativeName(const TrackBreadth& value)
{
    return value.switchOnUsingNumeric(
        [](const LengthPercentage&) { return "length-percentage"_s; },
        [](const Flex&) { return "flex"_s; },
        [](const auto&) { return "keyword"_s; }
    );
}

TEST(WebCore, StylePrimitiveNumericOrKeywordMultipleNumericTypes)
{
    TrackBreadth length { 10_css_px };
    EXPECT_EQ(alternativeName(length), "dimension"_s);
    EXPECT_EQ(numericAlternativeName(length), "length-percentage"_s);
    EXPECT_TRUE(length.holdsAlternative<LengthPercentage>());
    EXPECT_FALSE(length.holdsAlternative<Flex>());

    TrackBreadth percentage { 50_css_percentage };
    EXPECT_EQ(alternativeName(percentage), "percentage"_s);
    EXPECT_EQ(numericAlternativeName(percentage), "length-percentage"_s);

    TrackBreadth flex { Flex { 2.1 } };
    EXPECT_EQ(alternativeName(flex), "flex"_s);
    EXPECT_EQ(numericAlternativeName(flex), "flex"_s);
    EXPECT_FALSE(flex.holdsAlternative<LengthPercentage>());
    EXPECT_FALSE(flex.isFixed());
    EXPECT_FALSE(flex.isKnownZero());
    EXPECT_EQ(flex.get<Flex>().value, 2.1);
    EXPECT_TRUE(flex == TrackBreadth { Flex { 2.1 } });
    EXPECT_FALSE(flex == TrackBreadth { Flex { 1.0 } });
    EXPECT_FALSE(TrackBreadth { Flex { 10.0 } } == length);

    EXPECT_EQ(alternativeName(CSS::Keyword::MinContent { }), "min-content"_s);
    EXPECT_EQ(alternativeName(CSS::Keyword::Auto { }), "auto"_s);
    EXPECT_EQ(numericAlternativeName(CSS::Keyword::MaxContent { }), "keyword"_s);
}

TEST(WebCore, StylePrimitiveNumericOrKeywordLiterals)
{
    EXPECT_TRUE(TrackBreadth { 10_css_px }.isDimension());
    EXPECT_TRUE(TrackBreadth { 50_css_percentage }.isPercentage());
    EXPECT_EQ(TrackBreadth { 2_css_fr }.get<Flex>().value, 2.0);
}

TEST(WebCore, StylePrimitiveNumericOrKeywordLengthPercentageNotFirst)
{
    using Number = Style::Number<CSS::Nonnegative, float>;
    using Value = Style::PrimitiveNumericOrKeyword<Number, LengthPercentage, CSS::Keyword::Auto>;

    Value number { Number { 10.0f } };
    EXPECT_TRUE(number.holdsAlternative<Number>());
    EXPECT_FALSE(number.holdsAlternative<LengthPercentage>());
    EXPECT_FALSE(number == Value { 10_css_px });

    Value percentage { LengthPercentage { 50_css_percentage } };
    EXPECT_TRUE(percentage.holdsAlternative<LengthPercentage>());
    EXPECT_TRUE(percentage.isPercentage());
    EXPECT_TRUE(percentage == Value { 50_css_percentage });
    EXPECT_TRUE(percentage.get<LengthPercentage>() == LengthPercentage { 50_css_percentage });

    Value keyword { CSS::Keyword::Auto { } };
    EXPECT_TRUE(keyword.holdsAlternative<CSS::Keyword::Auto>());
    EXPECT_FALSE(keyword.holdsAlternative<LengthPercentage>());
}

TEST(WebCore, StylePrimitiveNumericOrKeywordWithoutLengthPercentage)
{
    using FlexOrAuto = Style::PrimitiveNumericOrKeyword<Flex, CSS::Keyword::Auto>;
    static_assert(std::same_as<FlexOrAuto::Numeric, Flex>);
    static_assert(!Style::LengthPercentageOrKeywordDerived<FlexOrAuto>);

    FlexOrAuto flex { 2_css_fr };
    EXPECT_TRUE(flex.isNumeric());
    EXPECT_TRUE(flex.isKnownPositive());
    EXPECT_EQ(flex.get<Flex>().value, 2.0);
    EXPECT_FALSE(FlexOrAuto { CSS::Keyword::Auto { } }.isNumeric());
}

TEST(WebCore, StylePrimitiveNumericOrKeywordFloatBesideDouble)
{
    TrackBreadth length { TrackBreadth::Dimension { 1.1f } };
    EXPECT_EQ(length.get<TrackBreadth::Dimension>().unresolvedValue(), 1.1f);
    EXPECT_TRUE(length.get<LengthPercentage>() == LengthPercentage { TrackBreadth::Dimension { 1.1f } });
    EXPECT_TRUE(length == TrackBreadth { LengthPercentage { TrackBreadth::Dimension { 1.1f } } });
    EXPECT_TRUE(length.isKnownPositive());
    EXPECT_FALSE(length.isKnownZero());

    EXPECT_TRUE(TrackBreadth { 0_css_px }.isKnownZero());
    EXPECT_TRUE(TrackBreadth { 0_css_fr }.isKnownZero());
    EXPECT_FALSE(TrackBreadth { CSS::Keyword::Auto { } }.isKnownZero());
    EXPECT_TRUE(TrackBreadth { CSS::Keyword::Auto { } }.isPossiblyZero());
}

template<typename T> concept HasQuirk = requires (const T& value) { value.hasQuirk(); };
static_assert(HasQuirk<Style::MarginEdge>);
static_assert(!HasQuirk<Style::LengthPercentage<>>);
static_assert(!HasQuirk<TrackBreadth>);
static_assert(!HasQuirk<Style::PrimitiveNumericOrKeyword<Style::LengthPercentage<>, CSS::Keyword::Auto>>);
static_assert(sizeof(Style::MarginEdge) == 8);

TEST(WebCore, StylePrimitiveNumericOrKeywordTracksQuirkyEm)
{
    using MarginEdge = Style::MarginEdge;

    MarginEdge quirky { MarginEdge::Dimension { 16.0f }, true };
    MarginEdge normal { MarginEdge::Dimension { 16.0f }, false };

    EXPECT_TRUE(quirky.hasQuirk());
    EXPECT_FALSE(normal.hasQuirk());
    EXPECT_FALSE(quirky == normal);
    EXPECT_TRUE(normal == MarginEdge { 16_css_px });
    EXPECT_TRUE(quirky.hasSameType(normal));

    EXPECT_TRUE(quirky.isDimension());
    EXPECT_FALSE(quirky.isPercentage());
    EXPECT_FALSE(quirky.isCalc());
    EXPECT_FALSE(quirky.isAuto());
    EXPECT_TRUE(quirky.isNumeric());
    EXPECT_TRUE(quirky.isKnownPositive());
    EXPECT_TRUE(quirky.get<MarginEdge::Dimension>() == MarginEdge::Dimension { 16.0f });
    EXPECT_TRUE(quirky.get<Style::LengthPercentage<>>() == Style::LengthPercentage<> { 16_css_px });

    auto name = quirky.switchOn(
        [](const MarginEdge::Dimension&) { return "dimension"_s; },
        [](const MarginEdge::Percentage&) { return "percentage"_s; },
        [](const MarginEdge::Calc&) { return "calc"_s; },
        [](const CSS::Keyword::Auto&) { return "auto"_s; }
    );
    EXPECT_EQ(name, "dimension"_s);

    auto copy = quirky;
    EXPECT_TRUE(copy.hasQuirk());
    EXPECT_TRUE(copy == quirky);

    EXPECT_FALSE(MarginEdge { CSS::Keyword::Auto { } }.hasQuirk());
    EXPECT_FALSE(MarginEdge { 50_css_percentage }.hasQuirk());
}

TEST(WebCore, StylePrimitiveNumericOrKeywordCopyAndMove)
{
    TrackBreadth value { 10_css_px };
    TrackBreadth flex { Flex { 2.1 } };

    auto copy = flex;
    EXPECT_TRUE(copy == flex);

    value = flex;
    EXPECT_EQ(value.get<Flex>().value, 2.1);

    value = TrackBreadth { CSS::Keyword::Auto { } };
    EXPECT_TRUE(value.holdsAlternative<CSS::Keyword::Auto>());
    EXPECT_TRUE(value == TrackBreadth { CSS::Keyword::Auto { } });

    value = WTF::move(copy);
    EXPECT_TRUE(value == flex);
}

template<typename V> static void testInteger(V low, V high)
{
    using Integer = Style::Integer<std::is_signed_v<V> ? CSS::All : CSS::Nonnegative, V>;
    using IntegerOrAuto = Style::PrimitiveNumericOrKeyword<Integer, CSS::Keyword::Auto>;
    static_assert(sizeof(IntegerOrAuto) == 8);
    static_assert(std::same_as<typename IntegerOrAuto::Integer, Integer>);

    for (V expected : { low, high }) {
        IntegerOrAuto value { Integer { expected } };
        EXPECT_TRUE(value.isNumeric());
        EXPECT_EQ(value.template get<Integer>().value, expected);
        EXPECT_TRUE(value == IntegerOrAuto { Integer { expected } });
        EXPECT_EQ(value.isKnownZero(), !expected);
        EXPECT_EQ(value.isKnownPositive(), expected > 0);
    }
    EXPECT_FALSE(IntegerOrAuto { Integer { low } } == IntegerOrAuto { Integer { high } });
    EXPECT_FALSE(IntegerOrAuto { CSS::Keyword::Auto { } } == IntegerOrAuto { Integer { V { 0 } } });
}

TEST(WebCore, StylePrimitiveNumericOrKeywordIntegers)
{
    testInteger<int>(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    testInteger<unsigned>(0, std::numeric_limits<unsigned>::max());
    testInteger<short>(std::numeric_limits<short>::min(), std::numeric_limits<short>::max());
    testInteger<unsigned short>(0, std::numeric_limits<unsigned short>::max());
}

TEST(WebCore, StylePrimitiveNumericOrKeywordIntegerBesideFloat)
{
    using Integer = Style::Integer<>;
    using Value = Style::PrimitiveNumericOrKeyword<LengthPercentage, Integer, CSS::Keyword::Auto>;
    static_assert(sizeof(Value) == 8);

    // The smallest positive integer that a float cannot hold.
    Value integer { Integer { 16777217 } };
    EXPECT_EQ(integer.get<Integer>().value, 16777217);
    EXPECT_FALSE(integer.holdsAlternative<LengthPercentage>());
    EXPECT_TRUE(Value { Integer { -1 } }.isKnownNegative());

    Value percentage { 50_css_percentage };
    EXPECT_TRUE(percentage.get<LengthPercentage>() == LengthPercentage { 50_css_percentage });
    EXPECT_FALSE(percentage == Value { Integer { 50 } });
}

template<template<CSS::Range, typename> typename T, typename V> static void testDimensionPercentage(V value)
{
    using Type = T<CSS::All, V>;
    using Dimension = typename Type::Dimension;
    using Percentage = typename Type::Percentage;
    static_assert(sizeof(Type) == (std::same_as<V, double> ? 16 : 8));

    Type dimension { Dimension { value } };
    EXPECT_TRUE(dimension.template holdsAlternative<Dimension>());
    EXPECT_EQ(dimension.template get<Dimension>().unresolvedValue(), value);
    EXPECT_FALSE(dimension.isKnownZero());

    Type percentage { Percentage { value } };
    EXPECT_TRUE(percentage.template holdsAlternative<Percentage>());
    EXPECT_EQ(percentage.template get<Percentage>().value, value);

    EXPECT_TRUE(dimension == Type { Dimension { value } });
    EXPECT_FALSE(dimension == percentage);
    EXPECT_TRUE(Type { Dimension { 0 } }.isKnownZero());
}

TEST(WebCore, StyleDimensionPercentageValueTypes)
{
    testDimensionPercentage<Style::AnglePercentage>(1.1f);
    testDimensionPercentage<Style::AnglePercentage>(1.1);
    testDimensionPercentage<Style::LengthPercentage>(1.1f);
    testDimensionPercentage<Style::LengthPercentage>(1.1);
}

TEST(WebCore, StylePrimitiveNumericOrKeywordAnglePercentage)
{
    using AnglePercentage = Style::AnglePercentage<>;
    using Value = Style::PrimitiveNumericOrKeyword<AnglePercentage, Flex, CSS::Keyword::Auto>;
    static_assert(std::same_as<Value::AnglePercentage, AnglePercentage>);
    static_assert(!Style::LengthPercentageOrKeywordDerived<Style::PrimitiveNumericOrKeyword<AnglePercentage, CSS::Keyword::Auto>>);

    Value angle { 90_css_deg };
    EXPECT_TRUE(angle.isDimension());
    EXPECT_TRUE(angle.holdsAlternative<AnglePercentage>());
    EXPECT_EQ(angle.get<Value::Dimension>().value, 90.0f);
    EXPECT_TRUE(angle.get<AnglePercentage>() == AnglePercentage { 90_css_deg });

    Value percentage { AnglePercentage { 50_css_percentage } };
    EXPECT_TRUE(percentage.isPercentage());
    EXPECT_TRUE(percentage == Value { 50_css_percentage });

    EXPECT_FALSE(Value { 2_css_fr }.isDimensionPercentage());
    EXPECT_FALSE(Value { CSS::Keyword::Auto { } }.isDimensionPercentage());
}

TEST(WebCore, StylePrimitiveNumericOrKeywordFunctions)
{
    using Size = Style::SizeOrKeyword<CSS::Keyword::Auto, CSS::Keyword::FitContent, CSS::Keyword::Stretch>;

    Size stretch { Size::StretchFunction { 10_css_px } };
    EXPECT_TRUE(stretch.holdsAlternative<Size::StretchFunction>());
    EXPECT_TRUE(stretch.holdsAlternative<Size::StretchDimension>());
    EXPECT_FALSE(stretch.holdsAlternative<Size::Dimension>());
    EXPECT_TRUE(stretch.behavesAs<Size::Dimension>());
    EXPECT_TRUE(stretch.behavesAs<Size::Numeric>());
    EXPECT_FALSE(stretch.behavesAs<CSS::Keyword::Stretch>());
    EXPECT_EQ(stretch.tryFixed()->unresolvedValue(), 10.0f);
    EXPECT_TRUE(stretch.get<Size::StretchFunction>().parameters == Size::Numeric { 10_css_px });

    Size fitContent { Size::FitContentFunction { 50_css_percentage } };
    EXPECT_TRUE(fitContent.holdsAlternative<Size::FitContentFunction>());
    EXPECT_TRUE(fitContent.holdsAlternative<Size::FitContentPercentage>());
    EXPECT_TRUE(fitContent.behavesAs<CSS::Keyword::FitContent>());
    EXPECT_FALSE(fitContent.holdsAlternative<CSS::Keyword::FitContent>());
    EXPECT_FALSE(fitContent.behavesAs<Size::Numeric>());
    EXPECT_FALSE(fitContent.isKnownPositive());
    EXPECT_TRUE(fitContent.get<Size::FitContentFunction>().parameters == Size::Numeric { 50_css_percentage });
}

} // namespace TestWebKitAPI
