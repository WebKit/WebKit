/*
 * Copyright (C) 2023, 2024 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "RenderSVGResourceGradient.h"

#include "RenderObjectNode.h"
#include "RenderSVGModelObjectInlines.h"
#include "RenderSVGResourceGradientInlines.h"
#include "RenderSVGShape.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleTransformResolver.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGResourceGradient);

RenderSVGResourceGradient::RenderSVGResourceGradient(Type type, SVGElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGResourcePaintServer(type, element, WTF::move(style))
{
}

RenderSVGResourceGradient::~RenderSVGResourceGradient() = default;

void RenderSVGResourceGradient::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RenderSVGResourcePaintServer::styleDidChange(diff, oldStyle);

    if (!oldStyle)
        return;

    CheckedRef newStyle = style();
    if (Style::TransformResolver::transformRelatedPropertyChanged(*oldStyle, newStyle))
        invalidateGradient();
}

GradientColorStops RenderSVGResourceGradient::stopsByApplyingColorFilter(const GradientColorStops& stops, const Style::ComputedStyle& style) const
{
    if (style.appleColorFilter().isNone())
        return stops;

    Style::ColorResolver colorResolver { style };
    return stops.mapColors([&](auto& color) {
        return colorResolver.colorApplyingColorFilter(color);
    });
}

GradientSpreadMethod RenderSVGResourceGradient::platformSpreadMethodFromSVGType(SVGSpreadMethodType method) const
{
    switch (method) {
    case SVGSpreadMethodUnknown:
    case SVGSpreadMethodPad:
        return GradientSpreadMethod::Pad;
    case SVGSpreadMethodReflect:
        return GradientSpreadMethod::Reflect;
    case SVGSpreadMethodRepeat:
        return GradientSpreadMethod::Repeat;
    }

    ASSERT_NOT_REACHED();
    return GradientSpreadMethod::Pad;
}

ColorInterpolationMethod RenderSVGResourceGradient::gradientColorInterpolationMethod() const
{
    switch (style().colorInterpolation()) {
    case ColorInterpolation::Auto:
    case ColorInterpolation::SRGB:
        return { ColorInterpolationMethod::SRGB { }, AlphaPremultiplication::Unpremultiplied };
    case ColorInterpolation::LinearRGB:
        return { ColorInterpolationMethod::SRGBLinear { }, AlphaPremultiplication::Unpremultiplied };
    }

    ASSERT_NOT_REACHED();
    return { ColorInterpolationMethod::SRGB { }, AlphaPremultiplication::Unpremultiplied };
}

void RenderSVGResourceGradient::invalidateGradientOnLayoutSizeChange()
{
    if (gradientUnits() == SVGUnitTypes::SVG_UNIT_TYPE_OBJECTBOUNDINGBOX) {
        repaintAllClients();
        return;
    }
    invalidateGradient();
}

bool RenderSVGResourceGradient::buildGradientIfNeeded(const RenderLayerModelObject& targetRenderer, const Style::ComputedStyle& style, AffineTransform& gradientToUserSpaceTransform)
{
    if (!m_gradient || m_gradientColorFilter != style.appleColorFilter()) {
        collectGradientAttributesIfNeeded();
        m_gradient = createGradient(style);

        if (!m_gradient)
            return false;

        m_gradientColorFilter = style.appleColorFilter();
    }

    auto objectBoundingBox = targetRenderer.objectBoundingBox();
    if (gradientUnits() == SVGUnitTypes::SVG_UNIT_TYPE_OBJECTBOUNDINGBOX) {
        // Gradient is not applicable on 1d objects (empty objectBoundingBox), unless 'gradientUnits' is equal to 'userSpaceOnUse'.
        if (objectBoundingBox.isEmpty())
            return false;

        gradientToUserSpaceTransform.translate(objectBoundingBox.location());
        gradientToUserSpaceTransform.scale(objectBoundingBox.size());
    }

    auto gradientTransform = this->gradientTransform();
    if (!gradientTransform.isInvertible())
        return false;
    if (!gradientTransform.isIdentity())
        gradientToUserSpaceTransform.multiply(gradientTransform);

    return true;
}

bool RenderSVGResourceGradient::prepareFillOperation(GraphicsContext& context, const RenderLayerModelObject& targetRenderer, const Style::ComputedStyle& style)
{
    AffineTransform gradientToUserSpaceTransform;
    if (!buildGradientIfNeeded(targetRenderer, style, gradientToUserSpaceTransform))
        return false;

    context.setAlpha(Style::evaluate<float>(style.fillOpacity()));
    context.setFillRule(style.fillRule());
    context.setFillGradient(m_gradient.copyRef().releaseNonNull(), gradientToUserSpaceTransform);
    return true;
}

bool RenderSVGResourceGradient::prepareStrokeOperation(GraphicsContext& context, const RenderLayerModelObject& targetRenderer, const Style::ComputedStyle& style)
{
    AffineTransform gradientToUserSpaceTransform;
    if (!buildGradientIfNeeded(targetRenderer, style, gradientToUserSpaceTransform))
        return false;

    if (style.vectorEffect() == VectorEffect::NonScalingStroke) {
        if (CheckedPtr shape = dynamicDowncast<RenderSVGShape>(targetRenderer))
            gradientToUserSpaceTransform = shape->computeNonScalingStrokeTransform() * gradientToUserSpaceTransform;
    }

    context.setAlpha(Style::evaluate<float>(style.strokeOpacity()));
    SVGRenderSupport::applyStrokeStyleToContext(context, style, targetRenderer);
    context.setStrokeGradient(m_gradient.copyRef().releaseNonNull(), gradientToUserSpaceTransform);
    return true;
}

}
