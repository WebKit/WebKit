/*
 * Copyright (C) 2004, 2005, 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2014 Adobe Systems Incorporated. All rights reserved.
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
#include "SVGLengthContext.h"

#include "ContainerNodeInlines.h"
#include "CSSPrimitiveNumericTypes+EvaluateCalc.h"
#include "CSSToLengthConversionData.h"
#include "CSSUnits.h"
#include "FontCascade.h"
#include "FontMetrics.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalFrame.h"
#include "RenderView.h"
#include "SVGElement.h"
#include "SVGElementTypeHelpers.h"
#include "SVGSVGElement.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleLengthResolution.h"
#include "StylePreferredSize.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleSVGCenterCoordinateComponent.h"
#include "StyleSVGCoordinateComponent.h"
#include "StyleSVGRadius.h"
#include "StyleSVGRadiusComponent.h"
#include "StyleSVGStrokeDasharray.h"
#include "StyleSVGStrokeDashoffset.h"
#include "StyleStrokeWidth.h"
#include <numbers>
#include <wtf/MathExtras.h>

namespace WebCore {

// Per SVG2 spec, when an SVGLength has no associated element, font-relative units
// use the initial value of font-size as the basis. CSS defines this initial value
// as 'medium', but does not specify its absolute size — 16px is a universal UA
// convention matching DefaultFontSize in Source/WTF/Scripts/Preferences/UnifiedWebPreferences.yaml.
// We hardcode it here because detached SVGLengths have no document to query Settings from.
// https://svgwg.org/svg2-draft/types.html#__svg__SVGLength__convertToSpecifiedUnits
// https://www.w3.org/TR/css-fonts-4/#absolute-size-mapping
static constexpr float initialFontSizePx = 16.0f;

SVGLengthContext::SVGLengthContext(const SVGElement* context, const std::optional<FloatSize>& viewportSize)
    : m_context(context)
    , m_viewportSize(!m_context ? viewportSize : std::nullopt)
{
}

SVGLengthContext::~SVGLengthContext() = default;

FloatRect SVGLengthContext::resolveRectangle(const SVGElement* context, SVGUnitTypes::SVGUnitType type, const FloatRect& viewport, const SVGLengthValue& x, const SVGLengthValue& y, const SVGLengthValue& width, const SVGLengthValue& height)
{
    ASSERT(type != SVGUnitTypes::SVG_UNIT_TYPE_UNKNOWN);
    if (type != SVGUnitTypes::SVG_UNIT_TYPE_USERSPACEONUSE) {
        auto viewportSize = viewport.size();
        SVGLengthContext lengthContext(context);
        return FloatRect(
            clampTo<float>(convertValueFromPercentageToUserUnits(x.valueAsPercentage(lengthContext), x.lengthMode(), viewportSize) + viewport.x()),
            clampTo<float>(convertValueFromPercentageToUserUnits(y.valueAsPercentage(lengthContext), y.lengthMode(), viewportSize) + viewport.y()),
            clampTo<float>(convertValueFromPercentageToUserUnits(width.valueAsPercentage(lengthContext), width.lengthMode(), viewportSize)),
            clampTo<float>(convertValueFromPercentageToUserUnits(height.valueAsPercentage(lengthContext), height.lengthMode(), viewportSize)));
    }

    SVGLengthContext lengthContext(context, viewport.size());
    return FloatRect(x.value(lengthContext), y.value(lengthContext), width.value(lengthContext), height.value(lengthContext));
}

FloatPoint SVGLengthContext::resolvePoint(const SVGElement* context, SVGUnitTypes::SVGUnitType type, const SVGLengthValue& x, const SVGLengthValue& y)
{
    ASSERT(type != SVGUnitTypes::SVG_UNIT_TYPE_UNKNOWN);
    SVGLengthContext lengthContext(context);
    if (type == SVGUnitTypes::SVG_UNIT_TYPE_USERSPACEONUSE)
        return FloatPoint(x.value(lengthContext), y.value(lengthContext));

    // FIXME: valueAsPercentage() won't be correct for relative units (e.g. em, ex). They need to be resolved in user space and then be considered in objectBoundingBox space.
    return FloatPoint(x.valueAsPercentage(lengthContext), y.valueAsPercentage(lengthContext));
}

float SVGLengthContext::resolveLength(const SVGElement* context, SVGUnitTypes::SVGUnitType type, const SVGLengthValue& x)
{
    ASSERT(type != SVGUnitTypes::SVG_UNIT_TYPE_UNKNOWN);
    SVGLengthContext lengthContext(context);
    if (type == SVGUnitTypes::SVG_UNIT_TYPE_USERSPACEONUSE)
        return x.value(lengthContext);

    // FIXME: valueAsPercentage() won't be correct for relative units (e.g. em, ex). They need to be resolved in user space and then be considered in objectBoundingBox space.
    return x.valueAsPercentage(lengthContext);
}

NODELETE static inline float dimensionForLengthMode(SVGLengthMode mode, FloatSize viewportSize)
{
    switch (mode) {
    case SVGLengthMode::Width:
        return viewportSize.width();
    case SVGLengthMode::Height:
        return viewportSize.height();
    case SVGLengthMode::Other:
        return viewportSize.diagonalLength() / std::numbers::sqrt2_v<float>;
    }
    ASSERT_NOT_REACHED();
    return 0;
}

template<typename SizeType> float SVGLengthContext::valueForSizeType(const SizeType& size, Style::ZoomFactor usedZoom, SVGLengthMode lengthMode)
{
    return WTF::switchOn(size,
        [&](const typename SizeType::Fixed& fixed) -> float {
            return Style::evaluate<float>(fixed, usedZoom);
        },
        [&](const typename SizeType::Percentage& percentage) -> float {
            auto result = convertValueFromPercentageToUserUnits(percentage.value / 100, lengthMode);
            if (result.hasException())
                return 0;
            return clampTo<float>(result.releaseReturnValue());
        },
        [&](const typename SizeType::Calc& calc) -> float {
            auto viewportSize = this->viewportSize().value_or(FloatSize { });
            return Style::evaluate<float>(calc, dimensionForLengthMode(lengthMode, viewportSize), usedZoom);
        },
        [&](const auto&) -> float {
            return 0;
        }
    );
}

float SVGLengthContext::valueForLength(const Style::PreferredSize& size, Style::ZoomFactor usedZoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, usedZoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGCenterCoordinateComponent& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGCoordinateComponent& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGRadius& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGRadiusComponent& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGStrokeDasharrayValue& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::SVGStrokeDashoffset& size, Style::ZoomFactor zoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, zoom, lengthMode);
}

float SVGLengthContext::valueForLength(const Style::StrokeWidth& size, Style::ZoomFactor usedZoom, SVGLengthMode lengthMode)
{
    return valueForSizeType(size, usedZoom, lengthMode);
}

float SVGLengthContext::computeNonCalcLength(float inputValue, CSS::LengthUnit unit) const
{
    if (!conversionToCanonicalUnitRequiresConversionData(unit))
        return clampTo<float>(Style::resolveLength(inputValue, unit, NoConversionDataRequiredToken { }));

    auto conversionData = cssConversionData();
    if (!conversionData) {
        // No associated element: fall back to initialFontSizePx for font-relative units.
        if (!m_context && CSS::isFontRelativeLength(unit))
            return inputValue * initialFontSizePx;

        return 0.0f;
    }

    return clampTo<float>(Style::resolveLength(inputValue, unit, *conversionData));
}

ExceptionOr<float> SVGLengthContext::resolveValueToUserUnits(float value, const CSS::LengthPercentageUnit& targetUnit, SVGLengthMode lengthMode) const
{
    switch (targetUnit) {
    case CSS::LengthPercentageUnit::Percentage: {
        auto result = convertValueFromPercentageToUserUnits(value / 100.0, lengthMode);
        if (result.hasException())
            return result.releaseException();
        return clampTo<float>(result.releaseReturnValue());
    }

    case CSS::LengthPercentageUnit::Ex:
        // FIXME: Legacy quirk. Using the resolveLength conversion here causes test failures
        // (e.g. coords-units-03-b.svg drifting from 150 > ~139). Needs deeper investigation before unifying.
        return convertValueFromEXSToUserUnits(value);

    default: {
        auto cssUnit = toCSSUnitType(targetUnit);
        auto lengthUnit = CSS::toLengthUnit(cssUnit);

        if (!lengthUnit)
            return Exception { ExceptionCode::NotSupportedError };

        return computeNonCalcLength(value, *lengthUnit);
    }
    }
}

float SVGLengthContext::evaluateCalcValue(const CSS::LengthPercentage<>& length, std::optional<SVGLengthMode> percentageLengthMode) const
{
    ASSERT(!length.raw());

    auto styleLength = [&] -> std::optional<Style::LengthPercentage<>> {
        if (auto conversionData = cssConversionData())
            return Style::toStyle(length, *conversionData);
        // Without a style, only calc() made of absolute units can be resolved.
        if (!CSS::requiresConversionData(length))
            return Style::toStyle(length, NoConversionDataRequiredToken { });
        return std::nullopt;
    }();
    if (!styleLength)
        return 0.0f;

    // Only look up the viewport when there is a percentage to resolve, as for plain values.
    // The outermost <svg> asks for its own width while computing its viewport.
    if (styleLength->isFixed())
        return Style::evaluate<float>(*styleLength, 0.0f, Style::ZoomFactor::none());

    // In objectBoundingBox units the whole box is 1, so 100% is 1, as in valueAsPercentage().
    float percentageBasis = 1;
    if (percentageLengthMode) {
        // Same percentage basis as convertValueFromPercentageToUserUnits(): the viewport, or 100 without an associated element.
        percentageBasis = 0;
        if (auto viewportSize = this->viewportSize())
            percentageBasis = dimensionForLengthMode(*percentageLengthMode, *viewportSize);
        else if (!m_context)
            percentageBasis = 100;
    }

    return Style::evaluate<float>(*styleLength, percentageBasis, Style::ZoomFactor::none());
}

float SVGLengthContext::resolveCalcValueToUserUnits(const CSS::LengthPercentage<>& length, SVGLengthMode lengthMode) const
{
    return evaluateCalcValue(length, lengthMode);
}

float SVGLengthContext::resolveCalcValueInObjectBoundingBoxUnits(const CSS::LengthPercentage<>& length) const
{
    return evaluateCalcValue(length, std::nullopt);
}

ExceptionOr<CSS::LengthPercentage<>> SVGLengthContext::resolveValueFromUserUnits(float value, const CSS::LengthPercentageUnit& targetUnit, SVGLengthMode lengthMode) const
{
    switch (targetUnit) {
    case CSS::LengthPercentageUnit::Percentage: {
        auto percent = convertValueFromUserUnitsToPercentage(value, lengthMode);
        if (percent.hasException())
            return percent.releaseException();
        return CSS::LengthPercentage<>(targetUnit, percent.releaseReturnValue());
    }

    case CSS::LengthPercentageUnit::Ex: {
        auto exVal = convertValueFromUserUnitsToEXS(value);
        if (exVal.hasException())
            return exVal.releaseException();
        return CSS::LengthPercentage<>(targetUnit, exVal.releaseReturnValue());
    }

    default: {
        auto cssUnit = toCSSUnitType(targetUnit);
        auto lengthUnit = CSS::toLengthUnit(cssUnit);

        if (!lengthUnit)
            return Exception { ExceptionCode::NotSupportedError };

        auto pxPerUnit = computeNonCalcLength(1.0, *lengthUnit);
        if (!pxPerUnit)
            return Exception { ExceptionCode::NotSupportedError };

        return CSS::LengthPercentage<>(targetUnit, value / pxPerUnit);
    }
    }
}

ExceptionOr<float> SVGLengthContext::convertValueFromUserUnitsToPercentage(float value, SVGLengthMode lengthMode) const
{
    auto viewportSize = this->viewportSize();
    if (!viewportSize) {
        // No associated element: percentage basis is 100 per SVG2 spec.
        if (m_context)
            return Exception { ExceptionCode::NotSupportedError };
        return value;
    }

    if (auto divisor = dimensionForLengthMode(lengthMode, *viewportSize))
        return clampTo<float>(static_cast<double>(value) / divisor * 100);

    return value;
}

ExceptionOr<double> SVGLengthContext::convertValueFromPercentageToUserUnits(double value, SVGLengthMode lengthMode) const
{
    auto viewportSize = this->viewportSize();
    if (!viewportSize) {
        // No associated element: percentage basis is 100 per SVG2 spec.
        if (m_context)
            return Exception { ExceptionCode::NotSupportedError };
        return value * 100;
    }

    return convertValueFromPercentageToUserUnits(value, lengthMode, *viewportSize);
}

double SVGLengthContext::convertValueFromPercentageToUserUnits(double value, SVGLengthMode lengthMode, FloatSize viewportSize)
{
    return value * dimensionForLengthMode(lengthMode, viewportSize);
}

NODELETE static inline const Style::ComputedStyle* renderStyleForLengthResolving(const SVGElement* context)
{
    if (!context)
        return nullptr;

    const ContainerNode* currentContext = context;
    do {
        if (currentContext->renderer())
            return &currentContext->renderer()->style();
        currentContext = currentContext->parentNode();
    } while (currentContext);

    return nullptr;
}

NODELETE static inline const Style::ComputedStyle* rootRenderStyleForLengthResolving(const SVGElement* svgElement)
{
    if (!svgElement)
        return nullptr;

    auto* rootElement = svgElement->document().documentElement();
    if (!rootElement || !rootElement->renderer())
        return nullptr;

    return &rootElement->renderer()->style();
}

std::optional<CSSToLengthConversionData> SVGLengthContext::cssConversionData() const
{
    RefPtr element = m_context.get();
    if (!element)
        return std::nullopt;

    CheckedPtr currentStyle = renderStyleForLengthResolving(element.get());
    if (!currentStyle)
        return std::nullopt;

    CheckedPtr rootStyle = rootRenderStyleForLengthResolving(element.get());

    CheckedPtr<const Style::ComputedStyle> parentStyle;
    if (CheckedPtr renderer = element->renderer())
        parentStyle = renderer->parentStyle();

    return CSSToLengthConversionData {
        *currentStyle,
        rootStyle,
        parentStyle,
        protect(element->document().renderView()),
        element.get(),
    };
}

ExceptionOr<float> SVGLengthContext::convertValueFromUserUnitsToEXS(float value) const
{
    CheckedPtr style = renderStyleForLengthResolving(m_context.get());
    if (!style) {
        // No associated element: x-height falls back to 0.5em per CSS Values spec.
        if (m_context)
            return Exception { ExceptionCode::NotSupportedError };
        constexpr float initialXHeightPx = initialFontSizePx * 0.5f;
        return value / initialXHeightPx;
    }

    float xHeight = style->metricsOfPrimaryFont().xHeight().value_or(0);
    if (!xHeight)
        return Exception { ExceptionCode::NotSupportedError };

    return value / xHeight;
}

ExceptionOr<float> SVGLengthContext::convertValueFromEXSToUserUnits(float value) const
{
    CheckedPtr style = renderStyleForLengthResolving(m_context.get());
    if (!style) {
        // No associated element: x-height falls back to 0.5em per CSS Values spec.
        if (m_context)
            return Exception { ExceptionCode::NotSupportedError };
        constexpr float initialXHeightPx = initialFontSizePx * 0.5f;
        return value * initialXHeightPx;
    }

    return value * style->metricsOfPrimaryFont().xHeight().value_or(0);
}

std::optional<FloatSize> SVGLengthContext::viewportSize() const
{
    if (!m_context)
        return m_viewportSize;

    if (!m_viewportSize)
        m_viewportSize = computeViewportSize();
    
    return m_viewportSize;
}

std::optional<FloatSize> SVGLengthContext::computeViewportSize() const
{
    using ViewportElementType = SVGElement::ViewportElementType;

    ASSERT(m_context);

    // Root <svg> element lengths are resolved against the top level viewport,
    // however excluding 'zoom' induced scaling. Length within the <svg> subtree
    // shall be resolved against the 'vanilla' viewport size, excluding zoom, because
    // the (anonymous) RenderSVGViewportContainer (first and only child of RenderSVGRoot)
    // applies zooming/panning for the whole SVG subtree as affine transform. Therefore
    // any length within the SVG subtree needs to exclude the 'zoom' information.
    if (m_context->isOutermostSVGSVGElement())
        return protect(downcast<SVGSVGElement>(*m_context))->currentViewportSizeExcludingZoom();

    // Take size from nearest SVGSVGElement, skipping over <symbol> elements.
    RefPtr svg = dynamicDowncast<SVGSVGElement>(m_context->viewportElement(ViewportElementType::SVGSVGOnly));
    if (!svg)
        return std::nullopt;

    return svg->viewportSizeForLengthResolution();
}

}
