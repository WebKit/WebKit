/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include <WebCore/ColorInterpolationMethod.h>
#include <WebCore/ColorSpace.h>
#include <WebCore/Gradient.h>
#include <WebCore/GraphicsContext.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/PixelBuffer.h>
#include <array>
#include <atomic>
#include <cstdlib>
#include <limits>
#include <wtf/Threading.h>
#include <wtf/text/MakeString.h>

#if USE(CG) && HAVE(IOSURFACE)
#include <WebCore/ImageBufferIOSurfaceBackend.h>
#endif

namespace TestWebKitAPI {
using namespace WebCore;

namespace {

constexpr int bufferWidth = 24;
constexpr int bufferHeight = 16;
constexpr unsigned threadCount = 8;
constexpr unsigned iterationCount = 1000;

// Drawing the same gradient into the same kind of destination must give the same pixels on every thread.
constexpr int sameDestinationTolerance = 1;

enum class Destination : uint8_t {
    // On CG, an IOSurface buffer whose context is created with the WebKit behavior. Its context interpolates
    // gradients in their color space itself when the WebKit IOSurface context library is installed.
    Accelerated,
    // A bitmap buffer.
    Unaccelerated,
};

enum class DestinationColorSpace : uint8_t {
    Srgb,
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    DisplayP3,
#endif
};

enum class GradientShape : uint8_t {
    LinearPad,
    LinearRepeat,
    Radial,
};

// How the gradient interpolates its stops. On CG, sRGB gradients without 'none' components are drawn from
// their stops, and the others from stops sampled from the gradient, or interpolated by the context itself.
enum class GradientMethod : uint8_t {
    Srgb,
    SrgbWithNoneComponent,
    SrgbLinear,
    DisplayP3,
    Oklab,
    OklchLongerHue,
    LabPremultiplied,
};

constexpr std::array destinations { Destination::Accelerated, Destination::Unaccelerated };
constexpr std::array colorSpaces {
    DestinationColorSpace::Srgb,
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    DestinationColorSpace::DisplayP3,
#endif
};
constexpr std::array shapes { GradientShape::LinearPad, GradientShape::LinearRepeat, GradientShape::Radial };
constexpr std::array methods {
    GradientMethod::Srgb,
    GradientMethod::SrgbWithNoneComponent,
    GradientMethod::SrgbLinear,
    GradientMethod::DisplayP3,
    GradientMethod::Oklab,
    GradientMethod::OklchLongerHue,
    GradientMethod::LabPremultiplied,
};

// The gradients, one for each shape and method.
constexpr size_t gradientCount = shapes.size() * methods.size();

// Consecutive variants alternate between the destinations, then between the color spaces, so that threads
// offset by one draw into different kinds of contexts at the same time.
struct DrawVariant {
    Destination destination;
    DestinationColorSpace colorSpace;
    size_t gradientIndex;
    GradientShape shape;
    GradientMethod method;
};

constexpr size_t variantCount = destinations.size() * colorSpaces.size() * gradientCount;

GradientShape gradientShape(size_t gradientIndex)
{
    return shapes[gradientIndex / methods.size()];
}

GradientMethod gradientMethod(size_t gradientIndex)
{
    return methods[gradientIndex % methods.size()];
}

DrawVariant drawVariant(size_t index)
{
    size_t gradientIndex = index / (destinations.size() * colorSpaces.size());
    return {
        destinations[index % destinations.size()],
        colorSpaces[(index / destinations.size()) % colorSpaces.size()],
        gradientIndex,
        gradientShape(gradientIndex),
        gradientMethod(gradientIndex),
    };
}

ASCIILiteral name(Destination destination)
{
    switch (destination) {
    case Destination::Accelerated:
        return "accelerated"_s;
    case Destination::Unaccelerated:
        return "unaccelerated"_s;
    }
    return { };
}

ASCIILiteral name(DestinationColorSpace colorSpace)
{
    switch (colorSpace) {
    case DestinationColorSpace::Srgb:
        return "sRGB"_s;
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    case DestinationColorSpace::DisplayP3:
        return "display-p3"_s;
#endif
    }
    return { };
}

ASCIILiteral name(GradientShape shape)
{
    switch (shape) {
    case GradientShape::LinearPad:
        return "linear pad"_s;
    case GradientShape::LinearRepeat:
        return "linear repeat"_s;
    case GradientShape::Radial:
        return "radial"_s;
    }
    return { };
}

ASCIILiteral name(GradientMethod method)
{
    switch (method) {
    case GradientMethod::Srgb:
        return "srgb"_s;
    case GradientMethod::SrgbWithNoneComponent:
        return "srgb with a none component"_s;
    case GradientMethod::SrgbLinear:
        return "srgb-linear"_s;
    case GradientMethod::DisplayP3:
        return "display-p3"_s;
    case GradientMethod::Oklab:
        return "oklab"_s;
    case GradientMethod::OklchLongerHue:
        return "oklch longer hue"_s;
    case GradientMethod::LabPremultiplied:
        return "lab premultiplied"_s;
    }
    return { };
}

String description(const DrawVariant& variant)
{
    return makeString(name(variant.destination), ", "_s, name(variant.colorSpace), ", "_s, name(variant.shape), " in "_s, name(variant.method));
}

const ColorSpace& colorSpace(DestinationColorSpace colorSpace)
{
    switch (colorSpace) {
    case DestinationColorSpace::Srgb:
        return ColorSpace::SRGB();
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    case DestinationColorSpace::DisplayP3:
        return ColorSpace::DisplayP3();
#endif
    }
    return ColorSpace::SRGB();
}

// Each gradient has its own stops. CoreGraphics may draw a gradient a little differently depending on what it
// drew before with the same stops, so gradients with the same stops would not draw the same pixels in every
// order.
GradientColorStops colorfulStops(GradientShape shape, GradientMethod method)
{
    float middle = 0.1f * std::to_underlying(shape) + 0.01f * std::to_underlying(method);
    // The premultiplied gradient has translucent stops, so that premultiplying changes how it interpolates.
    float alpha = method == GradientMethod::LabPremultiplied ? 0.5f : 1;
    Color second = method == GradientMethod::SrgbWithNoneComponent
        ? Color { SRGBA<float> { 1, std::numeric_limits<float>::quiet_NaN(), 0, 1 } }
        : Color { SRGBA<float> { 1, 220 / 255.f, 0, alpha } };
    return GradientColorStops::StopVector {
        { 0, Color { SRGBA<float> { 1, 0, 0, 1 } } },
        { 0.2f + middle, second },
        { 0.5f + middle, Color { SRGBA<float> { 0, 0, 1, alpha } } },
        { 1, Color { SRGBA<float> { 0, 200 / 255.f, 80 / 255.f, 1 } } },
    };
}

ColorInterpolationMethod colorInterpolationMethod(GradientMethod method)
{
    switch (method) {
    case GradientMethod::Srgb:
    case GradientMethod::SrgbWithNoneComponent:
        return { ColorInterpolationMethod::SRGB { }, AlphaPremultiplication::Unpremultiplied };
    case GradientMethod::SrgbLinear:
        return { ColorInterpolationMethod::SRGBLinear { }, AlphaPremultiplication::Unpremultiplied };
    case GradientMethod::DisplayP3:
        return { ColorInterpolationMethod::DisplayP3 { }, AlphaPremultiplication::Unpremultiplied };
    case GradientMethod::Oklab:
        return { ColorInterpolationMethod::OKLab { }, AlphaPremultiplication::Unpremultiplied };
    case GradientMethod::OklchLongerHue:
        return { ColorInterpolationMethod::OKLCH { HueInterpolationMethod::Longer }, AlphaPremultiplication::Unpremultiplied };
    case GradientMethod::LabPremultiplied:
        return { ColorInterpolationMethod::Lab { }, AlphaPremultiplication::Premultiplied };
    }
    RELEASE_ASSERT_NOT_REACHED();
}

Ref<const Gradient> createGradient(GradientShape shape, GradientMethod method)
{
    auto interpolationMethod = colorInterpolationMethod(method);
    // Not transient, as an SVG gradient that is painted from several threads is. On CG, the gradient keeps
    // its CGGradients between draws.
    constexpr bool isTransient = false;
    switch (shape) {
    case GradientShape::LinearPad:
        return Gradient::create(Gradient::LinearData { { 2, 1 }, { bufferWidth - 2, bufferHeight - 1 } }, interpolationMethod, GradientSpreadMethod::Pad, colorfulStops(shape, method), isTransient);
    case GradientShape::LinearRepeat:
        return Gradient::create(Gradient::LinearData { { 3, 2 }, { 11, 7 } }, interpolationMethod, GradientSpreadMethod::Repeat, colorfulStops(shape, method), isTransient);
    case GradientShape::Radial: {
        FloatPoint center { bufferWidth / 2.f, bufferHeight / 2.f };
        return Gradient::create(Gradient::RadialData { center, center, 1, bufferWidth / 2.f, 1 }, interpolationMethod, GradientSpreadMethod::Pad, colorfulStops(shape, method), isTransient);
    }
    }
    RELEASE_ASSERT_NOT_REACHED();
}

RefPtr<ImageBuffer> createBuffer(Destination destination, DestinationColorSpace destinationColorSpace, FloatSize size = { bufferWidth, bufferHeight })
{
    switch (destination) {
    case Destination::Accelerated: {
#if USE(CG) && HAVE(IOSURFACE)
        ImageBufferCreationContext creationContext;
        creationContext.useIOSurfaceWebKitBehavior = true;
        return ImageBuffer::create<ImageBufferIOSurfaceBackend>(size, 1, colorSpace(destinationColorSpace), ImageBufferFormat { PixelFormat::BGRA8 }, RenderingPurpose::Unspecified, creationContext);
#else
        return ImageBuffer::create(size, RenderingMode::Accelerated, RenderingPurpose::Unspecified, 1, colorSpace(destinationColorSpace), PixelFormat::BGRA8);
#endif
    }
    case Destination::Unaccelerated:
        return ImageBuffer::create(size, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, colorSpace(destinationColorSpace), PixelFormat::BGRA8);
    }
    return nullptr;
}

RefPtr<PixelBuffer> drawGradient(ImageBuffer& buffer, const Gradient& gradient)
{
    auto& context = buffer.context();
    FloatRect rect { { }, buffer.logicalSize() };
    context.clearRect(rect);
    context.fillRect(rect, gradient);
    PixelBufferFormat format { AlphaPremultiplication::Premultiplied, PixelFormat::BGRA8, buffer.colorSpace() };
    return buffer.getPixelBuffer(format, { { }, buffer.truncatedLogicalSize() });
}

// Describes the first pixel that differs by more than the tolerance, or returns a null string.
String firstMismatch(const PixelBuffer& expected, const PixelBuffer& actual, int tolerance)
{
    auto expectedBytes = expected.bytes();
    auto actualBytes = actual.bytes();
    if (expectedBytes.size() != actualBytes.size())
        return makeString("the pixel data size is "_s, actualBytes.size(), " instead of "_s, expectedBytes.size());
    constexpr size_t bytesPerPixel = 4;
    for (size_t i = 0; i < expectedBytes.size(); i += bytesPerPixel) {
        bool matches = true;
        for (size_t channel = 0; channel < bytesPerPixel; ++channel)
            matches = matches && std::abs(expectedBytes[i + channel] - actualBytes[i + channel]) <= tolerance;
        if (matches)
            continue;
        size_t pixel = i / bytesPerPixel;
        auto bgra = [&](std::span<const uint8_t> bytes) {
            return makeString('(', static_cast<unsigned>(bytes[i]), ", "_s, static_cast<unsigned>(bytes[i + 1]), ", "_s, static_cast<unsigned>(bytes[i + 2]), ", "_s, static_cast<unsigned>(bytes[i + 3]), ')');
        };
        return makeString("pixel ("_s, pixel % bufferWidth, ", "_s, pixel / bufferWidth, ") is BGRA "_s, bgra(actualBytes), " instead of "_s, bgra(expectedBytes));
    }
    return { };
}

} // namespace

// Draws the same non-transient gradients from many threads at once, alternating between accelerated and
// unaccelerated buffers, and between destination color spaces. Each draw must match the one drawn alone into
// the same kind of destination before the threads started.
TEST(GradientTests, DrawSameGradientFromManyThreads)
{
    Vector<Ref<const Gradient>> gradients;
    for (size_t gradientIndex = 0; gradientIndex < gradientCount; ++gradientIndex)
        gradients.append(createGradient(gradientShape(gradientIndex), gradientMethod(gradientIndex)));

    // The reference pixels, drawn on this thread.
    Vector<RefPtr<PixelBuffer>> references;
    for (size_t index = 0; index < variantCount; ++index) {
        auto variant = drawVariant(index);
        RefPtr buffer = createBuffer(variant.destination, variant.colorSpace);
        ASSERT_TRUE(buffer) << description(variant);
        references.append(drawGradient(*buffer, gradients[variant.gradientIndex]));
        ASSERT_TRUE(references.last()) << description(variant);
    }

    // Each thread stops at its first failure.
    std::atomic<unsigned> readyThreadCount { 0 };
    Vector<Ref<Thread>> threads;
    for (unsigned threadIndex = 0; threadIndex < threadCount; ++threadIndex) {
        threads.append(Thread::create("GradientTests draw"_s, [&, threadIndex] {
            Vector<RefPtr<ImageBuffer>> buffers;
            for (size_t index = 0; index < variantCount; ++index) {
                auto variant = drawVariant(index);
                RefPtr buffer = createBuffer(variant.destination, variant.colorSpace);
                if (!buffer) {
                    ADD_FAILURE() << "thread " << threadIndex << ": could not create the " << description(variant) << " buffer";
                    ++readyThreadCount;
                    return;
                }
                buffers.append(WTF::move(buffer));
            }

            // Start drawing together.
            ++readyThreadCount;
            while (readyThreadCount.load() < threadCount)
                Thread::yield();

            for (unsigned iteration = 0; iteration < iterationCount; ++iteration) {
                size_t index = (threadIndex + iteration) % variantCount;
                auto variant = drawVariant(index);
                RefPtr pixels = drawGradient(*buffers[index], gradients[variant.gradientIndex]);
                String mismatch = pixels ? firstMismatch(*references[index], *pixels, sameDestinationTolerance) : String { "could not read the pixels"_s };
                ASSERT_TRUE(mismatch.isNull()) << "thread " << threadIndex << ", " << description(variant) << ", iteration " << iteration << ": " << mismatch;
            }
        }));
    }
    for (auto& thread : threads)
        thread->waitForCompletion();
    threads.clear();

    for (auto& gradient : gradients)
        EXPECT_TRUE(gradient->hasOneRef());
    gradients.clear();
}

} // namespace TestWebKitAPI
