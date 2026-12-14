/*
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
#include "StyleEllipseFunction.h"

#include "AcceleratedEffectEllipseFunction.h"
#include "FloatRect.h"
#include "GeometryUtilities.h"
#include "Path.h"
#include "StyleGradient.h"
#include "StylePrimitiveNumericOrKeyword+Blending.h"
#include "StylePrimitiveNumericTypes+Blending.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include <WebCore/StylePosition.h>
#include <wtf/TinyLRUCache.h>

namespace WebCore::Style {

// MARK: - Path Caching

struct EllipsePathPolicy final : public TinyLRUCachePolicy<FloatRect, WebCore::Path> {
public:
    NODELETE static bool isKeyNull(const FloatRect& rect)
    {
        return rect.isEmpty();
    }

    static WebCore::Path createValueForKey(const FloatRect& rect)
    {
        WebCore::Path path;
        path.addEllipseInRect(rect);
        return path;
    }
};

static const WebCore::Path& cachedEllipsePath(const FloatRect& rect)
{
    static NeverDestroyed<TinyLRUCache<FloatRect, WebCore::Path, 4, EllipsePathPolicy>> cache;
    return cache.get().get(rect);
}

// MARK: - Path Generation

FloatPoint resolvePosition(const Ellipse& value, FloatSize boundingBox, ZoomFactor zoom)
{
    return value.position ? evaluate<FloatPoint>(*value.position, boundingBox, zoom) : FloatPoint { boundingBox.width() / 2, boundingBox.height() / 2 };
}

FloatSize resolveRadii(const Ellipse& value, FloatSize boxSize, FloatPoint center, ZoomFactor zoom)
{
    auto sizeForAxis = [&](const Ellipse::RadialSize& radius, float centerValue, float dimensionSize) {
        return WTF::switchOn(radius,
            [&](const Ellipse::Length& length) -> float {
                return evaluate<float>(length, std::abs(dimensionSize), zoom);
            },
            [&](const Ellipse::Extent& extent) -> float {
                return WTF::switchOn(extent,
                    [&](CSS::Keyword::ClosestSide) -> float {
                        return std::min(std::abs(centerValue), std::abs(dimensionSize - centerValue));
                    },
                    [&](CSS::Keyword::FarthestSide) -> float {
                        return std::max(std::abs(centerValue), std::abs(dimensionSize - centerValue));
                    },
                    [&](CSS::Keyword::ClosestCorner) -> float {
                        return distanceToClosestCorner(center, boxSize);
                    },
                    [&](CSS::Keyword::FarthestCorner) -> float {
                        return distanceToFarthestCorner(center, boxSize);
                    }
                );
            }
        );
    };

    return {
        sizeForAxis(get<0>(value.radii), center.x(), boxSize.width()),
        sizeForAxis(get<1>(value.radii), center.y(), boxSize.height())
    };
}

FloatRect boundingRectForCenterCoordinate(const Ellipse& value, const FloatRect& boundingBox, FloatPoint center, ZoomFactor zoom)
{
    auto radii = resolveRadii(value, boundingBox.size(), center, zoom);
    return {
        center.x() - radii.width() + boundingBox.x(),
        center.y() - radii.height() + boundingBox.y(),
        radii.width() * 2,
        radii.height() * 2
    };
}

FloatRect boundingRect(const Ellipse& value, const FloatRect& boundingBox, ZoomFactor zoom)
{
    return boundingRectForCenterCoordinate(value, boundingBox, resolvePosition(value, boundingBox.size(), zoom), zoom);
}

WebCore::Path pathForCenterCoordinate(const Ellipse& value, const FloatRect& boundingBox, FloatPoint center, ZoomFactor zoom)
{
    return cachedEllipsePath(boundingRectForCenterCoordinate(value, boundingBox, center, zoom));
}

WebCore::Path PathComputation<Ellipse>::operator()(const Ellipse& value, const FloatRect& boundingBox, ZoomFactor zoom)
{
    return pathForCenterCoordinate(value, boundingBox, resolvePosition(value, boundingBox.size(), zoom), zoom);
}

// MARK: - Blending

auto Blending<Ellipse>::canBlend(const Ellipse& a, const Ellipse& b) -> bool
{
    auto canBlendRadius = [](const auto& radiusA, const auto& radiusB) {
        return WTF::visit(WTF::makeVisitor(
            [](const Ellipse::Length&, const Ellipse::Length&) {
                return true;
            },
            [](const auto&, const auto&) {
                // FIXME: Determine how to interpolate between keywords. See bug 125108.
                return false;
            }
        ), radiusA, radiusB);
    };

    return canBlendRadius(get<0>(a.radii), get<0>(b.radii))
        && canBlendRadius(get<1>(a.radii), get<1>(b.radii))
        && WebCore::Style::canBlend(a.position, b.position);
}

auto Blending<Ellipse>::blend(const Ellipse& a, const Ellipse& b, const BlendingContext& context) -> Ellipse
{
    auto blendRadius = [](const auto& radiusA, const auto& radiusB, const BlendingContext& context) -> Ellipse::RadialSize {
        return WTF::visit(WTF::makeVisitor(
            [&](const Ellipse::Length& lengthA, const Ellipse::Length& lengthB) -> Ellipse::RadialSize {
                return WebCore::Style::blend(lengthA, lengthB, context);
            },
            [&](const auto& a, const auto&) -> Ellipse::RadialSize {
                return a;
            }
        ), radiusA, radiusB);
    };

    return {
        .radii = SpaceSeparatedPair<Ellipse::RadialSize> {
            blendRadius(get<0>(a.radii), get<0>(b.radii), context),
            blendRadius(get<1>(a.radii), get<1>(b.radii), context)
        },
        .position = WebCore::Style::blend(a.position, b.position, context),
    };
}

// MARK: - Evaluation

#if ENABLE(THREADED_ANIMATIONS)

template<> struct Evaluation<Ellipse::RadialSize, AcceleratedEffectEllipseFunction::RadialSize> { AcceleratedEffectEllipseFunction::RadialSize operator()(const Ellipse::RadialSize&, float, ZoomFactor); };

AcceleratedEffectEllipseFunction::RadialSize Evaluation<Ellipse::RadialSize, AcceleratedEffectEllipseFunction::RadialSize>::operator()(const Ellipse::RadialSize& value, float dimensionSize, ZoomFactor zoom)
{
    return WTF::switchOn(value,
        [&](const Ellipse::Length& length) -> AcceleratedEffectEllipseFunction::RadialSize {
            return evaluate<float>(length, dimensionSize, zoom);
        },
        [&](const Ellipse::Extent& extent) -> AcceleratedEffectEllipseFunction::RadialSize {
            return WTF::switchOn(extent,
                [&](CSS::Keyword::ClosestSide) -> AcceleratedEffectEllipseFunction::Extent {
                    return AcceleratedEffectEllipseFunction::Extent::ClosestSide;
                },
                [&](CSS::Keyword::FarthestSide) -> AcceleratedEffectEllipseFunction::Extent {
                    return AcceleratedEffectEllipseFunction::Extent::FarthestSide;
                },
                [&](CSS::Keyword::ClosestCorner) -> AcceleratedEffectEllipseFunction::Extent {
                    return AcceleratedEffectEllipseFunction::Extent::ClosestCorner;
                },
                [&](CSS::Keyword::FarthestCorner) -> AcceleratedEffectEllipseFunction::Extent {
                    return AcceleratedEffectEllipseFunction::Extent::FarthestCorner;
                }
            );
        }
    );
}

AcceleratedEffectEllipseFunction Evaluation<EllipseFunction, AcceleratedEffectEllipseFunction>::operator()(const EllipseFunction& value, const FloatSize& containingBlockSize, ZoomFactor zoom)
{
    return {
        .radii = {
            evaluate<AcceleratedEffectEllipseFunction::RadialSize>(get<0>(value->radii), containingBlockSize.width(), zoom),
            evaluate<AcceleratedEffectEllipseFunction::RadialSize>(get<1>(value->radii), containingBlockSize.height(), zoom),
        },
        .position = value->position ? std::optional { evaluate<FloatPoint>(*value->position, containingBlockSize, zoom) } : std::nullopt,
    };
}

#endif

} // namespace WebCore::Style
