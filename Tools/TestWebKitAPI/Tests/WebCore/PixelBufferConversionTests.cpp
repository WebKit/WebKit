/*
 * Copyright (C) 2025 Sony Interactive Entertainment Inc.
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

#include <WebCore/IntSize.h>
#include <WebCore/PixelBufferConversion.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <wtf/Float16.h>
#include <wtf/StdLibExtras.h>

#if USE(CG)
#include <CoreGraphics/CoreGraphics.h>
#include <WebCore/ColorConversion.h>
#include <WebCore/ColorSpaceCG.h>
#include <WebCore/ColorSpaceName.h>
#include <WebCore/ColorTypes.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RetainPtr.h>
#include <wtf/text/TextStream.h>
#endif

namespace TestWebKitAPI {
using namespace WebCore;

TEST(PixelBufferConversionTests, convertImagePixels)
{
    // Orange with 75% alpha.
    const std::vector<uint8_t> orderedBytesUnpremultiplied = { 255, 127, 0, 191 };
    const std::vector<uint8_t> orderedBytesPremultiplied = { 191, 95, 0, 191 };
    const std::vector<uint8_t> reorderedBytesUnpremultiplied = { 0, 127, 255, 191 };
    const std::vector<uint8_t> reorderedBytesPremultiplied = { 0, 95, 191, 191 };
    const std::vector<uint8_t> orderedBytesOpaque = { 191, 95, 0 };
    const std::vector<uint8_t> reorderedBytesOpaque = { 0, 95, 191 };
    const std::vector<uint8_t> orderedBytesOpaqueAlpha = { 191, 95, 0, 255 };
    const std::vector<uint8_t> reorderedBytesOpaqueAlpha = { 0, 95, 191, 255 };

    auto convert = [&](PixelFormat sourceFormat, AlphaPremultiplication sourceAlphaPremultiplication, PixelFormat destinationFormat, AlphaPremultiplication destinationAlphaPremultiplication, bool removeAlpha = false) -> std::vector<uint8_t> {
        const PixelBufferFormat sourcePixelBufferFormat { sourceAlphaPremultiplication, sourceFormat, ColorSpace::SRGB() };
        const PixelBufferFormat destinationPixelBufferFormat { destinationAlphaPremultiplication, destinationFormat, ColorSpace::SRGB() };
        const std::vector<uint8_t> sourceBytes =
            pixelFormatIsOpaque(sourceFormat)
                ? orderedBytesPremultiplied
                : ((sourceAlphaPremultiplication == AlphaPremultiplication::Unpremultiplied)
                    ? orderedBytesUnpremultiplied
                    : orderedBytesPremultiplied);
        std::vector<uint8_t> destinationBytes(4);
        constexpr int bytesPerRow = 4;
        const ConstPixelBufferConversionView source { sourcePixelBufferFormat, bytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { destinationPixelBufferFormat, bytesPerRow, destinationBytes };
        const IntSize size { 1, 1 };

        convertImagePixels(source, destination, size);

        if (pixelFormatIsOpaque(destinationFormat))
            destinationBytes.pop_back();

        return destinationBytes;
    };

    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), orderedBytesUnpremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), orderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), orderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), orderedBytesUnpremultiplied);

    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesUnpremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), reorderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), reorderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesUnpremultiplied);

    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), orderedBytesUnpremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), orderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), orderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), orderedBytesUnpremultiplied);

    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesUnpremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), reorderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), reorderedBytesPremultiplied);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesUnpremultiplied);

    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaqueAlpha);

    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaqueAlpha);

    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied), orderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaque);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRX8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaque);

    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Premultiplied), orderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, AlphaPremultiplication::Unpremultiplied), orderedBytesOpaqueAlpha);

    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Premultiplied), reorderedBytesOpaqueAlpha);
    EXPECT_EQ(convert(PixelFormat::RGBX8, AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, AlphaPremultiplication::Unpremultiplied), reorderedBytesOpaqueAlpha);
}

TEST(PixelBufferConversionTests, convertImagePixels2)
{
    auto convert = [&](PixelFormat sourceFormat, PixelFormat destinationFormat, AlphaPremultiplication alphaFormat = AlphaPremultiplication::Unpremultiplied) -> std::vector<uint8_t> {
        const PixelBufferFormat sourcePixelBufferFormat { alphaFormat, sourceFormat, ColorSpace::SRGB() };
        const PixelBufferFormat destinationPixelBufferFormat { alphaFormat, destinationFormat, ColorSpace::SRGB() };
        const std::vector<uint8_t> sourceBytes = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
        std::vector<uint8_t> destinationBytes(8);
        constexpr int sourceBytesPerRow = 8;
        const ConstPixelBufferConversionView source { sourcePixelBufferFormat, sourceBytesPerRow, sourceBytes };
        constexpr int destinationBytesPerRow = 4;
        const PixelBufferConversionView destination { destinationPixelBufferFormat, destinationBytesPerRow, destinationBytes };
        const IntSize size { 1, 2 };

        convertImagePixels(source, destination, size);
        return destinationBytes;
    };

    EXPECT_EQ(convert(PixelFormat::RGBA8, PixelFormat::RGBA8), (std::vector<uint8_t> { 1, 2, 3, 4, 9, 10, 11, 12 }));
    EXPECT_EQ(convert(PixelFormat::RGBA8, PixelFormat::BGRA8), (std::vector<uint8_t> { 3, 2, 1, 4, 11, 10, 9, 12 }));
#if !USE(SKIA)
    EXPECT_EQ(convert(PixelFormat::BGRA8, PixelFormat::BGRX8, AlphaPremultiplication::Premultiplied), (std::vector<uint8_t> { 1, 2, 3, 4, 9, 10, 11, 12 }));
#endif
}

#if ENABLE(PIXEL_FORMAT_RGBA16F)

static std::vector<uint8_t> byteVectorFromFloat16s(const std::vector<Float16>& components)
{
    std::vector<uint8_t> bytes(components.size() * sizeof(Float16));
    memcpySpan(std::span { bytes }, asByteSpan(std::span { components }));
    return bytes;
}

static std::vector<Float16> float16sFromByteVector(const std::vector<uint8_t>& bytes)
{
    std::vector<Float16> components(bytes.size() / sizeof(Float16));
    memcpySpan(asMutableByteSpan(std::span { components }), std::span { bytes });
    return components;
}

static std::vector<Float16> convertFloat16s(AlphaPremultiplication sourceAlphaFormat, ColorSpace sourceColorSpace, AlphaPremultiplication destinationAlphaFormat, ColorSpace destinationColorSpace, const std::vector<Float16>& components)
{
    RELEASE_ASSERT(!(components.size() % 4));
    IntSize size(components.size() / 4, 1);
    auto sourceBytes = byteVectorFromFloat16s(components);
    unsigned bytesPerRow = sourceBytes.size();
    std::vector<uint8_t> destinationBytes(bytesPerRow);
    ConstPixelBufferConversionView source { PixelBufferFormat { .alphaFormat = sourceAlphaFormat, .pixelFormat = PixelFormat::RGBA16F, .colorSpace = sourceColorSpace }, bytesPerRow, sourceBytes };
    PixelBufferConversionView destination { PixelBufferFormat { .alphaFormat = destinationAlphaFormat, .pixelFormat = PixelFormat::RGBA16F, .colorSpace = destinationColorSpace }, bytesPerRow, destinationBytes };

    convertImagePixels(source, destination, size);

    return float16sFromByteVector(destinationBytes);
};

// Half-float comparison with a tolerance, since color space conversions are not bit-exact.
static void expectFloat16sNear(const std::vector<Float16>& actual, const std::vector<float>& expected, float tolerance = 1.f / 2048.f)
{
    ASSERT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_NEAR(static_cast<float>(actual[i]), expected[i], tolerance) << "component " << i;
}

TEST(PixelBufferConversionTests, convertImagePixelsFloat16Identical)
{
    std::vector<Float16> sourceFloat16s { 3.0, 0.5, 0.25, 1.0, 0.125, -0.25, 0.5, 1.0 };
    EXPECT_EQ(convertFloat16s(AlphaPremultiplication::Premultiplied, ColorSpace::SRGB(), AlphaPremultiplication::Premultiplied, ColorSpace::SRGB(), sourceFloat16s), sourceFloat16s);
}

TEST(PixelBufferConversionTests, convertImagePixelsFloat16AlphaOnly)
{
    // Alpha-only changes within RGBA16F use the vImage half-float premultiply entry points.
    auto convert = [](AlphaPremultiplication sourceAlphaFormat, AlphaPremultiplication destinationAlphaFormat, const std::vector<Float16>& components) {
        return convertFloat16s(sourceAlphaFormat, ColorSpace::SRGB(), destinationAlphaFormat, ColorSpace::SRGB(), components);
    };

    expectFloat16sNear(convert(AlphaPremultiplication::Unpremultiplied, AlphaPremultiplication::Premultiplied, { 1.0, 0.5, 0.25, 0.5 }), { 0.5, 0.25, 0.125, 0.5 });
    expectFloat16sNear(convert(AlphaPremultiplication::Premultiplied, AlphaPremultiplication::Unpremultiplied, { 0.5, 0.25, 0.125, 0.5 }), { 1.0, 0.5, 0.25, 0.5 });

    // A zero alpha must not divide by zero.
    expectFloat16sNear(convert(AlphaPremultiplication::Premultiplied, AlphaPremultiplication::Unpremultiplied, { 0.0, 0.0, 0.0, 0.0 }), { 0.0, 0.0, 0.0, 0.0 });
}

TEST(PixelBufferConversionTests, convertImagePixelsFloat16ColorSpaceConversion)
{
    // Orange rgb(255, 165, 0) ~ color(srgb 1 0.6471 0) -> color(display-p3 0.9497 0.6629 0.2330)
    std::vector<Float16> sourceFloat16s { 1.0, 0.6471, 0.0, 1.0 };
    expectFloat16sNear(convertFloat16s(AlphaPremultiplication::Premultiplied, ColorSpace::SRGB(), AlphaPremultiplication::Premultiplied, ColorSpace::ExtendedDisplayP3(), sourceFloat16s), { 0.9497, 0.6629, 0.2330, 1.0 });
}

TEST(PixelBufferConversionTests, convertImagePixelsFloat16ToAndFromByte)
{
    const auto colorSpace = ColorSpace::SRGB();
    constexpr int float16BytesPerRow = 4 * sizeof(Float16);
    constexpr int u8BytesPerRow = 4;

    // RGBA16F to BGRA8: components are scaled to [0, 255] and the channel order is swapped.
    {
        const auto sourceBytes = byteVectorFromFloat16s({ 1.0, 0.5, 0.0, 1.0 });
        std::vector<uint8_t> destinationBytes(4);
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, colorSpace }, float16BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, colorSpace }, u8BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        EXPECT_EQ(destinationBytes[0], 0);
        EXPECT_NEAR(destinationBytes[1], 128U, 1);
        EXPECT_EQ(destinationBytes[2], 255);
        EXPECT_EQ(destinationBytes[3], 255);
    }

    // BGRA8 to RGBA16F round-trips back to the same values.
    {
        const std::vector<uint8_t> sourceBytes { 0, 128, 255, 255 };
        std::vector<uint8_t> destinationBytes(4 * sizeof(Float16));
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, colorSpace }, u8BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, colorSpace }, float16BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        expectFloat16sNear(float16sFromByteVector(destinationBytes), { 1.0, 128.0 / 255.0, 0.0, 1.0 });
    }

    // RGBA16F to RGBX8: the components are scaled to [0, 255] and the alpha is dropped. The
    // contents are premultiplied, so dropping the alpha composites them against black.
    {
        const auto sourceBytes = byteVectorFromFloat16s({ 0.5, 0.25, 0.0, 0.5 });
        std::vector<uint8_t> destinationBytes(4);
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, colorSpace }, float16BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, colorSpace }, u8BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        EXPECT_NEAR(destinationBytes[0], 128U, 1);
        EXPECT_NEAR(destinationBytes[1], 64U, 1);
        EXPECT_EQ(destinationBytes[2], 0);
    }

    // RGBX8 to RGBA16F: the destination gets an opaque alpha, and the component the source has in
    // place of alpha is ignored rather than read as one.
    {
        const std::vector<uint8_t> sourceBytes { 255, 128, 0, 7 };
        std::vector<uint8_t> destinationBytes(4 * sizeof(Float16));
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBX8, colorSpace }, u8BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, colorSpace }, float16BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        expectFloat16sNear(float16sFromByteVector(destinationBytes), { 1.0, 128.0 / 255.0, 0.0, 1.0 });
    }
}

TEST(PixelBufferConversionTests, convertImagePixelsFloat16PaddedRows)
{
    const auto colorSpace = ColorSpace::SRGB();
    const auto sourceBytes = byteVectorFromFloat16s({
        1.0, 0.0, 0.0, 1.0, /* padding: */ 0.0, 0.0,
        0.0, 1.0, 0.0, 1.0, /* padding: */ 0.0, 0.0,
    });
    std::vector<uint8_t> destinationBytes(2 * 6);
    const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, colorSpace }, 6 * sizeof(Float16), sourceBytes };
    const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, colorSpace }, 6, destinationBytes };

    convertImagePixels(source, destination, { 1, 2 });

    // Row 0 is red, row 1 is green, each at the start of its (padded) row.
    EXPECT_EQ(destinationBytes[0], 255);
    EXPECT_EQ(destinationBytes[1], 0);
    EXPECT_EQ(destinationBytes[2], 0);
    EXPECT_EQ(destinationBytes[3], 255);
    EXPECT_EQ(destinationBytes[6], 0);
    EXPECT_EQ(destinationBytes[7], 255);
    EXPECT_EQ(destinationBytes[8], 0);
    EXPECT_EQ(destinationBytes[9], 255);
}

#endif // ENABLE(PIXEL_FORMAT_RGBA16F)

#if ENABLE(PIXEL_FORMAT_RGBA16)

static std::vector<uint8_t> byteVectorFromUint16s(const std::vector<uint16_t>& components)
{
    std::vector<uint8_t> bytes(components.size() * sizeof(uint16_t));
    memcpySpan(std::span { bytes }, asByteSpan(std::span { components }));
    return bytes;
}

static std::vector<uint16_t> uint16sFromByteVector(const std::vector<uint8_t>& bytes)
{
    std::vector<uint16_t> components(bytes.size() / sizeof(uint16_t));
    memcpySpan(asMutableByteSpan(std::span { components }), std::span { bytes });
    return components;
}

static std::vector<uint16_t> convertUint16s(AlphaPremultiplication sourceAlphaFormat, ColorSpace sourceColorSpace, AlphaPremultiplication destinationAlphaFormat, ColorSpace destinationColorSpace, const std::vector<uint16_t>& components)
{
    RELEASE_ASSERT(!(components.size() % 4));
    IntSize size(components.size() / 4, 1);
    auto sourceBytes = byteVectorFromUint16s(components);
    unsigned bytesPerRow = sourceBytes.size();
    std::vector<uint8_t> destinationBytes(bytesPerRow);
    ConstPixelBufferConversionView source { PixelBufferFormat { .alphaFormat = sourceAlphaFormat, .pixelFormat = PixelFormat::RGBA16, .colorSpace = sourceColorSpace }, bytesPerRow, sourceBytes };
    PixelBufferConversionView destination { PixelBufferFormat { .alphaFormat = destinationAlphaFormat, .pixelFormat = PixelFormat::RGBA16, .colorSpace = destinationColorSpace }, bytesPerRow, destinationBytes };

    convertImagePixels(source, destination, size);

    return uint16sFromByteVector(destinationBytes);
}

// 16-bit unorm comparison with a tolerance, since premultiplication rounds.
static void expectUint16sNear(const std::vector<uint16_t>& actual, const std::vector<uint16_t>& expected, unsigned tolerance = 2)
{
    ASSERT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_NEAR(actual[i], expected[i], tolerance) << "component " << i;
}

TEST(PixelBufferConversionTests, convertImagePixelsRGBA16Identical)
{
    std::vector<uint16_t> source { 65535, 32768, 16384, 65535, 0, 1000, 65535, 65535 };
    EXPECT_EQ(convertUint16s(AlphaPremultiplication::Premultiplied, ColorSpace::SRGB(), AlphaPremultiplication::Premultiplied, ColorSpace::SRGB(), source), source);
}

TEST(PixelBufferConversionTests, convertImagePixelsRGBA16DataUnderZeroAlpha)
{
    // The color channels of a fully transparent texel can hold data rather than color, which is what
    // this format exists to carry, so an unpremultiplied to unpremultiplied copy must not touch them.
    std::vector<uint16_t> source { 65535, 5632, 0, 0, 51200, 25600, 12800, 0 };
    EXPECT_EQ(convertUint16s(AlphaPremultiplication::Unpremultiplied, ColorSpace::SRGB(), AlphaPremultiplication::Unpremultiplied, ColorSpace::SRGB(), source), source);
}

TEST(PixelBufferConversionTests, convertImagePixelsRGBA16AlphaOnly)
{
    // Alpha-only changes within RGBA16 use the vImage 16-bit unorm premultiply entry points.
    auto convert = [](AlphaPremultiplication sourceAlphaFormat, AlphaPremultiplication destinationAlphaFormat, const std::vector<uint16_t>& components) {
        return convertUint16s(sourceAlphaFormat, ColorSpace::SRGB(), destinationAlphaFormat, ColorSpace::SRGB(), components);
    };

    expectUint16sNear(convert(AlphaPremultiplication::Unpremultiplied, AlphaPremultiplication::Premultiplied, { 65535, 32768, 16384, 32768 }), { 32768, 16384, 8192, 32768 });
    expectUint16sNear(convert(AlphaPremultiplication::Premultiplied, AlphaPremultiplication::Unpremultiplied, { 32768, 16384, 8192, 32768 }), { 65535, 32768, 16384, 32768 });

    // Opaque needs no scaling, so it is exact in both directions.
    std::vector<uint16_t> opaque { 65535, 32768, 16384, 65535 };
    EXPECT_EQ(convert(AlphaPremultiplication::Unpremultiplied, AlphaPremultiplication::Premultiplied, opaque), opaque);
    EXPECT_EQ(convert(AlphaPremultiplication::Premultiplied, AlphaPremultiplication::Unpremultiplied, opaque), opaque);

    // A zero alpha must not divide by zero.
    expectUint16sNear(convert(AlphaPremultiplication::Premultiplied, AlphaPremultiplication::Unpremultiplied, { 0, 0, 0, 0 }), { 0, 0, 0, 0 });
}

TEST(PixelBufferConversionTests, convertImagePixelsRGBA16ToAndFromByte)
{
    const auto colorSpace = ColorSpace::SRGB();
    constexpr int uint16BytesPerRow = 4 * sizeof(uint16_t);
    constexpr int u8BytesPerRow = 4;

    // RGBA16 to BGRA8: components narrow to [0, 255] and the channel order is swapped.
    {
        const auto sourceBytes = byteVectorFromUint16s({ 65535, 32768, 0, 65535 });
        std::vector<uint8_t> destinationBytes(u8BytesPerRow);
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16, colorSpace }, uint16BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, colorSpace }, u8BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        EXPECT_EQ(destinationBytes[0], 0);
        EXPECT_NEAR(destinationBytes[1], 128, 1);
        EXPECT_EQ(destinationBytes[2], 255);
        EXPECT_EQ(destinationBytes[3], 255);
    }

    // BGRA8 to RGBA16: components widen and the channel order is swapped back.
    {
        const std::vector<uint8_t> sourceBytes { 0, 128, 255, 255 };
        std::vector<uint8_t> destinationBytes(uint16BytesPerRow);
        const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, colorSpace }, u8BytesPerRow, sourceBytes };
        const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16, colorSpace }, uint16BytesPerRow, destinationBytes };

        convertImagePixels(source, destination, { 1, 1 });

        expectUint16sNear(uint16sFromByteVector(destinationBytes), { 65535, 32896, 0, 65535 }, 257);
    }
}

TEST(PixelBufferConversionTests, convertImagePixelsRGBA16PaddedRows)
{
    const auto colorSpace = ColorSpace::SRGB();
    const auto sourceBytes = byteVectorFromUint16s({
        65535, 0, 0, 65535, /* padding: */ 0, 0,
        0, 65535, 0, 65535, /* padding: */ 0, 0,
    });
    std::vector<uint8_t> destinationBytes(2 * 6);
    const ConstPixelBufferConversionView source { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16, colorSpace }, 6 * sizeof(uint16_t), sourceBytes };
    const PixelBufferConversionView destination { { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA8, colorSpace }, 6, destinationBytes };

    convertImagePixels(source, destination, { 1, 2 });

    // Row 0 is red, row 1 is green, each at the start of its (padded) row.
    EXPECT_EQ(destinationBytes[0], 255);
    EXPECT_EQ(destinationBytes[1], 0);
    EXPECT_EQ(destinationBytes[2], 0);
    EXPECT_EQ(destinationBytes[3], 255);
    EXPECT_EQ(destinationBytes[6], 0);
    EXPECT_EQ(destinationBytes[7], 255);
    EXPECT_EQ(destinationBytes[8], 0);
    EXPECT_EQ(destinationBytes[9], 255);
}

#endif // ENABLE(PIXEL_FORMAT_RGBA16)

#if USE(CG)

template<typename DestinationComponent, typename SourceComponent>
static std::vector<DestinationComponent> convertPixels(const PixelBufferFormat& sourceFormat, const PixelBufferFormat& destinationFormat, const std::vector<SourceComponent>& sourceComponents)
{
    RELEASE_ASSERT(!(sourceComponents.size() % 4));
    IntSize size(sourceComponents.size() / 4, 1);
    std::vector<DestinationComponent> destinationComponents(sourceComponents.size());
    ConstPixelBufferConversionView source { sourceFormat, static_cast<unsigned>(sourceComponents.size() * sizeof(SourceComponent)), asByteSpan(std::span { sourceComponents }) };
    PixelBufferConversionView destination { destinationFormat, static_cast<unsigned>(destinationComponents.size() * sizeof(DestinationComponent)), asMutableByteSpan(std::span { destinationComponents }) };

    convertImagePixels(source, destination, size);

    return destinationComponents;
}

static void expectBytesNear(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected, int tolerance = 1)
{
    ASSERT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_NEAR(actual[i], expected[i], tolerance) << "component " << i;
}

TEST(PixelBufferConversionTests, convertImagePixelsITUR2100ColorSpaceConversion)
{
    ColorSpace pq { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceITUR_2100_PQ)) };
    ColorSpace hlg { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceITUR_2100_HLG)) };
    auto convert = [](const ColorSpace& sourceColorSpace, const ColorSpace& destinationColorSpace, const std::vector<uint8_t>& components) {
        return convertPixels<uint8_t>(
            { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, sourceColorSpace },
            { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, destinationColorSpace },
            components);
    };

    // SDR white is HDR reference white, 203 nits (ITU-R BT.2408): 0.58 in PQ and 0.75 in HLG.
    expectBytesNear(convert(ColorSpace::SRGB(), pq, { 255, 255, 255, 255 }), { 148, 148, 148, 255 });
    expectBytesNear(convert(ColorSpace::SRGB(), hlg, { 255, 255, 255, 255 }), { 191, 191, 191, 255 });

    // PQ is display-referred, so converting to it and back gives the original color back, within rounding.
    std::vector<uint8_t> color { 128, 64, 32, 255 };
    expectBytesNear(convert(pq, ColorSpace::SRGB(), convert(ColorSpace::SRGB(), pq, color)), color);
}

#if ENABLE(PIXEL_FORMAT_RGBA16F)

// vImageConvert_AnyToAny() turns every pixel of a float16 buffer into one gray when it converts it to an 8-bit
// buffer and the color conversion involves PQ, so such conversions go through a float16 buffer. Their result
// is that of the float16 conversion, rounded to 8 bits.
TEST(PixelBufferConversionTests, convertImagePixelsFloat16ToByteWithITUR2100PQ)
{
    ColorSpace pq { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceITUR_2100_PQ)) };
    ColorSpace hlg { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceITUR_2100_HLG)) };

    struct Conversion {
        ColorSpace source;
        ColorSpace destination;
    };
    const std::vector<Conversion> conversions {
        { pq, ColorSpace::SRGB() },
        { pq, ColorSpace::DisplayP3() },
        { pq, ColorSpace::LinearSRGB() },
        { pq, hlg },
        { hlg, pq },
        { ColorSpace::SRGB(), pq },
        { ColorSpace::DisplayP3(), pq },
    };
    const std::vector<std::vector<float>> colors {
        { 0.49f, 0.40f, 0.30f, 1.f },
        { 0.58f, 0.58f, 0.58f, 1.f },
        { 0.20f, 0.10f, 0.05f, 1.f },
        { 0.50f, 0.25f, 0.75f, 0.5f },
    };

    for (const auto& [source, destination] : conversions) {
        for (const auto& color : colors) {
            std::vector<Float16> components;
            for (float component : color)
                components.push_back(static_cast<Float16>(component));

            auto bytes = convertPixels<uint8_t>(
                { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA16F, source },
                { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, destination },
                components);

            auto floats = convertFloat16s(AlphaPremultiplication::Unpremultiplied, source, AlphaPremultiplication::Unpremultiplied, destination, components);
            std::vector<uint8_t> expected;
            for (auto component : floats)
                expected.push_back(static_cast<uint8_t>(std::lround(std::clamp(static_cast<float>(component), 0.f, 1.f) * 255.f)));

            expectBytesNear(bytes, expected, 1);
            EXPECT_FALSE(bytes[0] == bytes[1] && bytes[1] == bytes[2] && color[0] != color[1]) << "the color was reduced to gray";
        }
    }
}

#endif // ENABLE(PIXEL_FORMAT_RGBA16F)


// Conversions are compared with ColorConversion.h, over color spaces that have a CoreGraphics color space and
// a color type in ColorConversion.h.
struct ComparedColorSpace {
    // Linear Rec. 2020 and extended linear Rec. 2020 have color types, LinearRec2020 and ExtendedLinearRec2020, but no
    // ColorSpaceName.
    std::optional<ColorSpaceName> name;
    ColorSpace colorSpace;

    bool isExtended() const { return colorSpace.usesExtendedRange(); }
    bool isRec2020() const { return name == ColorSpaceName::Rec2020; }

    // A98 RGB and ProPhoto RGB have transfer functions that are steep near 0, so small differences in the
    // computation show up as larger differences in components that are close to 0.
    bool isA98RGB() const { return name == ColorSpaceName::A98RGB || name == ColorSpaceName::ExtendedA98RGB; }
    bool isA98RGBOrProPhotoRGB() const
    {
        return isA98RGB() || name == ColorSpaceName::ProPhotoRGB || name == ColorSpaceName::ExtendedProPhotoRGB;
    }

    std::string label() const
    {
        if (!name)
            return isExtended() ? "Extended Linear Rec2020" : "Linear Rec2020";
        TextStream ts;
        ts << *name;
        return makeUTF8CString(ts.release()).toStdString();
    }
};

static const std::vector<ComparedColorSpace>& comparedColorSpaces()
{
    static NeverDestroyed colorSpaces = [] {
        std::vector<ComparedColorSpace> colorSpaces;
        for (auto name : {
            ColorSpaceName::SRGB, ColorSpaceName::LinearSRGB, ColorSpaceName::ExtendedSRGB, ColorSpaceName::ExtendedLinearSRGB,
            ColorSpaceName::DisplayP3, ColorSpaceName::LinearDisplayP3, ColorSpaceName::ExtendedDisplayP3, ColorSpaceName::ExtendedLinearDisplayP3,
            ColorSpaceName::Rec2020, ColorSpaceName::ExtendedRec2020, ColorSpaceName::A98RGB, ColorSpaceName::ExtendedA98RGB,
            ColorSpaceName::ProPhotoRGB, ColorSpaceName::ExtendedProPhotoRGB,
        })
            colorSpaces.push_back({ name, ColorSpace { RetainPtr { cachedNullableCGColorSpaceSingleton(name) } } });
        colorSpaces.push_back({ std::nullopt, ColorSpace { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceLinearITUR_2020)) } });
        colorSpaces.push_back({ std::nullopt, ColorSpace { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearITUR_2020)) } });
        return colorSpaces;
    }();
    return colorSpaces.get();
}

// Calls the functor with the color type of a compared color space.
template<typename Functor>
static auto callWithComparedColorType(const ComparedColorSpace& colorSpace, Functor&& functor)
{
    if (colorSpace.name)
        return callWithColorType<float>(*colorSpace.name, functor);
    if (colorSpace.isExtended())
        return functor.template operator()<ExtendedLinearRec2020<float>>();
    return functor.template operator()<LinearRec2020<float>>();
}

static ColorComponents<float, 4> convertWithColorConversion(const ComparedColorSpace& input, const ColorComponents<float, 4>& components, const ComparedColorSpace& output)
{
    return callWithComparedColorType(output, [&]<typename OutputColorType> {
        if (input.name)
            return asColorComponents(convertColorComponents<OutputColorType>(*input.name, components).resolved());
        return callWithComparedColorType(input, [&]<typename InputColorType> {
            return asColorComponents(convertColor<OutputColorType>(makeFromComponents<InputColorType>(components)).resolved());
        });
    });
}

// What differs between comparing 8-bit and float16 conversions.
template<typename Component> struct ColorConversionComparison;

template<> struct ColorConversionComparison<uint8_t> {
    // Unpremultiplied RGBA8, like ImageData, and premultiplied BGRA8, like a canvas backing store.
    // All colors are opaque, so only the component order differs.
    static constexpr std::array sourceFormats { std::pair { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8 }, std::pair { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8 } };
    static constexpr auto destinationPixelFormat = PixelFormat::RGBA8;

    // 8-bit buffers use color spaces that are not extended.
    static bool includes(const ComparedColorSpace& colorSpace) { return !colorSpace.isExtended(); }

    static std::vector<float> levels(const ComparedColorSpace&) { return { 0, 26 / 255.f, 64 / 255.f, 128 / 255.f, 191 / 255.f, 230 / 255.f, 1 }; }

    // In 1/255 units. In 8-bit, conversions to Rec. 2020 are also less accurate near 0.
    static double baseTolerance(const ComparedColorSpace& input, const ComparedColorSpace& output)
    {
        return input.isA98RGBOrProPhotoRGB() || output.isA98RGBOrProPhotoRGB() || output.isRec2020() ? 8 : 1.5;
    }
    static constexpr double relativePrecision = 0;

    static uint8_t fromFloat(float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255)); }
    static float toFloat(uint8_t value) { return value / 255.f; }
    // 8-bit components cannot hold values outside [0, 1].
    static float storable(float value) { return std::clamp(value, 0.f, 1.f); }
};

// Converts colors with components taken from levels, from every compared color space to every other, and compares
// the results with ColorConversion.h. The tolerance, in 1/255 units, grows with the magnitude of the input components,
// and with the magnitude of the output components when the component type has a limited relative precision.
template<typename Component>
static void expectConversionsMatchColorConversion()
{
    using Comparison = ColorConversionComparison<Component>;
    for (auto& input : comparedColorSpaces()) {
        if (!Comparison::includes(input))
            continue;

        std::vector<ColorComponents<float, 4>> colors;
        auto levels = Comparison::levels(input);
        for (float red : levels) {
            for (float green : levels) {
                for (float blue : levels)
                    colors.push_back({ Comparison::toFloat(Comparison::fromFloat(red)), Comparison::toFloat(Comparison::fromFloat(green)), Comparison::toFloat(Comparison::fromFloat(blue)), 1.f });
            }
        }

        for (auto [sourceAlphaFormat, sourcePixelFormat] : Comparison::sourceFormats) {
            bool sourceIsBGRA = sourcePixelFormat == PixelFormat::BGRA8;
            std::vector<Component> sourceComponents;
            for (auto& color : colors) {
                sourceComponents.insert(sourceComponents.end(), {
                    Comparison::fromFloat(color[sourceIsBGRA ? 2 : 0]), Comparison::fromFloat(color[1]), Comparison::fromFloat(color[sourceIsBGRA ? 0 : 2]), Comparison::fromFloat(1.f) });
            }

            for (auto& output : comparedColorSpaces()) {
                if (&output == &input || !Comparison::includes(output))
                    continue;

                auto result = convertPixels<Component>(
                    { sourceAlphaFormat, sourcePixelFormat, input.colorSpace },
                    { AlphaPremultiplication::Unpremultiplied, Comparison::destinationPixelFormat, output.colorSpace },
                    sourceComponents);

                double baseTolerance = Comparison::baseTolerance(input, output);
                double largestExcess = -std::numeric_limits<double>::infinity();
                double largestExcessDifference = 0;
                double largestExcessTolerance = 0;
                ColorComponents<float, 4> largestExcessInput, largestExcessConverted, largestExcessExpected;
                for (size_t i = 0; i < colors.size(); ++i) {
                    auto expected = convertWithColorConversion(input, colors[i], output);
                    ColorComponents<float, 4> converted { Comparison::toFloat(result[i * 4]), Comparison::toFloat(result[i * 4 + 1]), Comparison::toFloat(result[i * 4 + 2]), 1.f };
                    double inputMagnitude = std::max({ 1.f, std::abs(colors[i][0]), std::abs(colors[i][1]), std::abs(colors[i][2]) });
                    for (size_t component = 0; component < 3; ++component) {
                        double difference = std::abs(converted[component] - Comparison::storable(expected[component])) * 255;
                        double tolerance = baseTolerance * inputMagnitude + std::abs(expected[component]) * Comparison::relativePrecision * 255;
                        if (difference - tolerance > largestExcess) {
                            largestExcess = difference - tolerance;
                            largestExcessDifference = difference;
                            largestExcessTolerance = tolerance;
                            largestExcessInput = colors[i];
                            largestExcessConverted = converted;
                            largestExcessExpected = expected;
                        }
                    }
                }

                TextStream ts;
                ts << sourceAlphaFormat << " " << sourcePixelFormat << " " << input.label().c_str() << " -> " << Comparison::destinationPixelFormat << " " << output.label().c_str()
                    << ": (" << largestExcessInput[0] << ", " << largestExcessInput[1] << ", " << largestExcessInput[2]
                    << ") converted to (" << largestExcessConverted[0] << ", " << largestExcessConverted[1] << ", " << largestExcessConverted[2]
                    << "), ColorConversion.h gives (" << largestExcessExpected[0] << ", " << largestExcessExpected[1] << ", " << largestExcessExpected[2] << ")";
                EXPECT_LE(largestExcessDifference, largestExcessTolerance) << "difference, in 1/255 units, closest to or over its tolerance at " << makeUTF8CString(ts.release()).toStdString();
            }
        }
    }
}

TEST(PixelBufferConversionTests, convertImagePixelsByteMatchesColorConversion)
{
    expectConversionsMatchColorConversion<uint8_t>();
}

#if ENABLE(PIXEL_FORMAT_RGBA16F)
TEST(PixelBufferConversionTests, convertImagePixelsFloat16ExtendedRangeToPremultipliedByte)
{
    // An HDR color (1.5, 0.75, 0.25) with alpha 0.4, premultiplied, converted to premultiplied 8-bit sRGB:
    // the color is clamped to [0, 1] before being premultiplied, so no component ends up greater than alpha.
    std::vector<Float16> source { 0.6, 0.3, 0.1, 0.4 };
    auto premultiplied = convertPixels<uint8_t>(
        { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, ColorSpace::ExtendedSRGB() },
        { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, ColorSpace::SRGB() },
        source);
    EXPECT_NEAR(premultiplied[3], 102, 1);
    for (size_t i = 0; i < 3; ++i)
        EXPECT_LE(premultiplied[i], premultiplied[3]) << "component " << i;
    // In BGRA order: blue is 0.25 * 0.4, green is 0.75 * 0.4, red is clamped to 1 * 0.4.
    expectBytesNear(premultiplied, { 26, 77, 102, 102 });

    // Unpremultiplied, the color is (1, 0.75, 0.25) with alpha 0.4.
    expectBytesNear(convertPixels<uint8_t>(
        { AlphaPremultiplication::Premultiplied, PixelFormat::RGBA16F, ColorSpace::ExtendedSRGB() },
        { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, ColorSpace::SRGB() },
        source), { 255, 191, 64, 102 });
}

template<> struct ColorConversionComparison<Float16> {
    static constexpr std::array sourceFormats { std::pair { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA16F } };
    static constexpr auto destinationPixelFormat = PixelFormat::RGBA16F;

    static bool includes(const ComparedColorSpace&) { return true; }

    static std::vector<float> levels(const ComparedColorSpace& colorSpace)
    {
        std::vector<float> levels { 0, 0.1, 0.25, 0.5, 0.75, 0.9, 1 };
        if (colorSpace.isExtended())
            levels.insert(levels.end(), { -0.25, 1.5, 3.5 });
        return levels;
    }

    // In 1/255 units. Some conversions are less accurate near 0.
    static double baseTolerance(const ComparedColorSpace& input, const ComparedColorSpace& output)
    {
        if (output.isA98RGB())
            return 10;
        if (input.isA98RGBOrProPhotoRGB() || output.isA98RGBOrProPhotoRGB())
            return 4;
        return 1;
    }
    // Float16 has 10 bits of mantissa.
    static constexpr double relativePrecision = 1. / 1024;

    static Float16 fromFloat(float value) { return Float16 { value }; }
    static float toFloat(Float16 value) { return static_cast<float>(value); }
    static float storable(float value) { return value; }
};

TEST(PixelBufferConversionTests, convertImagePixelsFloat16MatchesColorConversion)
{
    expectConversionsMatchColorConversion<Float16>();
}

#endif // ENABLE(PIXEL_FORMAT_RGBA16F)

#endif // USE(CG)

} // namespace TestWebKitAPI
