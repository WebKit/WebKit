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
#include "GradientCacheCG.h"

#include "ColorConversion.h"
#include "ColorHash.h"
#include "ColorSpace.h"
#include "ColorSpaceCG.h"
#include "Gradient.h"
#include "GradientColorStops.h"
#include "PredefinedColorSpace.h"
#include "SampledGradientBuilder.h"
#include <pal/cocoa/SPIConstants.h>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/HashMap.h>
#include <wtf/Hasher.h>
#include <wtf/ListHashSet.h>
#include <wtf/Lock.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/text/StringHash.h>

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsBefore.mm>)
#include <WebKitAdditions/IOSurfaceAdditionsBefore.mm>
#endif

namespace WebCore {

using GradientColorStopVector = GradientColorStops::StopVector;

static RetainPtr<CGGradientRef> createGradientBySampling(ColorInterpolationMethod, const GradientColorStopVector&, const std::optional<ColorSpace>&);

std::optional<ColorSpace> GradientCacheCG::colorSpaceForDestination(const ColorSpace& colorSpace)
{
    auto predefined = toPredefinedColorSpace(colorSpace);
    if (!predefined)
        return colorSpace;
    switch (*predefined) {
    case PredefinedColorSpace::SRGBLinear:
#if ENABLE(PREDEFINED_COLOR_SPACE_DISPLAY_P3)
    case PredefinedColorSpace::DisplayP3Linear:
#endif
#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
    case PredefinedColorSpace::Rec2100Linear:
#endif
        return std::nullopt;
    default:
        return colorSpace;
    }
}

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

static bool anyComponentIsNone(const GradientColorStops& stops)
{
    for (auto& stop : stops) {
        if (stop.color.anyComponentIsNone())
            return true;
    }

    return false;
}

static bool needsSampling(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops)
{
    return WTF::switchOn(colorInterpolationMethod.colorSpace,
        [&](const ColorInterpolationMethod::SRGB&) {
            return anyComponentIsNone(stops);
        },
        [&](const auto&) {
            return true;
        }
    );
}

static RetainPtr<CGGradientRef> makeGradient(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops, const std::optional<ColorSpace>& colorSpace)
{
    if (needsSampling(colorInterpolationMethod, stops))
        return createGradientBySampling(colorInterpolationMethod, stops.stops(), colorSpace);

    auto numberOfStops = stops.size();

    static constexpr auto reservedStops = 3;
    Vector<CGFloat, reservedStops> locations(ReserveCapacityTag { }, numberOfStops);

    Vector<CGFloat, 4 * reservedStops> colorComponents(ReserveCapacityTag { }, numberOfStops * 4);

    RetainPtr cgColorSpace = [&] -> CGColorSpaceRef {
        if (colorSpace) {
            for (const auto& stop : stops) {
                auto components = stop.color.toResolvedColorComponentsInColorSpace(*colorSpace);
                colorComponents.appendList({ components[0], components[1], components[2], components[3] });
                locations.append(stop.offset);
            }
            return colorSpace->platformColorSpace();
        }

        // FIXME: Now that we only ever use CGGradientCreateWithColorComponents, we should investigate
        // if there is any real benefit to using sRGB when all the stops are bounded vs just using
        // extended sRGB for all gradients.
        if (std::ranges::all_of(stops, [](const auto& stop) { return stop.color.colorSpace() == ColorSpaceName::SRGB; })) {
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
    // See rdar://139572277
    if (numberOfStops >= 2 && locations[numberOfStops - 2] == 1.0 && locations[numberOfStops - 1] == 1.0) {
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

    return adoptCF(CGGradientCreateWithColorComponentsAndOptions(cgColorSpace.get(), colorComponents.span().data(), locations.span().data(), numberOfStops, gradientOptionsDictionarySingleton(colorInterpolationMethod)));
}

static RetainPtr<CGGradientRef> createGradientBySampling(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStopVector& stops, const std::optional<ColorSpace>& destinationColorSpace)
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

bool GradientCacheCG::contextInterpolatesGradients(CGContextRef context)
{
    return contextUsesWebKitBehavior(context);
}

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

// Attaches the stops of the gradient in its interpolation color space to `cgGradient`, for the contexts that
// interpolate gradients themselves to interpolate. The other contexts draw the stops of `cgGradient`. The
// context interpolates every component linearly, so each segment's stops are sent as that segment
// interpolates them: with 'none' components resolved against its other end, and hues fixed up for the hue
// interpolation method. A stop whose two segments differ there appears twice. Returns false if the context
// cannot interpolate the gradient.
static bool attachInterpolation(CGGradientRef cgGradient, ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops)
{
    // The most stops the context draws, counting the stops it adds at 0 and 1.
    static constexpr size_t maximumStopCount = 8190;

    auto& colorStops = stops.stops();
    if (colorStops.isEmpty())
        return false;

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
        return false;

    bool premultiplied = colorInterpolationMethod.alphaPremultiplication == AlphaPremultiplication::Premultiplied;
    return setGradientInterpolation(cgGradient, contextInterpolationSpace(colorInterpolationMethod), premultiplied, interpolationStops.span());
}

// The renderer color space is left out of the hash, so that the CGGradients of the same color stops in
// different renderer color spaces are in the same bucket, and are evicted together.
static unsigned computeCGGradientHash(ColorInterpolationMethod colorInterpolationMethod, const GradientColorStops& stops)
{
    Hasher hasher;
    add(hasher, colorInterpolationMethod);
    for (auto& stop : stops)
        add(hasher, stop.offset, stop.color);
    return AlreadyHashed::avoidDeletedValue(hasher.hash());
}

namespace {

struct CGGradientKey {
    ColorInterpolationMethod colorInterpolationMethod;
    GradientColorStopVector stops;
    std::optional<ColorSpace> colorSpace;

    bool matches(ColorInterpolationMethod otherColorInterpolationMethod, const GradientColorStops& otherStops, const std::optional<ColorSpace>& otherColorSpace) const
    {
        return colorInterpolationMethod == otherColorInterpolationMethod && colorSpace == otherColorSpace && stops == otherStops.stops();
    }
};


// Process-wide LRU cache of the CGGradients of non-transient gradients, and of all gradients created by
// sampling. The CGGradients are keyed by what they are created from, so gradients with the same color stops
// share a CGGradient. A gradient keeps its CGGradient, so a gradient painted again does not look it up.
//
// For the contexts that interpolate gradients themselves, the stops of a gradient in its interpolation color
// space are attached to its CGGradient created by sampling without a renderer color space, which the other
// contexts draw. They are detached when the cache evicts the CGGradient. A gradient that still holds the
// CGGradient then draws its sampled stops in these contexts too.
class CGGradientCache {
    WTF_MAKE_NONCOPYABLE(CGGradientCache);
public:
    CGGradientCache() = default;

    static CGGradientCache& singleton()
    {
        static NeverDestroyed<CGGradientCache> cache;
        return cache;
    }

    enum class Interpolated : bool { No, Yes };

    // With Interpolated::Yes, returns the CGGradient with the interpolation stops attached, or null if the
    // context cannot interpolate the gradient.
    RetainPtr<CGGradientRef> cgGradient(const Gradient& gradient, const std::optional<ColorSpace>& colorSpace, Interpolated interpolated = Interpolated::No)
    {
        ASSERT(interpolated == Interpolated::No || !colorSpace);
        auto hash = computeCGGradientHash(gradient.colorInterpolationMethod(), gradient.stops());
        {
            Locker locker { m_lock };
            if (auto* entry = find(hash, gradient, colorSpace))
                return entryCGGradient(*entry, gradient, interpolated);
        }

        auto cgGradient = makeGradient(gradient.colorInterpolationMethod(), gradient.stops(), colorSpace);

        Locker locker { m_lock };
        if (auto* entry = find(hash, gradient, colorSpace))
            return entryCGGradient(*entry, gradient, interpolated);
        auto& entries = m_entries.ensure(hash, [] {
            return Entries { };
        }).iterator->value;
        entries.append(Entry { { gradient.colorInterpolationMethod(), gradient.stops().stops(), colorSpace }, CachedCGGradient { WTF::move(cgGradient) } });
        RetainPtr result = entryCGGradient(entries.last(), gradient, interpolated);
        m_hashes.appendOrMoveToLast(hash);
        ++m_entryCount;
        while (m_entryCount > capacity) {
            auto evicted = m_entries.take(m_hashes.takeFirst());
            m_entryCount -= evicted.size();
        }
        return result;
    }

private:
    // A cached CGGradient, which detaches the interpolation stops attached to it when destroyed.
    class CachedCGGradient {
        WTF_MAKE_NONCOPYABLE(CachedCGGradient);
    public:
        explicit CachedCGGradient(RetainPtr<CGGradientRef>&& cgGradient)
            : m_cgGradient { WTF::move(cgGradient) }
        {
        }

        CachedCGGradient(CachedCGGradient&& other)
            : m_cgGradient { WTF::move(other.m_cgGradient) }
            , m_interpolation { std::exchange(other.m_interpolation, Interpolation::NotAttached) }
        {
        }

        CachedCGGradient& operator=(CachedCGGradient&& other)
        {
            if (this == &other)
                return *this;
            detachInterpolation();
            m_cgGradient = WTF::move(other.m_cgGradient);
            m_interpolation = std::exchange(other.m_interpolation, Interpolation::NotAttached);
            return *this;
        }

        ~CachedCGGradient()
        {
            detachInterpolation();
        }

        const RetainPtr<CGGradientRef>& cgGradient() const LIFETIME_BOUND { return m_cgGradient; }

        // Returns the CGGradient with the interpolation stops attached, or null if they cannot be.
        RetainPtr<CGGradientRef> interpolatedCGGradient(const Gradient& gradient)
        {
            if (m_interpolation == Interpolation::NotAttached) {
                bool attached = m_cgGradient && attachInterpolation(m_cgGradient.get(), gradient.colorInterpolationMethod(), gradient.stops());
                m_interpolation = attached ? Interpolation::Attached : Interpolation::Refused;
            }
            if (m_interpolation == Interpolation::Refused)
                return nullptr;
            return m_cgGradient;
        }

    private:
        void detachInterpolation()
        {
            if (m_interpolation == Interpolation::Attached && m_cgGradient)
                clearGradientInterpolation(m_cgGradient.get());
            m_interpolation = Interpolation::NotAttached;
        }

        enum class Interpolation : uint8_t { NotAttached, Attached, Refused };

        RetainPtr<CGGradientRef> m_cgGradient;
        Interpolation m_interpolation { Interpolation::NotAttached };
    };

    struct Entry {
        CGGradientKey key;
        CachedCGGradient cgGradient;
    };

    using Entries = Vector<Entry, 1>;

    static RetainPtr<CGGradientRef> entryCGGradient(Entry& entry, const Gradient& gradient, Interpolated interpolated)
    {
        if (interpolated == Interpolated::Yes)
            return entry.cgGradient.interpolatedCGGradient(gradient);
        return entry.cgGradient.cgGradient();
    }

    Entry* find(unsigned hash, const Gradient& gradient, const std::optional<ColorSpace>& colorSpace) WTF_REQUIRES_LOCK(m_lock)
    {
        auto iterator = m_entries.find(hash);
        if (iterator == m_entries.end())
            return nullptr;
        m_hashes.appendOrMoveToLast(hash);
        auto index = iterator->value.findIf([&](auto& entry) {
            return entry.key.matches(gradient.colorInterpolationMethod(), gradient.stops(), colorSpace);
        });
        if (index == notFound)
            return nullptr;
        return &iterator->value[index];
    }

    // Number of CGGradients that are kept.
    static constexpr size_t capacity = 16 * 1024;

    Lock m_lock;
    HashMap<unsigned, Entries, AlreadyHashed> m_entries WTF_GUARDED_BY_LOCK(m_lock);
    // Least recently used first.
    ListHashSet<unsigned, AlreadyHashed> m_hashes WTF_GUARDED_BY_LOCK(m_lock);
    size_t m_entryCount WTF_GUARDED_BY_LOCK(m_lock) { 0 };
};

} // namespace

RetainPtr<CGGradientRef> GradientCacheCG::cgGradient(const Gradient& gradient, const std::optional<ColorSpace>& colorSpace)
{
    if (gradient.isTransient() && !needsSampling(gradient.colorInterpolationMethod(), gradient.stops()))
        return makeGradient(gradient.colorInterpolationMethod(), gradient.stops(), colorSpace);
    return CGGradientCache::singleton().cgGradient(gradient, colorSpace);
}

RetainPtr<CGGradientRef> GradientCacheCG::interpolatedCGGradient(const Gradient& gradient)
{
    if (!needsSampling(gradient.colorInterpolationMethod(), gradient.stops()))
        return nullptr;
    return CGGradientCache::singleton().cgGradient(gradient, std::nullopt, CGGradientCache::Interpolated::Yes);
}

}

#undef contextUsesWebKitBehavior
#undef setGradientInterpolation
#undef clearGradientInterpolation

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsAfter.mm>)
#include <WebKitAdditions/IOSurfaceAdditionsAfter.mm>
#endif
