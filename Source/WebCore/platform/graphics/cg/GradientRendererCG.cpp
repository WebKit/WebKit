/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "GradientRendererCG.h"

#include "ColorConversion.h"
#include "ColorHash.h"
#include "ColorSpace.h"
#include "ColorSpaceCG.h"
#include "GradientColorStops.h"
#include "SampledGradientBuilder.h"
#include <pal/cocoa/SPIConstants.h>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/ThreadSpecific.h>
#include <wtf/TinyLRUCache.h>

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsBefore.mm>)
#include <WebKitAdditions/IOSurfaceAdditionsBefore.mm>
#endif

namespace WTF {
using namespace WebCore;

struct SampledGradientCacheKey {
    ColorInterpolationMethod interpolationMethod;
    GradientColorStops::StopVector colorStops;
    std::optional<ColorSpace> destinationColorSpace;

    friend bool operator==(const SampledGradientCacheKey&, const SampledGradientCacheKey&) = default;
};

template<>
NODELETE bool TinyLRUCachePolicy<SampledGradientCacheKey, RetainPtr<CGGradientRef>>::isKeyNull(const SampledGradientCacheKey& key)
{
    return key.colorStops.isEmpty();
}

template<>
RetainPtr<CGGradientRef> TinyLRUCachePolicy<SampledGradientCacheKey, RetainPtr<CGGradientRef>>::createValueForKey(const SampledGradientCacheKey& params)
{
    return WebCore::GradientRendererCG::createGradientBySampling(params.interpolationMethod, params.colorStops, params.destinationColorSpace);
}

} // namespace WTF

namespace WebCore {

// MARK: - Constructor.

static bool needsSampling(const ColorInterpolationMethod&, const GradientColorStops&);

GradientRendererCG::GradientRendererCG(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops, std::optional<ColorSpace> colorSpace, bool forContextInterpolatingGradients)
    : m_colorSpace { WTF::move(colorSpace) }
    , m_forContextInterpolatingGradients { forContextInterpolatingGradients }
{
    if (forContextInterpolatingGradients && needsSampling(colorInterpolationMethod, stops)) {
        if ((m_gradient = makeInterpolatedGradient(colorInterpolationMethod, stops))) {
            m_interpolationAttachment = InterpolationAttachment { m_gradient };
            return;
        }
    }
    m_gradient = makeGradient(colorInterpolationMethod, stops);
}

// The stubs have other names, as GraphicsContextCG.cpp, which may share this file's unified source, has its own.
#ifdef CGIOSurfaceGradientSetInterpolation
#define contextUsesWebKitBehavior CGIOSurfaceContextUsingWebKitBehavior
#define setGradientInterpolation CGIOSurfaceGradientSetInterpolation
#define clearGradientInterpolation CGIOSurfaceGradientClearInterpolation
#else
static inline bool contextUsesWebKitBehavior(CGContextRef)
{
    return false;
}

static inline bool setGradientInterpolation(CGGradientRef, uint32_t, bool, std::span<const float>)
{
    return false;
}

static inline void clearGradientInterpolation(CGGradientRef)
{
}
#endif

bool GradientRendererCG::contextInterpolatesGradients(CGContextRef context)
{
    return contextUsesWebKitBehavior(context);
}

auto GradientRendererCG::InterpolationAttachment::operator=(InterpolationAttachment&& other) -> InterpolationAttachment&
{
    if (this == &other)
        return *this;
    if (RetainPtr gradient = WTF::move(m_gradient))
        clearGradientInterpolation(gradient.get());
    m_gradient = WTF::move(other.m_gradient);
    return *this;
}

GradientRendererCG::InterpolationAttachment::~InterpolationAttachment()
{
    if (RetainPtr gradient = WTF::move(m_gradient))
        clearGradientInterpolation(gradient.get());
}

// MARK: - Gradient options.

static CFDictionaryRef gradientInterpolatesPremultipliedOptionsDictionarySingleton()
{
    static CFTypeRef keys[] = { PAL::kCGGradientInterpolatesPremultiplied };
    static CFTypeRef values[] = { kCFBooleanTrue };
    static NeverDestroyed<RetainPtr<CFDictionaryRef>> options = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    return options.get().get();
}

static CFDictionaryRef gradientOptionsDictionarySingleton(ColorInterpolationMethod colorInterpolationMethod)
{
    switch (colorInterpolationMethod.alphaPremultiplication) {
    case AlphaPremultiplication::Unpremultiplied:
        return nullptr;
    case AlphaPremultiplication::Premultiplied:
        return gradientInterpolatesPremultipliedOptionsDictionarySingleton();
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

// MARK: - Direct CGGradient strategy (sRGB only).

static bool anyComponentIsNone(const GradientColorStops& stops)
{
    for (auto& stop : stops) {
        if (stop.color.anyComponentIsNone())
            return true;
    }

    return false;
}

// For non-sRGB color spaces, or sRGB with 'none' components, fall back to sampling.
static bool needsSampling(const ColorInterpolationMethod& colorInterpolationMethod, const GradientColorStops& stops)
{
    return WTF::switchOn(colorInterpolationMethod.colorSpace,
        [&] (const ColorInterpolationMethod::SRGB&) {
            // FIXME: As an optimization we can precompute 'none' replacements and create a transformed stop list rather than falling back on gradient sampling.
            return anyComponentIsNone(stops);
        },
        [&] (const auto&) {
            return true;
        }
    );
}

GradientRendererCG::Gradient GradientRendererCG::makeGradient(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops) const
{
    if (needsSampling(colorInterpolationMethod, stops))
        return makeGradientBySampling(colorInterpolationMethod, stops);

    auto hasOnlyBoundedSRGBColorStops = [] (const auto& stops) {
        for (const auto& stop : stops) {
            if (stop.color.colorSpace() != ColorSpaceName::SRGB)
                return false;
        }
        return true;
    };

    auto numberOfStops = stops.size();

    static constexpr auto reservedStops = 3;
    Vector<CGFloat, reservedStops> locations(ReserveCapacityTag { }, numberOfStops);

    Vector<CGFloat, 4 * reservedStops> colorComponents(ReserveCapacityTag { }, numberOfStops * 4);

    RetainPtr cgColorSpace = [&] () -> CGColorSpaceRef {
        if (m_colorSpace) {
            for (const auto& stop : stops) {
                auto components = stop.color.toResolvedColorComponentsInColorSpace(*m_colorSpace);
                colorComponents.appendList({ components[0], components[1], components[2], components[3] });
                locations.append(stop.offset);
            }
            return m_colorSpace->platformColorSpace();
        }

        // FIXME: Now that we only ever use CGGradientCreateWithColorComponents, we should investigate
        // if there is any real benefit to using sRGB when all the stops are bounded vs just using
        // extended sRGB for all gradients.
        if (hasOnlyBoundedSRGBColorStops(stops)) {
            for (const auto& stop : stops) {
                auto [r, g, b, a] = stop.color.toColorTypeLossy<SRGBA<float>>().resolved();
                colorComponents.appendList({ r, g, b, a });

                locations.append(stop.offset);
            }

            return cachedCGColorSpaceSingleton<ColorSpaceFor<SRGBA<float>>>();
        }

        using OutputSpaceColorType = std::conditional_t<HasCGColorSpaceMapping<ColorSpaceName::ExtendedSRGB>, ExtendedSRGBA<float>, SRGBA<float>>;
        for (const auto& stop : stops) {
            auto [r, g, b, a] = stop.color.toColorTypeLossy<OutputSpaceColorType>().resolved();
            colorComponents.appendList({ r, g, b, a });

            locations.append(stop.offset);
        }
        return cachedCGColorSpaceSingleton<ColorSpaceFor<OutputSpaceColorType>>();
    }();

    // CoreGraphics has a bug where if the last two stops are at 1, it fails to extend the last stop's color. This can be visible in radial gradients.
    auto apply139572277Workaround = [&]() {
        if (numberOfStops < 2)
            return;

        if (locations[numberOfStops - 2] == 1.0 && locations[numberOfStops - 1] == 1.0) {
            // Replicate the last color stop.
            locations.append(1.0);

            auto lastColorComponentIndex = 4 * (numberOfStops - 1);

            colorComponents.reserveCapacity((numberOfStops + 1) * 4);
            colorComponents.append(colorComponents[lastColorComponentIndex]);
            colorComponents.append(colorComponents[lastColorComponentIndex + 1]);
            colorComponents.append(colorComponents[lastColorComponentIndex + 2]);
            colorComponents.append(colorComponents[lastColorComponentIndex + 3]);

            ++numberOfStops;
        }
    };

    apply139572277Workaround();

    return Gradient { adoptCF(CGGradientCreateWithColorComponentsAndOptions(cgColorSpace.get(), colorComponents.span().data(), locations.span().data(), numberOfStops, gradientOptionsDictionarySingleton(colorInterpolationMethod))) };
}

// MARK: - Gradient-by-sampling strategy.

GradientRendererCG::Gradient GradientRendererCG::makeGradientBySampling(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops) const
{
    auto colorStops = stops.stops();
    static NeverDestroyed<ThreadSpecific<TinyLRUCache<WTF::SampledGradientCacheKey, RetainPtr<CGGradientRef>, 8>>> cache;
    RetainPtr gradient = cache.get()->get({ colorInterpolationMethod, colorStops, m_colorSpace });
    return Gradient { WTF::move(gradient) };
}

RetainPtr<CGGradientRef> GradientRendererCG::createGradientBySampling(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops::StopVector& stops, const std::optional<ColorSpace>& destinationColorSpace)
{
    using OutputSpaceColorType = std::conditional_t<HasCGColorSpaceMapping<ColorSpaceName::ExtendedSRGB>, ExtendedSRGBA<float>, SRGBA<float>>;

    auto sampled = sampleGradientStops<OutputSpaceColorType>(colorInterpolationMethod, stops);

    Vector<CGFloat> locations(sampled.locations.size());
    Vector<CGFloat> components(sampled.colorComponents.size());
    for (size_t i = 0; i < sampled.locations.size(); ++i)
        locations[i] = sampled.locations[i];

    RetainPtr<CGColorSpaceRef> cgColorSpace;
    if (destinationColorSpace) {
        constexpr auto inputColorSpace = ColorSpaceFor<OutputSpaceColorType>;
        auto numberOfStops = sampled.locations.size();
        for (size_t i = 0; i < numberOfStops; ++i) {
            ColorComponents<float, 4> input {
                sampled.colorComponents[i * 4],
                sampled.colorComponents[i * 4 + 1],
                sampled.colorComponents[i * 4 + 2],
                sampled.colorComponents[i * 4 + 3]
            };
            auto converted = convertAndResolveColorComponents(inputColorSpace, input, *destinationColorSpace);
            components[i * 4] = converted[0];
            components[i * 4 + 1] = converted[1];
            components[i * 4 + 2] = converted[2];
            components[i * 4 + 3] = converted[3];
        }
        cgColorSpace = destinationColorSpace->platformColorSpace();
    } else {
        for (size_t i = 0; i < sampled.colorComponents.size(); ++i)
            components[i] = sampled.colorComponents[i];
        cgColorSpace = cachedCGColorSpaceSingleton<ColorSpaceFor<OutputSpaceColorType>>();
    }

    return adoptCF(CGGradientCreateWithColorComponentsAndOptions(cgColorSpace,
        components.span().data(), locations.span().data(), locations.size(), gradientOptionsDictionarySingleton(colorInterpolationMethod)));
}

// MARK: - Interpolated gradient strategy.

// Matches the color space values taken by setGradientInterpolation().
static uint32_t contextInterpolationSpace(const ColorInterpolationMethod& colorInterpolationMethod)
{
    return WTF::switchOn(colorInterpolationMethod.colorSpace,
        [](const ColorInterpolationMethod::SRGBLinear&) { return 1u; },
        [](const ColorInterpolationMethod::DisplayP3&) { return 2u; },
        [](const ColorInterpolationMethod::OKLab&) { return 3u; },
        [](const ColorInterpolationMethod::OKLCH&) { return 4u; },
        [](const ColorInterpolationMethod::Lab&) { return 5u; },
        [](const ColorInterpolationMethod::LCH&) { return 6u; },
        [](const ColorInterpolationMethod::HSL&) { return 7u; },
        [](const ColorInterpolationMethod::HWB&) { return 8u; },
        [](const ColorInterpolationMethod::SRGB&) { return 9u; },
        [](const ColorInterpolationMethod::DisplayP3Linear&) { return 10u; },
        [](const ColorInterpolationMethod::A98RGB&) { return 11u; },
        [](const ColorInterpolationMethod::ProPhotoRGB&) { return 12u; },
        [](const ColorInterpolationMethod::Rec2020&) { return 13u; },
        [](const ColorInterpolationMethod::XYZD50&) { return 14u; },
        [](const ColorInterpolationMethod::XYZD65&) { return 15u; }
    );
}

// A gradient with stops converted directly to sRGB, drawn only where the context can't interpolate
// it itself, with the stops in the interpolation color space attached for it to interpolate. The
// context interpolates every component linearly, so each segment's stops are sent as that segment
// interpolates them: with 'none' components resolved against its other end, and hues fixed up for
// the hue interpolation method. A stop whose two segments differ there appears twice.
GradientRendererCG::Gradient GradientRendererCG::makeInterpolatedGradient(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops) const
{
    // The most stops the context draws, counting the stops it adds at 0 and 1.
    static constexpr size_t maximumStopCount = 8190;

    auto& colorStops = stops.stops();
    if (colorStops.isEmpty())
        return nullptr;

    auto clampOffset = [](float offset) {
        return std::isnan(offset) ? 0.0f : std::clamp(offset, 0.0f, 1.0f);
    };

    Vector<float> interpolationStops;
    WTF::switchOn(colorInterpolationMethod.colorSpace, [&]<typename MethodColorSpace>(const MethodColorSpace& methodColorSpace) {
        using ColorType = typename MethodColorSpace::ColorType;
        constexpr auto componentInfo = ColorType::Model::componentInfo;
        constexpr int hueIndex = componentInfo[0].type == ColorComponentType::Angle ? 0 : componentInfo[2].type == ColorComponentType::Angle ? 2 : -1;

        Vector<ColorComponents<float, 4>> colors(colorStops.size(), [&](size_t i) {
            return asColorComponents(colorStops[i].color.template toColorTypeLossyCarryingForwardMissing<ColorType>().unresolved());
        });

        auto append = [&](float offset, const ColorComponents<float, 4>& color) {
            interpolationStops.append(clampOffset(offset));
            interpolationStops.append(std::span(color.components));
        };

        if (colors.size() == 1) {
            append(colorStops[0].offset, resolveNoneComponents(colors[0], colors[0]));
            return;
        }

        std::optional<ColorComponents<float, 4>> previousEnd;
        for (size_t i = 0; i + 1 < colors.size(); ++i) {
            auto start = resolveNoneComponents(colors[i], colors[i + 1]);
            auto end = resolveNoneComponents(colors[i + 1], colors[i]);
            if constexpr (hueIndex >= 0)
                std::tie(start[hueIndex], end[hueIndex]) = fixupHueComponentsPriorToInterpolation(methodColorSpace.hueInterpolationMethod, start[hueIndex], end[hueIndex]);
            if (!previousEnd || previousEnd->components != start.components)
                append(colorStops[i].offset, start);
            append(colorStops[i + 1].offset, end);
            previousEnd = end;
        }
    });

    size_t stopCount = interpolationStops.size() / 5;
    bool padsStart = interpolationStops.first() > 0;
    bool padsEnd = interpolationStops[interpolationStops.size() - 5] < 1;
    if (stopCount + padsStart + padsEnd > maximumStopCount)
        return nullptr;

    using OutputSpaceColorType = std::conditional_t<HasCGColorSpaceMapping<ColorSpaceName::ExtendedSRGB>, ExtendedSRGBA<float>, SRGBA<float>>;
    Vector<CGFloat> locations(colorStops.size(), [&](size_t i) -> CGFloat {
        return clampOffset(colorStops[i].offset);
    });
    Vector<CGFloat> components;
    components.reserveInitialCapacity(colorStops.size() * 4);
    for (auto& stop : borrow(colorStops)) {
        auto [r, g, b, a] = stop.color.toColorTypeLossy<OutputSpaceColorType>().resolved();
        components.appendList({ r, g, b, a });
    }

    RetainPtr gradient = adoptCF(CGGradientCreateWithColorComponentsAndOptions(cachedCGColorSpaceSingleton<ColorSpaceFor<OutputSpaceColorType>>(),
        components.span().data(), locations.span().data(), locations.size(), gradientOptionsDictionarySingleton(colorInterpolationMethod)));
    if (!gradient)
        return nullptr;

    bool premultiplied = colorInterpolationMethod.alphaPremultiplication == AlphaPremultiplication::Premultiplied;
    if (!setGradientInterpolation(gradient.get(), contextInterpolationSpace(colorInterpolationMethod), premultiplied, interpolationStops.span()))
        return nullptr;
    return Gradient { WTF::move(gradient) };
}

// MARK: - Drawing functions.

void GradientRendererCG::drawLinearGradient(CGContextRef platformContext, CGPoint startPoint, CGPoint endPoint, CGGradientDrawingOptions options)
{
    CGContextDrawLinearGradient(platformContext, m_gradient.get(), startPoint, endPoint, options);
}

void GradientRendererCG::drawRadialGradient(CGContextRef platformContext, CGPoint startCenter, CGFloat startRadius, CGPoint endCenter, CGFloat endRadius, CGGradientDrawingOptions options)
{
    CGContextDrawRadialGradient(platformContext, m_gradient.get(), startCenter, startRadius, endCenter, endRadius, options);
}

void GradientRendererCG::drawConicGradient(CGContextRef platformContext, CGPoint center, CGFloat angle)
{
    CGContextDrawConicGradient(platformContext, m_gradient.get(), center, angle);
}

}

#undef contextUsesWebKitBehavior
#undef setGradientInterpolation
#undef clearGradientInterpolation

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsAfter.mm>)
#include <WebKitAdditions/IOSurfaceAdditionsAfter.mm>
#endif
