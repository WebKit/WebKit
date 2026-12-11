/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2008 Torch Mobile, Inc.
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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#pragma once

#include <WebCore/Color.h>
#include <WebCore/ColorInterpolationMethod.h>
#include <WebCore/ColorSpace.h>
#include <WebCore/FloatPoint.h>
#include <WebCore/GradientColorStops.h>
#include <WebCore/GraphicsTypes.h>
#include <WebCore/RenderingResource.h>
#include <wtf/CheckedRef.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Vector.h>

#if USE(SKIA)
#include <skia/core/SkShader.h>
#endif

#if USE(CG)
#include <array>
#include <wtf/RetainPtr.h>

typedef struct CGContext* CGContextRef;
typedef struct CGGradient* CGGradientRef;
#endif

#if USE(CAIRO)
typedef struct _cairo_pattern cairo_pattern_t;
#endif

namespace WTF {
class TextStream;
}

namespace WebCore {

class AffineTransform;
class FloatRect;
class GraphicsContext;

class Gradient final : public ThreadSafeRefCounted<Gradient>, public CanMakeThreadSafeCheckedPtr<Gradient> {
    WTF_MAKE_TZONE_ALLOCATED(Gradient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(Gradient);
public:
    struct LinearData {
        FloatPoint point0;
        FloatPoint point1;
    };

    struct RadialData {
        FloatPoint point0;
        FloatPoint point1;
        float startRadius;
        float endRadius;
        float aspectRatio; // For elliptical gradient, width / height.
    };

    struct ConicData {
        FloatPoint point0;
        float angleRadians;
    };

    using Data = Variant<LinearData, RadialData, ConicData>;

    // isTransient may affect backend rendering implementation caching decisions.
    // Transient instances may be assumed to be drawn only few times or seldomly and as such the backend
    // may not persist caches related to the instance.
    NODELETE WEBCORE_EXPORT static Ref<const Gradient> create(Data&&, ColorInterpolationMethod, GradientSpreadMethod = GradientSpreadMethod::Pad, GradientColorStops&& = { }, bool isTransient = true);
    WEBCORE_EXPORT ~Gradient();

    const Data& data() const LIFETIME_BOUND { return m_data; }
    ColorInterpolationMethod colorInterpolationMethod() const { return m_colorInterpolationMethod; }
    GradientSpreadMethod spreadMethod() const { return m_spreadMethod; }
    const GradientColorStops& stops() const LIFETIME_BOUND { return m_stops; }
    bool isTransient() const { return m_isTransient; }

    bool isZeroSize() const;

    void fill(GraphicsContext&, const FloatRect&) const;
    void adjustParametersForTiledDrawing(FloatSize&, FloatRect&, const FloatSize& spacing) const;

#if USE(CAIRO)
    RefPtr<cairo_pattern_t> createPattern(float globalAlpha, const AffineTransform&) const;
#endif

#if USE(CG)
    // Returns the CGGradient to draw the gradient into the context with in the renderer color space, and keeps
    // it for the following calls.
    RetainPtr<CGGradientRef> cgGradient(CGContextRef, const std::optional<ColorSpace>&) const;
    void paint(CGContextRef, CGGradientRef) const;
#endif

#if USE(SKIA)
    sk_sp<SkShader> shader(float globalAlpha, const AffineTransform&) const;
#endif

    void addObserver(WeakRef<RenderingResourceObserver>&& observer) const
    {
        Locker locker { m_lock };
        m_observers.add(WTF::move(observer));
    }

private:
    Gradient(Data&&, ColorInterpolationMethod, GradientSpreadMethod, GradientColorStops&&, bool isTransient);

    const Data m_data;
    const ColorInterpolationMethod m_colorInterpolationMethod;
    const GradientSpreadMethod m_spreadMethod;
    const bool m_isTransient { true };
    mutable Lock m_lock;
    const GradientColorStops m_stops;
    mutable WeakHashSet<RenderingResourceObserver> m_observers WTF_GUARDED_BY_LOCK(m_lock);
#if USE(CG)
    struct ColorSpaceCGGradient {
        RetainPtr<CGGradientRef> cgGradient;
        std::optional<ColorSpace> colorSpace;
    };
    struct InterpolatedCGradient {
        RetainPtr<CGGradientRef> cgGradient;
        bool refused { false };
    };
    // Inline cache for colorspace specific gradients.
    mutable std::array<ColorSpaceCGGradient, 2> m_cgGradients WTF_GUARDED_BY_LOCK(m_lock);
    // Inline cache for contexts that can interpolate while drawing.
    mutable InterpolatedCGradient m_interpolatedGradient WTF_GUARDED_BY_LOCK(m_lock);
#endif
};

WEBCORE_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, const Gradient&);

} // namespace WebCore
