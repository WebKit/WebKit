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
#include <WebCore/StylePrimitiveNumericTypes.h>
#include <WebCore/StyleSizeOrKeyword.h>

namespace TestWebKitAPI {

using namespace WebCore::CSS::Literals;
namespace CSS = WebCore::CSS;
namespace Style = WebCore::Style;

using LengthPercentage = Style::LengthPercentage<CSS::Nonnegative>;
using Flex = Style::Flex<CSS::Nonnegative, float>;

// <length-percentage [0,inf]> | <flex [0,inf]> | min-content | max-content | auto
using TrackBreadth = Style::PrimitiveNumericOrKeyword<LengthPercentage, Flex, CSS::Keyword::MinContent, CSS::Keyword::MaxContent, CSS::Keyword::Auto>;

static_assert(sizeof(TrackBreadth) == sizeof(LengthPercentage));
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

    TrackBreadth flex { Flex { 2.5f } };
    EXPECT_EQ(alternativeName(flex), "flex"_s);
    EXPECT_EQ(numericAlternativeName(flex), "flex"_s);
    EXPECT_FALSE(flex.holdsAlternative<LengthPercentage>());
    EXPECT_FALSE(flex.isFixed());
    EXPECT_FALSE(flex.isKnownZero());
    EXPECT_EQ(flex.get<Flex>().value, 2.5f);
    EXPECT_TRUE(flex == TrackBreadth { Flex { 2.5f } });
    EXPECT_FALSE(flex == TrackBreadth { Flex { 1.0f } });
    EXPECT_FALSE(TrackBreadth { Flex { 10.0f } } == length);

    EXPECT_EQ(alternativeName(CSS::Keyword::MinContent { }), "min-content"_s);
    EXPECT_EQ(alternativeName(CSS::Keyword::Auto { }), "auto"_s);
    EXPECT_EQ(numericAlternativeName(CSS::Keyword::MaxContent { }), "keyword"_s);
}

TEST(WebCore, StylePrimitiveNumericOrKeywordLiterals)
{
    EXPECT_TRUE(TrackBreadth { 10_css_px }.isDimension());
    EXPECT_TRUE(TrackBreadth { 50_css_percentage }.isPercentage());
    EXPECT_EQ(TrackBreadth { 2_css_fr }.get<Flex>().value, 2.0f);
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
    EXPECT_EQ(flex.get<Flex>().value, 2.0f);
    EXPECT_FALSE(FlexOrAuto { CSS::Keyword::Auto { } }.isNumeric());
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
