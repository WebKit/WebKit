/*
 * Copyright (C) 2011-2021 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/Color.h>
#include <WebCore/ColorConversion.h>
#include <WebCore/ColorGamutMapping.h>
#include <WebCore/ColorMissingComponents.h>
#include <WebCore/ColorSerialization.h>
#include <WebCore/ColorSpace.h>
#include <WebCore/ColorTypes.h>
#include <WebCore/ColorUtilities.h>
#include <wtf/EnumTraits.h>
#include <wtf/Hasher.h>
#include <wtf/MathExtras.h>

using namespace WebCore;

namespace TestWebKitAPI {

TEST(Color, RGBToHSL_White)
{
    Color color = Color::white;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(0, hslaColor.saturation);
    EXPECT_FLOAT_EQ(100, hslaColor.lightness);
    
    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);
    
    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_Black)
{
    Color color = Color::black;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(0, hslaColor.saturation);
    EXPECT_FLOAT_EQ(0, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_Red)
{
    Color color = Color::red;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(100, hslaColor.saturation);
    EXPECT_FLOAT_EQ(50, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_Green)
{
    Color color = Color::green;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(120, hslaColor.hue);
    EXPECT_FLOAT_EQ(100, hslaColor.saturation);
    EXPECT_FLOAT_EQ(50, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_Blue)
{
    Color color = Color::blue;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(240, hslaColor.hue);
    EXPECT_FLOAT_EQ(100, hslaColor.saturation);
    EXPECT_FLOAT_EQ(50, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_DarkGray)
{
    Color color = Color::darkGray;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(0, hslaColor.saturation);
    EXPECT_FLOAT_EQ(50.196083, hslaColor.lightness);
    
    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_Gray)
{
    Color color = Color::gray;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(0, hslaColor.saturation);
    EXPECT_FLOAT_EQ(62.745102, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, RGBToHSL_LightGray)
{
    Color color = Color::lightGray;

    auto hslaColor = color.toColorTypeLossy<HSLA<float>>().resolved();

    EXPECT_FLOAT_EQ(0, hslaColor.hue);
    EXPECT_FLOAT_EQ(0, hslaColor.saturation);
    EXPECT_FLOAT_EQ(75.294121, hslaColor.lightness);

    EXPECT_FLOAT_EQ(color.lightness() * 100, hslaColor.lightness);

    auto roundTrippedColor = convertColor<SRGBA<uint8_t>>(hslaColor);
    EXPECT_EQ(color, roundTrippedColor);
}

TEST(Color, Validity)
{
    Color invalidColor;
    EXPECT_FALSE(invalidColor.isValid());

    Color otherInvalidColor = invalidColor;
    EXPECT_FALSE(otherInvalidColor.isValid());

    Color validColor = Color::red;
    EXPECT_TRUE(validColor.isValid());

    Color otherValidColor = validColor;
    EXPECT_TRUE(otherValidColor.isValid());

    validColor = SRGBA<uint8_t> { 1, 2, 3, 4 };
    EXPECT_TRUE(validColor.isValid());
    auto validColorComponents = validColor.toColorTypeLossy<SRGBA<uint8_t>>().resolved();
    EXPECT_EQ(validColorComponents.red, 1);
    EXPECT_EQ(validColorComponents.green, 2);
    EXPECT_EQ(validColorComponents.blue, 3);
    EXPECT_EQ(validColorComponents.alpha, 4);

    Color yetAnotherValidColor(WTF::move(validColor));
    EXPECT_TRUE(yetAnotherValidColor.isValid());
    auto yetAnotherValidColorComponents = yetAnotherValidColor.toColorTypeLossy<SRGBA<uint8_t>>().resolved();
    EXPECT_EQ(yetAnotherValidColorComponents.red, 1);
    EXPECT_EQ(yetAnotherValidColorComponents.green, 2);
    EXPECT_EQ(yetAnotherValidColorComponents.blue, 3);
    EXPECT_EQ(yetAnotherValidColorComponents.alpha, 4);

    otherValidColor = WTF::move(yetAnotherValidColor);
    EXPECT_TRUE(otherValidColor.isValid());
    auto otherValidColorComponents = otherValidColor.toColorTypeLossy<SRGBA<uint8_t>>().resolved();
    EXPECT_EQ(otherValidColorComponents.red, 1);
    EXPECT_EQ(otherValidColorComponents.green, 2);
    EXPECT_EQ(otherValidColorComponents.blue, 3);
    EXPECT_EQ(otherValidColorComponents.alpha, 4);
}

TEST(Color, Luminance)
{
    EXPECT_FLOAT_EQ(Color(Color::black).luminance(), 0);
    EXPECT_FLOAT_EQ(Color(Color::white).luminance(), 1);

    auto cComponents = SRGBA<uint8_t> { 85, 90, 160 }.resolved();
    EXPECT_FLOAT_EQ(Color(cComponents).luminance(), 0.11781455);

    EXPECT_EQ(cComponents.red, 85);
    EXPECT_EQ(cComponents.green, 90);
    EXPECT_EQ(cComponents.blue, 160);

    auto cLigtened = Color(cComponents).lightened().toColorTypeLossy<SRGBA<uint8_t>>().resolved();
    EXPECT_FLOAT_EQ(Color(cLigtened).luminance(), 0.291682);
    EXPECT_EQ(cLigtened.red, 130);
    EXPECT_EQ(cLigtened.green, 137);
    EXPECT_EQ(cLigtened.blue, 244);

    auto cDarkened = Color(cComponents).darkened().toColorTypeLossy<SRGBA<uint8_t>>().resolved();
    EXPECT_FLOAT_EQ(Color(cDarkened).luminance(), 0.027006242);
    EXPECT_EQ(cDarkened.red, 40);
    EXPECT_EQ(cDarkened.green, 43);
    EXPECT_EQ(cDarkened.blue, 76);
}

TEST(Color, Constructor)
{
    Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };

    auto [colorSpace, components] = c1.colorSpaceAndResolvedColorComponents();
    auto [r, g, b, alpha] = components;

    EXPECT_FLOAT_EQ(1.0, r);
    EXPECT_FLOAT_EQ(0.5, g);
    EXPECT_FLOAT_EQ(0.25, b);
    EXPECT_FLOAT_EQ(1.0, alpha);
    EXPECT_EQ(serializationForCSS(c1), "color(display-p3 1 0.5 0.25)"_s);
}

TEST(Color, CopyConstructor)
{
    Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
    Color c2(c1);

    auto [colorSpace, components] = c2.colorSpaceAndResolvedColorComponents();
    auto [r, g, b, alpha] = components;

    EXPECT_FLOAT_EQ(1.0, r);
    EXPECT_FLOAT_EQ(0.5, g);
    EXPECT_FLOAT_EQ(0.25, b);
    EXPECT_FLOAT_EQ(1.0, alpha);
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);
}

TEST(Color, Assignment)
{
    Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
    Color c2 = c1;

    auto [colorSpace, components] = c2.colorSpaceAndResolvedColorComponents();
    auto [r, g, b, alpha] = components;

    EXPECT_FLOAT_EQ(1.0, r);
    EXPECT_FLOAT_EQ(0.5, g);
    EXPECT_FLOAT_EQ(0.25, b);
    EXPECT_FLOAT_EQ(1.0, alpha);
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);
}

TEST(Color, Equality)
{
    {
        Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        Color c2 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        EXPECT_EQ(c1, c2);
    }

    {
        Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        Color c2 { SRGBA<float> { 1.0, 0.5, 0.25, 1.0 } };
        EXPECT_NE(c1, c2);
    }

    auto componentBytes = SRGBA<uint8_t> { 255, 128, 63, 127 };
    Color rgb1 { convertColor<SRGBA<float>>(componentBytes) };
    Color rgb2 { componentBytes };
    EXPECT_NE(rgb1, rgb2);
    EXPECT_NE(rgb2, rgb1);
}

TEST(Color, Hash)
{
    {
        Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        Color c2 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        EXPECT_EQ(computeHash(c1), computeHash(c2));
    }

    {
        Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
        Color c2 { SRGBA<float> { 1.0, 0.5, 0.25, 1.0 } };
        EXPECT_NE(computeHash(c1), computeHash(c2));
    }

    auto componentBytes = SRGBA<uint8_t> { 255, 128, 63, 127 };
    Color rgb1 { convertColor<SRGBA<float>>(componentBytes) };
    Color rgb2 { componentBytes };
    EXPECT_NE(computeHash(rgb1), computeHash(rgb2));
}

TEST(Color, MoveConstructor)
{
    Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
    Color c2(WTF::move(c1));

    // We should have moved the out of line color pointer into c2,
    // and set c1 to invalid so that it doesn't cause deletion.
    EXPECT_FALSE(c1.isValid());

    auto [colorSpace, components] = c2.colorSpaceAndResolvedColorComponents();
    EXPECT_EQ(colorSpace, ColorSpaceName::DisplayP3);

    auto [r, g, b, alpha] = components;

    EXPECT_FLOAT_EQ(1.0, r);
    EXPECT_FLOAT_EQ(0.5, g);
    EXPECT_FLOAT_EQ(0.25, b);
    EXPECT_FLOAT_EQ(1.0, alpha);
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);
}

namespace {
template<typename T>
void selfMove(T& a, T&& b)
{
    a = WTF::move(b);
}
}

TEST(Color, MoveAssignment)
{
    Color c1 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
    Color c2;
    c2 = WTF::move(c1);

    EXPECT_TRUE(c2.isValid());

    // We should have moved the out of line color pointer into c2,
    // and set c1 to invalid so that it doesn't cause deletion.
    EXPECT_FALSE(c1.isValid());

    auto [colorSpace, components] = c2.colorSpaceAndResolvedColorComponents();
    EXPECT_EQ(colorSpace, ColorSpaceName::DisplayP3);

    auto [r, g, b, alpha] = components;

    EXPECT_FLOAT_EQ(1.0, r);
    EXPECT_FLOAT_EQ(0.5, g);
    EXPECT_FLOAT_EQ(0.25, b);
    EXPECT_FLOAT_EQ(1.0, alpha);
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);

    // The API contract is that move invalidates. We should mark the source as invalid even if the
    // colors are the same. Tests a bug where the implementation would return early from move with
    // invalid condition.
    Color c3 { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
    EXPECT_EQ(c2, c3);
    c2 = WTF::move(c3);
    EXPECT_FALSE(c3.isValid()); // Moved-from source marked invalid.
    EXPECT_TRUE(c2.isValid());
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);

    // Moving into itself works.
    selfMove(c2, WTF::move(c2));
    EXPECT_TRUE(c2.isValid());
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);
    selfMove(c1, WTF::move(c1));
    EXPECT_FALSE(c1.isValid());
}

Color makeColor()
{
    return Color { DisplayP3<float> { 1.0, 0.5, 0.25, 1.0 } };
}

TEST(Color, ReturnValues)
{
    Color c2 = makeColor();
    EXPECT_EQ(serializationForCSS(c2), "color(display-p3 1 0.5 0.25)"_s);
}

TEST(Color, P3ConversionToSRGB)
{
    Color p3Color { DisplayP3<float> { 1.0, 0.5, 0.25, 0.75 } };
    auto sRGBAColor = p3Color.toColorTypeLossy<SRGBA<float>>().resolved();
    EXPECT_FLOAT_EQ(sRGBAColor.red, 1.0f);
    EXPECT_FLOAT_EQ(sRGBAColor.green, 0.46253288f);
    EXPECT_FLOAT_EQ(sRGBAColor.blue, 0.14912745f);
    EXPECT_FLOAT_EQ(sRGBAColor.alpha, 0.75f);
}

TEST(Color, P3ConversionToExtendedSRGB)
{
    Color p3Color { DisplayP3<float> { 1.0, 0.5, 0.25, 0.75 } };
    auto sRGBAColor = p3Color.toColorTypeLossy<ExtendedSRGBA<float>>().resolved();
    EXPECT_FLOAT_EQ(sRGBAColor.red, 1.0740442f);
    EXPECT_FLOAT_EQ(sRGBAColor.green, 0.46253282f);
    EXPECT_FLOAT_EQ(sRGBAColor.blue, 0.14912748f);
    EXPECT_FLOAT_EQ(sRGBAColor.alpha, 0.75f);
}

TEST(Color, LinearSRGBConversionToSRGB)
{
    Color linearSRGBAColor { LinearSRGBA<float> { 1.0, 0.5, 0.25, 0.75 } };
    auto sRGBAColor = linearSRGBAColor.toColorTypeLossy<SRGBA<float>>().resolved();
    EXPECT_FLOAT_EQ(sRGBAColor.red, 1.0f);
    EXPECT_FLOAT_EQ(sRGBAColor.green, 0.735356927f);
    EXPECT_FLOAT_EQ(sRGBAColor.blue, 0.537098706f);
    EXPECT_FLOAT_EQ(sRGBAColor.alpha, 0.75f);
}

TEST(Color, ColorWithAlphaMultipliedBy)
{
    Color color { SRGBA<float> { 0., 0., 1., 0.6 } };

    {
        Color colorWithAlphaMultipliedBy = color.colorWithAlphaMultipliedBy(1.);
        EXPECT_EQ(color, colorWithAlphaMultipliedBy);
    }

    {
        Color colorWithAlphaMultipliedBy = color.colorWithAlphaMultipliedBy(0.5);
        auto [colorSpace, components] = colorWithAlphaMultipliedBy.colorSpaceAndResolvedColorComponents();
        EXPECT_EQ(colorSpace, ColorSpaceName::SRGB);
        auto [r, g, b, a] = components;
        EXPECT_FLOAT_EQ(r, 0.);
        EXPECT_FLOAT_EQ(g, 0.);
        EXPECT_FLOAT_EQ(b, 1.);
        EXPECT_FLOAT_EQ(a, 0.3);
    }

    {
        Color colorWithAlphaMultipliedBy = color.colorWithAlphaMultipliedBy(0.);
        auto [colorSpace, components] = colorWithAlphaMultipliedBy.colorSpaceAndResolvedColorComponents();
        EXPECT_EQ(colorSpace, ColorSpaceName::SRGB);
        auto [r, g, b, a] = components;
        EXPECT_FLOAT_EQ(r, 0.);
        EXPECT_FLOAT_EQ(g, 0.);
        EXPECT_FLOAT_EQ(b, 1.);
        EXPECT_FLOAT_EQ(a, 0.);
    }
}

template<typename T> concept CanPremultiply = requires(const T& color) { premultiplied(color); };
template<typename T> concept CanPremultiplyFlooring = requires(const T& color) { premultipliedFlooring(color); };
template<typename T> concept CanUnpremultiply = requires(const T& color) { unpremultiplied(color); };
template<typename T> concept CanResolve = requires(const T& color) { color.resolved(); };
template<typename Output, typename Input> concept CanConvertColor = requires(const Input& color) { convertColor<Output>(color); };
template<typename Output, typename Input> concept CanConvertColorCarryingForwardMissing = requires(const Input& color) { convertColorCarryingForwardMissing<Output>(color); };
template<typename T> concept CanWrapInPremultiplied = requires { typename Premultiplied<T>; };

using ResolvedSRGBA = ResolvedColorType<SRGBA<float>>;
using UnresolvedSRGBA = UnresolvedColorType<SRGBA<float>>;

static_assert(std::same_as<ResolvedPremultiplied<SRGBA<float>>, Premultiplied<ResolvedColorType<SRGBA<float>>>>);
static_assert(std::same_as<UnresolvedPremultiplied<SRGBA<float>>, Premultiplied<UnresolvedColorType<SRGBA<float>>>>);

static_assert(CanWrapInPremultiplied<ResolvedSRGBA>);
static_assert(CanWrapInPremultiplied<UnresolvedSRGBA>);
static_assert(!CanWrapInPremultiplied<SRGBA<float>>);
static_assert(!CanWrapInPremultiplied<ResolvedPremultiplied<SRGBA<float>>>);

static_assert(std::same_as<decltype(premultiplied(std::declval<UnresolvedSRGBA>())), UnresolvedPremultiplied<SRGBA<float>>>);
static_assert(std::same_as<decltype(premultiplied(std::declval<ResolvedSRGBA>())), ResolvedPremultiplied<SRGBA<float>>>);

static_assert(CanResolve<ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanResolve<UnresolvedPremultiplied<SRGBA<float>>>);

static_assert(CanPremultiply<UnresolvedSRGBA>);
static_assert(CanPremultiply<ResolvedSRGBA>);
static_assert(CanPremultiply<ResolvedColorType<ExtendedSRGBA<float>>>);
static_assert(CanPremultiply<ResolvedColorType<HSLA<float>>>);
static_assert(CanPremultiply<ResolvedColorType<HWBA<float>>>);
static_assert(CanPremultiply<ResolvedColorType<LCHA<float>>>);
static_assert(CanPremultiply<ResolvedColorType<OKLCHA<float>>>);
static_assert(CanPremultiply<ResolvedColorType<Lab<float>>>);
static_assert(CanPremultiply<ResolvedColorType<OKLab<float>>>);
static_assert(CanPremultiply<ResolvedColorType<XYZA<float, WhitePoint::D65>>>);
static_assert(!CanPremultiply<SRGBA<float>>);
static_assert(!CanPremultiply<UnresolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanPremultiply<ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanPremultiply<ResolvedColorType<SRGBA<uint8_t>>>);

static_assert(CanPremultiplyFlooring<SRGBA<uint8_t>>);
static_assert(!CanPremultiplyFlooring<ResolvedPremultiplied<SRGBA<uint8_t>>>);

static_assert(std::same_as<decltype(unpremultiplied(std::declval<UnresolvedPremultiplied<SRGBA<float>>>())), UnresolvedSRGBA>);
static_assert(std::same_as<decltype(unpremultiplied(std::declval<ResolvedPremultiplied<SRGBA<float>>>())), ResolvedSRGBA>);
static_assert(std::same_as<decltype(unpremultiplied(std::declval<ResolvedPremultiplied<SRGBA<uint8_t>>>())), ResolvedColorType<SRGBA<uint8_t>>>);
static_assert(std::is_convertible_v<ResolvedColorType<SRGBA<uint8_t>>, std::optional<Color>>);

static_assert(CanUnpremultiply<UnresolvedPremultiplied<SRGBA<float>>>);
static_assert(CanUnpremultiply<ResolvedPremultiplied<SRGBA<float>>>);
static_assert(CanUnpremultiply<ResolvedPremultiplied<SRGBA<uint8_t>>>);
static_assert(!CanUnpremultiply<SRGBA<float>>);
static_assert(!CanUnpremultiply<SRGBA<uint8_t>>);

static_assert(CanConvertColor<LinearSRGBA<float>, SRGBA<float>>);
static_assert(!CanConvertColor<LinearSRGBA<float>, UnresolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanConvertColor<LinearSRGBA<float>, ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanConvertColor<ResolvedPremultiplied<LinearSRGBA<float>>, SRGBA<float>>);
static_assert(!CanConvertColor<ResolvedPremultiplied<LinearSRGBA<float>>, ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!CanConvertColorCarryingForwardMissing<LinearSRGBA<float>, ResolvedPremultiplied<SRGBA<float>>>);

static_assert(!std::is_convertible_v<SRGBA<float>, ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!std::is_convertible_v<ResolvedSRGBA, ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!std::is_convertible_v<ResolvedPremultiplied<SRGBA<float>>, SRGBA<float>>);
static_assert(!std::is_constructible_v<SRGBA<float>, ResolvedPremultiplied<SRGBA<float>>>);
static_assert(!std::is_constructible_v<Color, ResolvedPremultiplied<SRGBA<float>>>);

TEST(Color, PremultipliedFloat)
{
    auto [r, g, b, a] = premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.5f }.unresolved());
    EXPECT_FLOAT_EQ(r, 0.5f);
    EXPECT_FLOAT_EQ(g, 0.25f);
    EXPECT_FLOAT_EQ(b, 0.125f);
    EXPECT_FLOAT_EQ(a, 0.5f);
}

TEST(Color, PremultipliedExtended)
{
    auto [r, g, b, a] = premultiplied(ExtendedSRGBA<float> { 2.0f, -0.5f, 0.25f, 0.5f }.unresolved());
    EXPECT_FLOAT_EQ(r, 1.0f);
    EXPECT_FLOAT_EQ(g, -0.25f);
    EXPECT_FLOAT_EQ(b, 0.125f);
    EXPECT_FLOAT_EQ(a, 0.5f);
}

TEST(Color, PremultipliedRectangularNonRGB)
{
    auto [L, a, b, alpha] = premultiplied(OKLab<float> { 0.5f, 0.25f, -0.25f, 0.5f }.unresolved());
    EXPECT_FLOAT_EQ(L, 0.25f);
    EXPECT_FLOAT_EQ(a, 0.125f);
    EXPECT_FLOAT_EQ(b, -0.125f);
    EXPECT_FLOAT_EQ(alpha, 0.5f);
}

TEST(Color, PremultipliedLeavesHue)
{
    auto color = premultiplied(LCHA<float> { 50.0f, 40.0f, 120.0f, 0.5f }.unresolved());

    auto [lightness, chroma, hue, alpha] = color;
    EXPECT_FLOAT_EQ(lightness, 25.0f);
    EXPECT_FLOAT_EQ(chroma, 20.0f);
    EXPECT_FLOAT_EQ(hue, 120.0f);
    EXPECT_FLOAT_EQ(alpha, 0.5f);

    auto [unpremultipliedLightness, unpremultipliedChroma, unpremultipliedHue, unpremultipliedAlpha] = unpremultiplied(color);
    EXPECT_FLOAT_EQ(unpremultipliedLightness, 50.0f);
    EXPECT_FLOAT_EQ(unpremultipliedChroma, 40.0f);
    EXPECT_FLOAT_EQ(unpremultipliedHue, 120.0f);
    EXPECT_FLOAT_EQ(unpremultipliedAlpha, 0.5f);
}

TEST(Color, PremultipliedMissingComponent)
{
    auto [r, g, b, a] = premultiplied(SRGBA<float> { std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.25f, 0.5f }.unresolved());
    EXPECT_TRUE(std::isnan(r));
    EXPECT_FLOAT_EQ(g, 0.25f);
    EXPECT_FLOAT_EQ(b, 0.125f);
    EXPECT_FLOAT_EQ(a, 0.5f);
}

TEST(Color, PremultipliedMissingAlpha)
{
    auto [r, g, b, a] = premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, std::numeric_limits<float>::quiet_NaN() }.unresolved());
    EXPECT_FLOAT_EQ(r, 1.0f);
    EXPECT_FLOAT_EQ(g, 0.5f);
    EXPECT_FLOAT_EQ(b, 0.25f);
    EXPECT_TRUE(std::isnan(a));
}

TEST(Color, PremultipliedResolved)
{
    auto color = premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.5f }.resolved());

    auto [r, g, b, a] = color;
    EXPECT_FLOAT_EQ(r, 0.5f);
    EXPECT_FLOAT_EQ(g, 0.25f);
    EXPECT_FLOAT_EQ(b, 0.125f);
    EXPECT_FLOAT_EQ(a, 0.5f);

    auto [unpremultipliedR, unpremultipliedG, unpremultipliedB, unpremultipliedA] = unpremultiplied(color);
    EXPECT_FLOAT_EQ(unpremultipliedR, 1.0f);
    EXPECT_FLOAT_EQ(unpremultipliedG, 0.5f);
    EXPECT_FLOAT_EQ(unpremultipliedB, 0.25f);
    EXPECT_FLOAT_EQ(unpremultipliedA, 0.5f);
}

TEST(Color, PremultipliedResolvedMissingAlpha)
{
    auto [r, g, b, a] = premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, std::numeric_limits<float>::quiet_NaN() }.resolved());
    EXPECT_FLOAT_EQ(r, 0.0f);
    EXPECT_FLOAT_EQ(g, 0.0f);
    EXPECT_FLOAT_EQ(b, 0.0f);
    EXPECT_FLOAT_EQ(a, 0.0f);
}

TEST(Color, UnpremultipliedFloat)
{
    auto [r, g, b, a] = unpremultiplied(premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.5f }.unresolved())).resolved();
    EXPECT_FLOAT_EQ(r, 1.0f);
    EXPECT_FLOAT_EQ(g, 0.5f);
    EXPECT_FLOAT_EQ(b, 0.25f);
    EXPECT_FLOAT_EQ(a, 0.5f);
}

TEST(Color, UnpremultipliedFloatTransparent)
{
    auto [r, g, b, a] = unpremultiplied(premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.0f }.unresolved())).resolved();
    EXPECT_FLOAT_EQ(r, 0.0f);
    EXPECT_FLOAT_EQ(g, 0.0f);
    EXPECT_FLOAT_EQ(b, 0.0f);
    EXPECT_FLOAT_EQ(a, 0.0f);
}

TEST(Color, UnpremultipliedMissingComponent)
{
    auto [r, g, b, a] = unpremultiplied(Premultiplied { SRGBA<float> { std::numeric_limits<float>::quiet_NaN(), 0.25f, 0.125f, 0.5f }.unresolved() });
    EXPECT_TRUE(std::isnan(r));
    EXPECT_FLOAT_EQ(g, 0.5f);
    EXPECT_FLOAT_EQ(b, 0.25f);
    EXPECT_FLOAT_EQ(a, 0.5f);
}

TEST(Color, UnpremultipliedMissingAlpha)
{
    auto [r, g, b, a] = unpremultiplied(Premultiplied { SRGBA<float> { 0.5f, 0.25f, 0.125f, std::numeric_limits<float>::quiet_NaN() }.unresolved() });
    EXPECT_FLOAT_EQ(r, 0.5f);
    EXPECT_FLOAT_EQ(g, 0.25f);
    EXPECT_FLOAT_EQ(b, 0.125f);
    EXPECT_TRUE(std::isnan(a));
}

TEST(Color, PremultipliedFlooring)
{
    EXPECT_TRUE((premultipliedFlooring(SRGBA<uint8_t> { 255, 128, 64, 128 }) == Premultiplied { SRGBA<uint8_t> { 128, 64, 32, 128 }.resolved() }));
    EXPECT_TRUE((premultipliedFlooring(SRGBA<uint8_t> { 10, 20, 30, 255 }) == Premultiplied { SRGBA<uint8_t> { 10, 20, 30, 255 }.resolved() }));
    EXPECT_TRUE((premultipliedFlooring(SRGBA<uint8_t> { 10, 20, 30, 0 }) == Premultiplied { SRGBA<uint8_t> { 0, 0, 0, 0 }.resolved() }));
}

TEST(Color, ConvertComponentTypeOfPremultiplied)
{
    auto color = convertComponentType<uint8_t>(premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.0f, 0.5f }.resolved()));
    EXPECT_TRUE((color == Premultiplied { SRGBA<uint8_t> { 128, 64, 0, 128 }.resolved() }));
}

TEST(Color, ColorComponentsOfPremultiplied)
{
    EXPECT_TRUE((asColorComponents(premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.5f }.unresolved())) == Premultiplied { unresolvedColor(ColorComponents<float, 4> { 0.5f, 0.25f, 0.125f, 0.5f }) }));
    EXPECT_TRUE((asColorComponents(premultiplied(SRGBA<float> { 1.0f, 0.5f, 0.25f, 0.5f }.resolved())) == Premultiplied { resolvedColor(ColorComponents<float, 4> { 0.5f, 0.25f, 0.125f, 0.5f }) }));
}

using ResolvedComponents = ResolvedColorType<ColorComponents<float, 4>>;
using UnresolvedComponents = UnresolvedColorType<ColorComponents<float, 4>>;

static_assert(std::same_as<decltype(resolvedColor(std::declval<ColorComponents<float, 4>>())), ResolvedComponents>);
static_assert(std::same_as<decltype(unresolvedColor(std::declval<ColorComponents<float, 4>>())), UnresolvedComponents>);

static_assert(CanWrapInPremultiplied<ResolvedComponents>);
static_assert(CanWrapInPremultiplied<UnresolvedComponents>);
static_assert(!CanWrapInPremultiplied<ColorComponents<float, 4>>);

static_assert(CanResolve<ResolvedComponents>);
static_assert(!CanResolve<UnresolvedComponents>);
static_assert(CanResolve<ResolvedPremultiplied<ColorComponents<float, 4>>>);
static_assert(!CanResolve<UnresolvedPremultiplied<ColorComponents<float, 4>>>);

// Components don't say which one is a hue, so they can't be premultiplied, only tagged as premultiplied.
static_assert(!CanPremultiply<ResolvedComponents>);
static_assert(!CanPremultiply<UnresolvedComponents>);

static_assert(!std::is_convertible_v<ColorComponents<float, 4>, ResolvedComponents>);
static_assert(!std::is_convertible_v<ColorComponents<float, 4>, UnresolvedComponents>);
static_assert(!std::is_convertible_v<UnresolvedComponents, ResolvedComponents>);
static_assert(std::is_convertible_v<ResolvedComponents, ColorComponents<float, 4>>);
static_assert(!std::is_convertible_v<ResolvedComponents, ResolvedPremultiplied<ColorComponents<float, 4>>>);
static_assert(!std::is_convertible_v<ResolvedPremultiplied<ColorComponents<float, 4>>, ColorComponents<float, 4>>);

// The components of a color keep its tags.
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedSRGBA>())), ResolvedComponents>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<UnresolvedSRGBA>())), UnresolvedComponents>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedColorType<SRGBA<uint8_t>>>())), ResolvedColorType<ColorComponents<uint8_t, 4>>>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedColorType<LCHA<float>>>())), ResolvedComponents>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedPremultiplied<SRGBA<float>>>())), ResolvedPremultiplied<ColorComponents<float, 4>>>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<UnresolvedPremultiplied<SRGBA<float>>>())), UnresolvedPremultiplied<ColorComponents<float, 4>>>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedComponents>())), ResolvedComponents>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<UnresolvedComponents>())), UnresolvedComponents>);
static_assert(std::same_as<decltype(asColorComponents(std::declval<ResolvedPremultiplied<ColorComponents<float, 4>>>())), ResolvedPremultiplied<ColorComponents<float, 4>>>);

TEST(Color, ResolvedColorComponents)
{
    auto [c1, c2, c3, alpha] = resolvedColor(ColorComponents<float, 4> { std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.25f, std::numeric_limits<float>::quiet_NaN() });
    EXPECT_FLOAT_EQ(c1, 0.0f);
    EXPECT_FLOAT_EQ(c2, 0.5f);
    EXPECT_FLOAT_EQ(c3, 0.25f);
    EXPECT_FLOAT_EQ(alpha, 0.0f);
}

TEST(Color, UnresolvedColorComponents)
{
    auto color = unresolvedColor(ColorComponents<float, 4> { std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.25f, 1.0f });
    EXPECT_TRUE(color.anyComponentIsNone());

    auto [c1, c2, c3, alpha] = color;
    EXPECT_TRUE(std::isnan(c1));
    EXPECT_FLOAT_EQ(c2, 0.5f);
    EXPECT_FLOAT_EQ(c3, 0.25f);
    EXPECT_FLOAT_EQ(alpha, 1.0f);

    EXPECT_FALSE(unresolvedColor(ColorComponents<float, 4> { 1.0f, 0.5f, 0.25f, 1.0f }).anyComponentIsNone());
}

TEST(Color, PremultipliedColorComponents)
{
    auto color = Premultiplied { resolvedColor(ColorComponents<float, 4> { 0.5f, 0.25f, 0.125f, 0.5f }) };
    EXPECT_EQ(asColorComponents(color.resolved()), (ColorComponents<float, 4> { 0.5f, 0.25f, 0.125f, 0.5f }));

    auto [c1, c2, c3, alpha] = color;
    EXPECT_FLOAT_EQ(c1, 0.5f);
    EXPECT_FLOAT_EQ(c2, 0.25f);
    EXPECT_FLOAT_EQ(c3, 0.125f);
    EXPECT_FLOAT_EQ(alpha, 0.5f);
}

TEST(Color, ConvertComponentTypeOfPremultipliedColorComponents)
{
    auto bytes = convertComponentType<uint8_t>(Premultiplied { resolvedColor(ColorComponents<float, 4> { 0.5f, 0.25f, 0.0f, 0.5f }) });
    EXPECT_TRUE((bytes == Premultiplied { asColorComponents(SRGBA<uint8_t> { 128, 64, 0, 128 }.resolved()) }));

    auto floats = convertComponentType<float>(bytes);
    EXPECT_EQ(asColorComponents(floats.resolved()), (ColorComponents<float, 4> { 128 / 255.0f, 64 / 255.0f, 0.0f, 128 / 255.0f }));
}

TEST(Color, PackedColorFromPremultiplied)
{
    EXPECT_EQ(PackedColor::RGBA { premultipliedFlooring(SRGBA<uint8_t> { 255, 128, 64, 128 }) }.value, 0x80402080u);
    EXPECT_EQ(PackedColor::ARGB { premultipliedFlooring(SRGBA<uint8_t> { 255, 128, 64, 128 }) }.value, 0x80804020u);
}

TEST(Color, TransferFunctionsKeepTheSignOfExtendedComponents)
{
    auto expectRoundTrip = [&]<typename ColorType> {
        using TransferFunction = typename ColorType::TransferFunction;
        for (float component : { -0.01f, -0.09f, -0.5f, -1.5f, 0.5f, 1.5f })
            EXPECT_NEAR(TransferFunction::toGammaEncoded(TransferFunction::toLinear(component)), component, 0.0001f);
    };

    expectRoundTrip.template operator()<ExtendedA98RGB<float>>();
    expectRoundTrip.template operator()<ExtendedProPhotoRGB<float>>();
    expectRoundTrip.template operator()<ExtendedRec2020<float>>();
    expectRoundTrip.template operator()<ExtendedRec2100HLG<float>>();
    expectRoundTrip.template operator()<ExtendedRec2100PQ<float>>();
    expectRoundTrip.template operator()<ExtendedSRGBA<float>>();
}

TEST(Color, Rec2100TransferFunctions)
{
    using PQ = ExtendedRec2100PQ<float>::TransferFunction;
    using HLG = ExtendedRec2100HLG<float>::TransferFunction;

    EXPECT_NEAR(PQ::toGammaEncoded(1.0f), 0.5807f, 0.0001f);
    EXPECT_NEAR(PQ::toLinear(1.0f), 10000.0f / 203.0f, 0.001f);
    EXPECT_NEAR(PQ::toLinear(0.0f), 0.0f, 0.000001f);
    EXPECT_NEAR(HLG::toGammaEncoded(1.0f), 0.75f, 0.0001f);
    EXPECT_NEAR(HLG::toGammaEncoded(0.18f), 0.38f, 0.002f);
    EXPECT_NEAR(HLG::toLinear(0.0f), 0.0f, 0.000001f);

    using ClampedPQ = Rec2100PQTransferFunction<float, TransferFunctionMode::Clamped>;
    using ClampedHLG = Rec2100HLGTransferFunction<float, TransferFunctionMode::Clamped>;
    EXPECT_NEAR(ClampedPQ::toLinear(1.0f), 1.0f, 0.000001f);
    EXPECT_NEAR(ClampedPQ::toLinear(0.5f), PQ::toLinear(0.5f), 0.000001f);
    EXPECT_NEAR(ClampedPQ::toLinear(-0.5f), 0.0f, 0.000001f);
    EXPECT_NEAR(ClampedPQ::toGammaEncoded(1.0f), 0.5807f, 0.0001f);
    EXPECT_NEAR(ClampedHLG::toLinear(1.0f), 1.0f, 0.000001f);
    EXPECT_NEAR(ClampedHLG::toLinear(0.5f), HLG::toLinear(0.5f), 0.000001f);
    EXPECT_NEAR(ClampedHLG::toLinear(-0.5f), 0.0f, 0.000001f);
    EXPECT_NEAR(ClampedHLG::toGammaEncoded(1.0f), 0.75f, 0.0001f);

    // Bounded rec2100 types round-trip within the SDR range, and clip above it.
    EXPECT_NEAR(asColorComponents(convertColor<Rec2100PQ<float>>(Rec2100Linear<float> { 1.0f, 0.5f, 0.0f, 1.0f }).resolved())[0], 0.5807f, 0.0001f);
    EXPECT_NEAR(asColorComponents(convertColor<Rec2100Linear<float>>(Rec2100PQ<float> { 0.9f, 0.5f, 0.0f, 1.0f }).resolved())[0], 1.0f, 0.000001f);
}

TEST(Color, Rec2100Conversions)
{
    auto expectComponentsNear = [](ColorComponents<float, 4> components, ColorComponents<float, 4> expected) {
        for (size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(components[i], expected[i], 0.0001f);
    };

    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2100PQ<float>>(SRGBA<float> { 1.0f, 1.0f, 1.0f, 1.0f }).resolved()), { 0.5807f, 0.5807f, 0.5807f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2100HLG<float>>(SRGBA<float> { 1.0f, 1.0f, 1.0f, 1.0f }).resolved()), { 0.75f, 0.75f, 0.75f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2100Linear<float>>(SRGBA<float> { 1.0f, 1.0f, 1.0f, 1.0f }).resolved()), { 1.0f, 1.0f, 1.0f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<ExtendedSRGBA<float>>(ExtendedRec2100PQ<float> { 0.5807f, 0.5807f, 0.5807f, 1.0f }).resolved()), { 1.0f, 1.0f, 1.0f, 1.0f });

    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2100HLG<float>>(ExtendedRec2100PQ<float> { 0.5807f, 0.5807f, 0.5807f, 1.0f }).resolved()), { 0.75f, 0.75f, 0.75f, 1.0f });

    auto linearRec2020 = ExtendedLinearRec2020<float> { 0.25f, 0.5f, 0.75f, 1.0f };
    EXPECT_EQ(asColorComponents(convertColor<ExtendedRec2100Linear<float>>(linearRec2020).resolved()), asColorComponents(linearRec2020.resolved()));
    EXPECT_EQ(asColorComponents(convertColor<ExtendedLinearRec2020<float>>(convertColor<ExtendedRec2100Linear<float>>(linearRec2020)).resolved()), asColorComponents(linearRec2020.resolved()));

    auto rec2020 = ExtendedRec2020<float> { 0.25f, 0.5f, 0.75f, 1.0f };
    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2020<float>>(convertColor<ExtendedRec2100PQ<float>>(rec2020)).resolved()), asColorComponents(rec2020.resolved()));
    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2020<float>>(convertColor<ExtendedRec2100HLG<float>>(rec2020)).resolved()), asColorComponents(rec2020.resolved()));
}

TEST(Color, Rec2020TransferFunctionIsGamma24)
{
    for (float component : { 0.05f, 0.35f, 0.65f, 0.95f, 1.25f, -0.5f }) {
        EXPECT_NEAR(ExtendedRec2020<float>::TransferFunction::toLinear(component), std::copysign(std::pow(std::abs(component), 2.4f), component), 0.000001f);
        EXPECT_NEAR(ExtendedRec2020<float>::TransferFunction::toGammaEncoded(std::copysign(std::pow(std::abs(component), 2.4f), component)), component, 0.00001f);
    }

    // The BT.2020 inverse OETF would give 0.011111 here.
    EXPECT_NEAR(ExtendedRec2020<float>::TransferFunction::toLinear(0.05f), 0.000754f, 0.000001f);

    EXPECT_NEAR(Rec2020<float>::TransferFunction::toLinear(1.25f), 1.0f, 0.000001f);
    EXPECT_NEAR(Rec2020<float>::TransferFunction::toLinear(-0.5f), 0.0f, 0.000001f);
}

TEST(Color, Rec2020Conversions)
{
    auto expectComponentsNear = [](ColorComponents<float, 4> components, ColorComponents<float, 4> expected) {
        for (size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(components[i], expected[i], 0.00001f);
    };

    expectComponentsNear(asColorComponents(convertColor<Rec2020<float>>(SRGBA<float> { 0.0f, 128.0f / 255.0f, 0.0f, 1.0f }).resolved()), { 0.332322f, 0.509792f, 0.191779f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<ExtendedRec2020<float>>(DisplayP3<float> { 0.0f, 1.0f, 0.0f, 1.0f }).resolved()), { 0.509905f, 0.975315f, 0.185772f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<ExtendedSRGBA<float>>(Rec2020<float> { 0.25f, 0.5f, 0.75f, 1.0f }).resolved()), { -0.328686f, 0.491201f, 0.761852f, 1.0f });
    expectComponentsNear(asColorComponents(convertColor<Rec2020<float>>(SRGBA<float> { 0.25f, 0.5f, 0.75f, 1.0f }).resolved()), { 0.420493f, 0.518024f, 0.741381f, 1.0f });
}

template<typename ColorType> static void expectRayTraceGamutMappingNear(const ColorType& color, ColorComponents<float, 4> expected)
{
    auto components = asColorComponents(convertColor<typename ColorType::BoundedCounterpart, RayTraceGamutMapping>(color).resolved());
    for (size_t i = 0; i < 4; ++i)
        EXPECT_NEAR(components[i], expected[i], 0.001f);
}

TEST(Color, RayTraceGamutMapping)
{
    // Expected values are from a double precision implementation of https://drafts.csswg.org/css-color-4/#pseudo-raytrace.
    auto toSRGB = [](OKLCHA<float> color) {
        return convertColor<ExtendedSRGBA<float>>(color);
    };
    auto toDisplayP3 = [](OKLCHA<float> color) {
        return convertColor<ExtendedDisplayP3<float>>(color);
    };

    expectRayTraceGamutMappingNear(toSRGB({ 0.7f, 0.4f, 30.0f, 1.0f }), { 1.0f, 0.396242f, 0.318215f, 1.0f });
    expectRayTraceGamutMappingNear(toDisplayP3({ 0.7f, 0.4f, 30.0f, 1.0f }), { 1.0f, 0.349756f, 0.258413f, 1.0f });
    expectRayTraceGamutMappingNear(toSRGB({ 0.9f, 0.4f, 150.0f, 0.5f }), { 0.468604f, 1.0f, 0.609570f, 0.5f });
    expectRayTraceGamutMappingNear(toDisplayP3({ 0.9f, 0.4f, 150.0f, 0.5f }), { 0.571273f, 1.0f, 0.617722f, 0.5f });
    expectRayTraceGamutMappingNear(toSRGB({ 0.4f, 0.4f, 265.0f, 1.0f }), { 0.039097f, 0.0f, 0.845497f, 1.0f });
    expectRayTraceGamutMappingNear(toDisplayP3({ 0.4f, 0.4f, 265.0f, 1.0f }), { 0.031887f, 0.0f, 0.811420f, 1.0f });
    expectRayTraceGamutMappingNear(toSRGB({ 0.97f, 0.3f, 100.0f, 1.0f }), { 1.0f, 0.968566f, 0.769984f, 1.0f });
    expectRayTraceGamutMappingNear(toDisplayP3({ 0.97f, 0.3f, 100.0f, 1.0f }), { 1.0f, 0.970533f, 0.763001f, 1.0f });

    // Unlike clipping, which gives { 1, 0, 0 }, mapping keeps the lightness and hue of Display P3 red.
    auto displayP3RedInSRGB = convertColor<ExtendedSRGBA<float>>(DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f });
    expectRayTraceGamutMappingNear(displayP3RedInSRGB, { 1.0f, 0.203480f, 0.158772f, 1.0f });
    expectRayTraceGamutMappingNear(convertColor<ExtendedLinearSRGBA<float>>(displayP3RedInSRGB), { 1.0f, 0.034199f, 0.021681f, 1.0f });

    expectRayTraceGamutMappingNear(convertColor<ExtendedDisplayP3<float>>(Rec2020<float> { 0.0f, 1.0f, 0.0f, 1.0f }), { 0.0f, 0.959221f, 0.424729f, 1.0f });
}

TEST(Color, RayTraceGamutMappingLightness)
{
    // A color as light as white or lighter maps to white, and one as dark as black or darker maps to black.
    expectRayTraceGamutMappingNear(convertColor<ExtendedSRGBA<float>>(OKLCHA<float> { 1.0f, 0.4f, 60.0f, 0.5f }), { 1.0f, 1.0f, 1.0f, 0.5f });
    expectRayTraceGamutMappingNear(ExtendedLinearSRGBA<float> { 5.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
    expectRayTraceGamutMappingNear(ExtendedSRGBA<float> { -0.1f, -0.2f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
}

TEST(Color, RayTraceGamutMappingInGamut)
{
    auto expectUnchanged = [](auto color) {
        auto components = asColorComponents(color.resolved());
        auto mapped = asColorComponents(convertColor<typename decltype(color)::BoundedCounterpart, RayTraceGamutMapping>(color).resolved());
        for (size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(mapped[i], components[i], 0.00001f);
    };

    expectUnchanged(ExtendedSRGBA<float> { 0.25f, 0.5f, 0.75f, 1.0f });
    expectUnchanged(ExtendedSRGBA<float> { 1.0f, 0.0f, 0.0f, 1.0f });
    expectUnchanged(ExtendedSRGBA<float> { 1.0f, 1.0f, 1.0f, 1.0f });
    expectUnchanged(ExtendedSRGBA<float> { 0.0f, 0.0f, 0.0f, 0.5f });
    expectUnchanged(ExtendedLinearSRGBA<float> { 0.0f, 1.0f, 0.0f, 1.0f });
    expectUnchanged(convertColor<ExtendedDisplayP3<float>>(SRGBA<float> { 0.0f, 0.0f, 1.0f, 1.0f }));
    expectUnchanged(convertColor<ExtendedRec2020<float>>(DisplayP3<float> { 0.0f, 1.0f, 0.0f, 1.0f }));
    expectUnchanged(convertColor<ExtendedProPhotoRGB<float>>(Rec2020<float> { 0.0f, 1.0f, 0.0f, 1.0f }));
}

TEST(Color, RayTraceGamutMappingD50Destination)
{
    // ProPhoto RGB has a D50 white point, so its gamut is adapted to XYZ D65.
    auto unresolvedOrigin = OKLCHA<float> { 0.5f, 0.8f, 250.0f, 1.0f };
    auto origin = unresolvedOrigin.resolved();
    auto color = convertColor<ExtendedProPhotoRGB<float>>(unresolvedOrigin);
    auto [r, g, b, alpha] = color.resolved();
    EXPECT_LT(std::min({ r, g, b }), 0.0f);

    auto mapped = convertColor<OKLCHA<float>>(convertColor<ProPhotoRGB<float>, RayTraceGamutMapping>(color)).resolved();
    EXPECT_NEAR(mapped.lightness, origin.lightness, 0.001f);
    EXPECT_NEAR(mapped.hue, origin.hue, 0.1f);
    EXPECT_LT(mapped.chroma, origin.chroma);
}

TEST(Color, RGBGamut)
{
    static_assert(RGBGamut::of<ExtendedSRGBA<float>>().xyzD65ToLinearRGB == ExtendedLinearSRGBA<float>::xyzToLinear);
    static_assert(RGBGamut::of<ExtendedSRGBA<float>>().linearRGBToXYZD65 == ExtendedLinearSRGBA<float>::linearToXYZ);

    auto expectIdentity = [](const ColorMatrix<3, 3>& matrix) {
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column)
                EXPECT_NEAR(matrix.at(row, column), row == column ? 1.0f : 0.0f, 0.00001f);
        }
    };

    constexpr auto proPhotoRGB = RGBGamut::of<ExtendedProPhotoRGB<float>>();
    expectIdentity(proPhotoRGB.xyzD65ToLinearRGB * proPhotoRGB.linearRGBToXYZD65);

    // The adapted matrices agree with converting the primaries.
    for (size_t column = 0; column < 3; ++column) {
        ColorComponents<float, 3> primary;
        primary[column] = 1;
        auto [x, y, z, alpha] = convertColor<XYZA<float, WhitePoint::D65>>(ExtendedLinearProPhotoRGB<float> { primary[0], primary[1], primary[2], 1.0f }).resolved();
        auto expected = proPhotoRGB.linearRGBToXYZD65.transformedColorComponents(primary);
        EXPECT_NEAR(x, expected[0], 0.00001f);
        EXPECT_NEAR(y, expected[1], 0.00001f);
        EXPECT_NEAR(z, expected[2], 0.00001f);
    }
}

#if USE(CG)
TEST(Color, Rec2020ConversionsMatchCoreGraphics)
{
    auto expectComponentsNear = [](ColorComponents<float, 4> components, ColorComponents<float, 4> expected) {
        for (size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(components[i], expected[i], 0.0001f);
    };

#if ENABLE(DESTINATION_COLOR_SPACE_EXTENDED_REC_2020)
    for (auto green : { DisplayP3<float> { 0.0f, 1.0f, 0.0f, 1.0f }, DisplayP3<float> { 0.0f, 0.5f, 0.0f, 1.0f } })
        expectComponentsNear(platformConvertColorComponents(ColorSpaceName::DisplayP3, asColorComponents(green.resolved()), ColorSpace::ExtendedRec2020()), asColorComponents(convertColor<ExtendedRec2020<float>>(green).resolved()));
#endif

#if ENABLE(DESTINATION_COLOR_SPACE_EXTENDED_SRGB)
    for (auto rec2020 : { Rec2020<float> { 0.25f, 0.5f, 0.75f, 1.0f }, Rec2020<float> { 0.05f, 0.1f, 0.02f, 1.0f } })
        expectComponentsNear(platformConvertColorComponents(ColorSpaceName::Rec2020, asColorComponents(rec2020.resolved()), ColorSpace::ExtendedSRGB()), asColorComponents(convertColor<ExtendedSRGBA<float>>(rec2020).resolved()));
#endif
}
#endif

// Components in the range of each component of `ColorType`, some of them missing.
template<typename ColorType> static Vector<ColorComponents<float, 4>> sampleComponents()
{
    constexpr std::array fractions { 0.0f, 0.3f, 0.65f, 1.0f };
    auto component = [&](unsigned index, float fraction) {
        auto info = ColorType::Model::componentInfo[index];
        if (std::isinf(info.min) || std::isinf(info.max))
            return std::isinf(info.min) ? fraction * 2 - 0.6f : info.min + fraction * 1.3f;
        return info.min + fraction * (info.max - info.min);
    };

    Vector<ColorComponents<float, 4>> samples;
    for (unsigned i = 0; i < fractions.size(); ++i) {
        ColorComponents<float, 4> sample { component(0, fractions[i]), component(1, fractions[(i + 1) % 4]), component(2, fractions[(i + 2) % 4]), i % 2 ? 0.5f : 1.0f };
        samples.append(sample);
        for (unsigned missing = 0; missing < 4; ++missing) {
            auto withMissing = sample;
            withMissing[missing] = std::numeric_limits<float>::quiet_NaN();
            samples.append(withMissing);
        }
    }
    ColorComponents<float, 4> allNonAlphaMissing { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN(), 1.0f };
    samples.append(allNonAlphaMissing);
    return samples;
}

TEST(Color, ConvertColorComponentsIsIdenticalToConvertColor)
{
    WTF::EnumTraits<ColorSpaceName>::values::forEach([&](auto inputColorSpace) {
        callWithColorType<float>(inputColorSpace, [&]<typename Input> {
            for (auto& components : sampleComponents<Input>()) {
                auto input = makeFromComponents<Input>(components);
                WTF::EnumTraits<ColorSpaceName>::values::forEach([&](auto outputColorSpace) {
                    callWithColorType<float>(outputColorSpace, [&]<typename Output> {
                        SCOPED_TRACE(testing::Message() << "from " << static_cast<int>(inputColorSpace) << " to " << static_cast<int>(outputColorSpace) << ": " << components[0] << ' ' << components[1] << ' ' << components[2] << ' ' << components[3]);

                        auto direct = asColorComponents(convertColor<Output>(input).unresolved());
                        auto splitAtXYZ = asColorComponents(convertColorComponents<Output>(inputColorSpace, components).unresolved());
                        EXPECT_TRUE(direct == splitAtXYZ) << direct[0] << ' ' << direct[1] << ' ' << direct[2] << ' ' << direct[3] << " vs " << splitAtXYZ[0] << ' ' << splitAtXYZ[1] << ' ' << splitAtXYZ[2] << ' ' << splitAtXYZ[3];

                        auto directCarryingForwardMissing = asColorComponents(convertColorCarryingForwardMissing<Output>(input).unresolved());
                        auto splitAtXYZCarryingForwardMissing = asColorComponents(convertColorComponentsCarryingForwardMissing<Output>(inputColorSpace, components).unresolved());
                        EXPECT_TRUE(directCarryingForwardMissing == splitAtXYZCarryingForwardMissing) << directCarryingForwardMissing[0] << ' ' << directCarryingForwardMissing[1] << ' ' << directCarryingForwardMissing[2] << ' ' << directCarryingForwardMissing[3] << " vs " << splitAtXYZCarryingForwardMissing[0] << ' ' << splitAtXYZCarryingForwardMissing[1] << ' ' << splitAtXYZCarryingForwardMissing[2] << ' ' << splitAtXYZCarryingForwardMissing[3];
                    });
                });

                auto directBytes = convertColor<SRGBA<uint8_t>>(input);
                auto splitAtXYZBytes = convertColorComponents<SRGBA<uint8_t>>(inputColorSpace, components);
                EXPECT_EQ(directBytes, splitAtXYZBytes);
            }
        });
    });
}

TEST(Color, ConvertsWithoutXYZ)
{
    static_assert(ConvertsWithoutXYZ<HSLA<float>, SRGBA<float>>);
    static_assert(ConvertsWithoutXYZ<HWBA<float>, LinearSRGBA<float>>);
    static_assert(ConvertsWithoutXYZ<SRGBA<uint8_t>, ExtendedSRGBA<float>>);
    static_assert(ConvertsWithoutXYZ<LCHA<float>, Lab<float>>);
    static_assert(ConvertsWithoutXYZ<OKLCHA<float>, OKLab<float>>);
    static_assert(ConvertsWithoutXYZ<DisplayP3<float>, ExtendedLinearDisplayP3<float>>);
    static_assert(ConvertsWithoutXYZ<ExtendedRec2100PQ<float>, ExtendedRec2100HLG<float>>);
    static_assert(ConvertsWithoutXYZ<ExtendedRec2100PQ<float>, ExtendedRec2100Linear<float>>);
    static_assert(ConvertsWithoutXYZ<ExtendedRec2020<float>, ExtendedRec2100Linear<float>>);
    static_assert(!ConvertsWithoutXYZ<SRGBA<float>, DisplayP3<float>>);
    static_assert(!ConvertsWithoutXYZ<Lab<float>, XYZA<float, WhitePoint::D50>>);
    static_assert(!ConvertsWithoutXYZ<OKLab<float>, Lab<float>>);
    static_assert(!ConvertsWithoutXYZ<HSLA<float>, OKLCHA<float>>);

    static_assert(EquivalentRGBPrimaries<Rec2020Primaries, Rec2100Primaries>);
    static_assert(!EquivalentRGBPrimaries<SRGBPrimaries, DisplayP3Primaries>);

    static_assert(std::same_as<XYZForColorType<HSLA<float>>, XYZA<float, WhitePoint::D65>>);
    static_assert(std::same_as<XYZForColorType<LCHA<float>>, XYZA<float, WhitePoint::D50>>);
    static_assert(std::same_as<XYZForColorType<ProPhotoRGB<float>>, XYZA<float, WhitePoint::D50>>);
    static_assert(std::same_as<XYZForColorType<OKLCHA<float>>, XYZA<float, WhitePoint::D65>>);
}

TEST(Color, ConvertColorComponentsWithRayTraceGamutMapping)
{
    WTF::EnumTraits<ColorSpaceName>::values::forEach([&](auto inputColorSpace) {
        callWithColorType<float>(inputColorSpace, [&]<typename Input> {
            for (auto& components : sampleComponents<Input>()) {
                auto input = makeFromComponents<Input>(components);
                WTF::EnumTraits<ColorSpaceName>::values::forEach([&](auto outputColorSpace) {
                    callWithColorType<float>(outputColorSpace, [&]<typename Output> {
                        if constexpr (RGBBoundedColorType<Output>) {
                            SCOPED_TRACE(testing::Message() << "from " << static_cast<int>(inputColorSpace) << " to " << static_cast<int>(outputColorSpace) << ": " << components[0] << ' ' << components[1] << ' ' << components[2] << ' ' << components[3]);

                            auto direct = asColorComponents(convertColor<Output, RayTraceGamutMapping>(input).unresolved());
                            auto mapped = asColorComponents(convertColorComponents<Output, RayTraceGamutMapping>(inputColorSpace, components).unresolved());
                            EXPECT_TRUE(direct == mapped) << direct[0] << ' ' << direct[1] << ' ' << direct[2] << ' ' << direct[3] << " vs " << mapped[0] << ' ' << mapped[1] << ' ' << mapped[2] << ' ' << mapped[3];
                        }
                    });
                });

                auto directBytes = convertColor<SRGBA<uint8_t>, RayTraceGamutMapping>(input);
                auto mappedBytes = convertColorComponents<SRGBA<uint8_t>, RayTraceGamutMapping>(inputColorSpace, components);
                EXPECT_EQ(directBytes, mappedBytes);
            }
        });
    });
}

TEST(Color, ConvertColorComponentsGamutMapping)
{
    auto expectNear = [](const SRGBA<float>& color, ColorComponents<float, 4> expected) {
        auto components = asColorComponents(color.resolved());
        for (size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(components[i], expected[i], 0.001f);
    };

    // Display P3 red converts through XYZ, and clipping it gives { 1, 0, 0 }.
    ColorComponents<float, 4> displayP3Red { 1.0f, 0.0f, 0.0f, 1.0f };
    expectNear(convertColorComponents<SRGBA<float>>(ColorSpaceName::DisplayP3, displayP3Red), { 1.0f, 0.0f, 0.0f, 1.0f });
    expectNear(convertColorComponents<SRGBA<float>, ClipGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red), { 1.0f, 0.0f, 0.0f, 1.0f });
    expectNear(convertColorComponents<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red), { 1.0f, 0.203480f, 0.158772f, 1.0f });

    // Extended sRGB converts to sRGB without going through XYZ.
    ColorComponents<float, 4> extendedSRGB { 1.2f, 0.5f, 0.2f, 0.5f };
    expectNear(convertColorComponents<SRGBA<float>>(ColorSpaceName::ExtendedSRGB, extendedSRGB), { 1.0f, 0.5f, 0.2f, 0.5f });
    auto mapped = convertColorComponents<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::ExtendedSRGB, extendedSRGB);
    EXPECT_EQ(mapped, (convertColor<SRGBA<float>, RayTraceGamutMapping>(ExtendedSRGBA<float> { 1.2f, 0.5f, 0.2f, 0.5f })));
    auto origin = convertColor<OKLCHA<float>>(ExtendedSRGBA<float> { 1.2f, 0.5f, 0.2f, 0.5f }).resolved();
    auto mappedOKLCH = convertColor<OKLCHA<float>>(mapped).resolved();
    EXPECT_NEAR(mappedOKLCH.lightness, origin.lightness, 0.001f);
    EXPECT_NEAR(mappedOKLCH.hue, origin.hue, 0.1f);
    EXPECT_LT(mappedOKLCH.chroma, origin.chroma);

    // Mapping with ClipGamutMapping is the same as the clipping in conversions to bounded types.
    for (auto color : { ExtendedSRGBA<float> { 1.2f, 0.5f, 0.2f, 0.5f }, ExtendedSRGBA<float> { -0.1f, 0.5f, 1.1f, 1.0f }, convertColor<ExtendedSRGBA<float>>(DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f }) })
        expectNear(mapToGamut<SRGBA<float>, ClipGamutMapping>(convertColor<ExtendedLinearSRGBA<float>>(color)), asColorComponents(convertColor<SRGBA<float>>(color).resolved()));

    // Colors in gamut are the same either way.
    ColorComponents<float, 4> displayP3Gray { 0.5f, 0.5f, 0.5f, 1.0f };
    expectNear(convertColorComponents<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Gray), asColorComponents(convertColorComponents<SRGBA<float>>(ColorSpaceName::DisplayP3, displayP3Gray).resolved()));

    // Color::toColorTypeLossy() maps colors that are out of line, and inline sRGB colors are always in gamut.
    Color displayP3RedColor { DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f } };
    EXPECT_EQ((displayP3RedColor.toColorTypeLossy<SRGBA<float>, RayTraceGamutMapping>()), (convertColorComponents<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)));
    EXPECT_EQ((displayP3RedColor.toColorTypeLossy<SRGBA<uint8_t>, RayTraceGamutMapping>()), (convertColorComponents<SRGBA<uint8_t>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)));
    EXPECT_EQ(displayP3RedColor.toColorTypeLossy<SRGBA<uint8_t>>(), (SRGBA<uint8_t> { 255, 0, 0, 255 }));

    Color inlineColor { SRGBA<uint8_t> { 255, 128, 0, 255 } };
    EXPECT_EQ((inlineColor.toColorTypeLossy<DisplayP3<float>, RayTraceGamutMapping>()), inlineColor.toColorTypeLossy<DisplayP3<float>>());
}

TEST(Color, ConvertColorCarryingForwardMissingGamutMapping)
{
    constexpr auto none = std::numeric_limits<float>::quiet_NaN();

    // Display P3 red maps to { 1, 0.203480, 0.158772 }, and its missing green carries forward to the analogous sRGB green.
    auto expectMappedWithMissingGreen = [](const SRGBA<float>& color) {
        auto [r, g, b, alpha] = color.unresolved();
        EXPECT_NEAR(r, 1.0f, 0.001f);
        EXPECT_TRUE(std::isnan(g));
        EXPECT_NEAR(b, 0.158772f, 0.001f);
        EXPECT_EQ(alpha, 1.0f);
    };

    DisplayP3<float> displayP3RedMissingGreen { 1.0f, none, 0.0f, 1.0f };
    expectMappedWithMissingGreen(convertColorCarryingForwardMissing<SRGBA<float>, RayTraceGamutMapping>(displayP3RedMissingGreen));
    expectMappedWithMissingGreen(convertColorComponentsCarryingForwardMissing<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, { 1.0f, none, 0.0f, 1.0f }));
    expectMappedWithMissingGreen(Color { displayP3RedMissingGreen }.toColorTypeLossyCarryingForwardMissing<SRGBA<float>, RayTraceGamutMapping>());

    // Without missing components, carrying forward maps just like converting does.
    ColorComponents<float, 4> displayP3Red { 1.0f, 0.0f, 0.0f, 1.0f };
    EXPECT_EQ((convertColorComponentsCarryingForwardMissing<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)), (convertColorComponents<SRGBA<float>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)));
    EXPECT_EQ((convertColorComponentsCarryingForwardMissing<SRGBA<uint8_t>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)), (convertColorComponents<SRGBA<uint8_t>, RayTraceGamutMapping>(ColorSpaceName::DisplayP3, displayP3Red)));
    EXPECT_EQ((convertColorCarryingForwardMissing<SRGBA<float>, RayTraceGamutMapping>(DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f })), (convertColor<SRGBA<float>, RayTraceGamutMapping>(DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f })));

    // The default still clips.
    EXPECT_EQ((Color { DisplayP3<float> { 1.0f, 0.0f, 0.0f, 1.0f } }.toColorTypeLossyCarryingForwardMissing<SRGBA<uint8_t>>()), (SRGBA<uint8_t> { 255, 0, 0, 255 }));
}

} // namespace TestWebKitAPI
