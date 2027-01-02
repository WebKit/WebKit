/*
 * Copyright (C) 2009 Dirk Schulze <krit@webkit.org>
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2013 Google Inc. All rights reserved.
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
#include "SVGFilterRenderer.h"

#include "ElementChildIteratorInlines.h"
#include "FilterImage.h"
#include "FilterResults.h"
#include "GeometryUtilities.h"
#include "GraphicsContext.h"
#include "Logging.h"
#include "SVGElementTypeHelpers.h"
#include "SVGFEBlendElement.h"
#include "SVGFEColorMatrixElement.h"
#include "SVGFEComponentTransferElement.h"
#include "SVGFEImageElement.h"
#include "SVGFETurbulenceElement.h"
#include "SVGFilterEffectGraph.h"
#include "SVGFilterElement.h"
#include "SVGFilterPrimitiveGraph.h"
#include "SVGFilterPrimitiveStandardAttributes.h"
#include <numbers>

namespace WebCore {

static constexpr unsigned maxCountChildNodes = 200;

RefPtr<SVGFilterRenderer> SVGFilterRenderer::create(SVGElement *contextElement, SVGFilterElement& filterElement, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
{
    Ref filter = adoptRef(*new SVGFilterRenderer(geometry, filterElement.primitiveUnits(), renderingOptions, renderingResourceIdentifier));

    auto result = buildExpression(contextElement, filterElement, filter, destinationContext);
    if (!result)
        return nullptr;

    auto& expression = std::get<SVGFilterExpression>(*result);
    auto& effects = std::get<FilterEffectVector>(*result);

    ASSERT(!expression.isEmpty());
    ASSERT(!effects.isEmpty());
    filter->setExpression(WTF::move(expression));
    filter->setEffects(WTF::move(effects));

    filter->setFilterRenderingModes(preferredRenderingModes);

    LOG_WITH_STREAM(Filters, stream << "SVGFilterRenderer::create - rendering modes " << filter->filterRenderingModes());
    return filter;
}

Ref<SVGFilterRenderer> SVGFilterRenderer::create(SVGUnitTypes::SVGUnitType primitiveUnits, SVGFilterExpression&& expression, FilterEffectVector&& effects, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
{
    Ref filter = adoptRef(*new SVGFilterRenderer(geometry, primitiveUnits, WTF::move(expression), WTF::move(effects), renderingOptions, renderingResourceIdentifier));
    // Setting filter rendering modes cannot be moved to the constructor because it ends up
    // calling supportedFilterRenderingModes() which is a virtual function.
    filter->setFilterRenderingModes(preferredRenderingModes);
    return filter;
}

SVGFilterRenderer::SVGFilterRenderer(const FilterGeometry& geometry, SVGUnitTypes::SVGUnitType primitiveUnits, OptionSet<FilterRenderingOption> renderingOptions, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
    : Filter(Filter::Type::SVGFilterRenderer, geometry, renderingOptions, renderingResourceIdentifier)
    , m_primitiveUnits(primitiveUnits)
{
}

SVGFilterRenderer::SVGFilterRenderer(const FilterGeometry& geometry, SVGUnitTypes::SVGUnitType primitiveUnits, SVGFilterExpression&& expression, FilterEffectVector&& effects, OptionSet<FilterRenderingOption> renderingOptions, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
    : Filter(Filter::Type::SVGFilterRenderer, geometry, renderingOptions, renderingResourceIdentifier)
    , m_primitiveUnits(primitiveUnits)
    , m_expression(WTF::move(expression))
    , m_effects(WTF::move(effects))
{
}

static std::optional<std::tuple<SVGFilterEffectGraph, FilterEffectGeometryMap>> buildFilterEffectGraph(SVGElement *contextElement, SVGFilterElement& filterElement, const SVGFilterRenderer& filter, const GraphicsContext& destinationContext)
{
    if (filterElement.countChildNodes() > maxCountChildNodes)
        return std::nullopt;

#if USE(CAIRO)
    const auto colorSpace = filterElement.colorInterpolation() == ColorInterpolation::LinearRGB ? ColorSpace::LinearSRGB() : ColorSpace::SRGB();
#else
    const auto colorSpace = ColorSpace::SRGB();
#endif

    SVGFilterEffectGraph graph(SourceGraphic::create(colorSpace), SourceAlpha::create(colorSpace));
    FilterEffectGeometryMap effectGeometryMap;

    for (Ref effectElement : childrenOfType<SVGFilterPrimitiveStandardAttributes>(filterElement)) {
        auto inputs = graph.getNamedNodes(effectElement->filterEffectInputsNames());
        if (!inputs)
            return std::nullopt;

        std::optional<FilterEffectGeometry> effectGeometry;
        if (auto flags = effectElement->effectGeometryFlags()) {
            auto effectBoundaries = SVGLengthContext::resolveRectangle(contextElement, effectElement.get(), filter.primitiveUnits(), filter.referenceBox());
            // For primitiveUnits=userSpaceOnUse, resolveRectangle ignores viewport.location and
            // returns coordinates in raw user space. Translate into the inner filter's
            // coordinate system. Zero for SVG-element-applied filters (rendering happens in
            // user space); equals the box origin for CSS-referenced filters on HTML elements.
            if (filter.primitiveUnits() == SVGUnitTypes::SVG_UNIT_TYPE_USERSPACEONUSE)
                effectBoundaries.move(toFloatSize(filter.userSpaceOffset()));
            effectGeometry = FilterEffectGeometry(effectBoundaries, flags);
        }

        FilterEffectPlacement placement;
        if (effectElement->effectDependsOnPlacement()) {
            ASSERT(inputs->isEmpty());
            placement = { effectGeometry ? effectGeometry->primitiveSubregion(filter.filterRegion()) : filter.filterRegion(), filter.filterRegion(), filter.filterScale() };
        }

        auto effect = effectElement->filterEffect(*inputs, destinationContext, placement);
        if (!effect)
            return std::nullopt;

        if (effectGeometry)
            effectGeometryMap.add(*effect, *effectGeometry);

        if (effectElement->colorInterpolation() == ColorInterpolation::LinearRGB)
            effect->setOperatingColorSpace(ColorSpace::LinearSRGB());

        graph.addNamedNode(AtomString { effectElement->result() }, { *effect });
        graph.setNodeInputs(*effect, WTF::move(*inputs));
    }

    return { { WTF::move(graph), WTF::move(effectGeometryMap) } };
}

std::optional<std::tuple<SVGFilterExpression, FilterEffectVector>> SVGFilterRenderer::buildExpression(SVGElement *contextElement, SVGFilterElement& filterElement, const SVGFilterRenderer& filter, const GraphicsContext& destinationContext)
{
    auto result = buildFilterEffectGraph(contextElement, filterElement, filter, destinationContext);
    if (!result)
        return std::nullopt;

    auto& graph = std::get<SVGFilterEffectGraph>(*result);
    auto& effectGeometryMap = std::get<FilterEffectGeometryMap>(*result);

    auto effectGeometry = [&](FilterEffect& effect) -> std::optional<FilterEffectGeometry> {
        auto it = effectGeometryMap.find(effect);
        if (it != effectGeometryMap.end())
            return it->value;
        return std::nullopt;
    };

    SVGFilterExpression expression;
    auto effects = graph.nodes();

    bool success = graph.visit([&](FilterEffect& effect, unsigned level) {
        auto index = effects.findIf([&](auto& item) {
            return item.ptr() == &effect;
        });
        ASSERT(index != notFound);
        expression.append({ static_cast<unsigned>(index), level, effectGeometry(effect) });
    });

    if (!success)
        return std::nullopt;

    expression.reverse();
    expression.shrinkToFit();
    return { { WTF::move(expression), WTF::move(effects) } };
}

static std::optional<SVGFilterPrimitiveGraph> buildFilterPrimitiveGraph(SVGFilterElement& filterElement)
{
    auto countChildNodes = filterElement.countChildNodes();
    if (!countChildNodes || countChildNodes > maxCountChildNodes)
        return std::nullopt;

    SVGFilterPrimitiveGraph graph;

    for (Ref effectElement : childrenOfType<SVGFilterPrimitiveStandardAttributes>(filterElement)) {
        // We should not be strict about not finding the input primitives here because SourceGraphic and SourceAlpha do not have primitives.
        auto inputs = graph.getNamedNodes(effectElement->filterEffectInputsNames()).value_or(SVGFilterPrimitiveGraph::NodeVector());
        graph.addNamedNode(AtomString { effectElement->result() }, effectElement.copyRef());
        graph.setNodeInputs(effectElement, WTF::move(inputs));
    }

    return graph;
}

bool SVGFilterRenderer::isIdentity(SVGFilterElement& filterElement)
{
    auto graph = buildFilterPrimitiveGraph(filterElement);
    if (!graph)
        return false;

    bool isIdentity = true;
    graph->visit([&](SVGFilterPrimitiveStandardAttributes& primitive, unsigned) {
        if (!primitive.isIdentity())
            isIdentity = false;
    });

    return isIdentity;
}

bool SVGFilterRenderer::hasFEImageTaintingOrigin(SVGFilterElement& filterElement, SecurityOrigin& origin)
{
    auto graph = buildFilterPrimitiveGraph(filterElement);
    if (!graph)
        return false;

    bool hasFEImageTaintingOrigin = false;
    graph->visit([&](SVGFilterPrimitiveStandardAttributes& primitive, unsigned) {
        if (RefPtr feImage = dynamicDowncast<SVGFEImageElement>(primitive)) {
            if (!feImage->isOriginClean(origin))
                hasFEImageTaintingOrigin = true;
        }
    });

    return hasFEImageTaintingOrigin;
}

#if ENABLE(ACCELERATED_REFERENCE_FILTERS)
static bool canAcceleratePrimitive(const SVGFilterPrimitiveStandardAttributes& primitive)
{
    if (is<SVGFEComponentTransferElement>(primitive) || is<SVGFETurbulenceElement>(primitive))
        return true;

    // FEBlendCoreImageApplier doesn't crop its result to the primitive subregion.
    if (RefPtr blend = dynamicDowncast<SVGFEBlendElement>(primitive))
        return blend->mode() == BlendMode::Normal && blend->effectGeometryFlags().isEmpty();

    if (RefPtr colorMatrix = dynamicDowncast<SVGFEColorMatrixElement>(primitive))
        return colorMatrix->type() == ColorMatrixType::FECOLORMATRIX_TYPE_SATURATE;

    return false;
}

std::optional<ColorSpace> SVGFilterRenderer::acceleratedColorSpace(SVGFilterElement& filterElement)
{
    auto graph = buildFilterPrimitiveGraph(filterElement);
    if (!graph)
        return std::nullopt;

    std::optional<ColorSpace> commonColorSpace;
    bool canAccelerate = true;

    bool success = graph->visit([&](SVGFilterPrimitiveStandardAttributes& primitive, unsigned) {
        auto colorSpace = primitive.colorInterpolation() == ColorInterpolation::LinearRGB ? ColorSpace::LinearSRGB() : ColorSpace::SRGB();

        if (!canAcceleratePrimitive(primitive) || (commonColorSpace && *commonColorSpace != colorSpace))
            canAccelerate = false;

        commonColorSpace = colorSpace;
    });

    if (!success || !canAccelerate)
        return std::nullopt;

    return commonColorSpace;
}
#endif

IntOutsets SVGFilterRenderer::calculateOutsets(SVGFilterElement& filterElement, const FloatRect& targetBoundingBox)
{
    auto graph = buildFilterPrimitiveGraph(filterElement);
    if (!graph)
        return { };

    Vector<std::pair<IntOutsets, unsigned>> outsetsStack;

    // Remove the outsets of the last level and return their maximum.
    auto lastLevelOutsets([](auto& outsetsStack) -> IntOutsets {
        IntOutsets lastLevelOutsets;
        for (unsigned lastLevel = outsetsStack.last().second; lastLevel == outsetsStack.last().second; outsetsStack.takeLast())
            lastLevelOutsets = max(lastLevelOutsets, outsetsStack.last().first);
        return lastLevelOutsets;
    });

    bool result = graph->visit([&](SVGFilterPrimitiveStandardAttributes& primitive, unsigned level) {
        auto primitiveOutsets = primitive.outsets(targetBoundingBox, filterElement.primitiveUnits());
        unsigned lastLevel = outsetsStack.isEmpty() ? 0 : outsetsStack.last().second;

        // Expand the last outsets of this level with the maximum of the outsets of its children.
        if (level < lastLevel) {
            auto childrenOutsets = lastLevelOutsets(outsetsStack);
            outsetsStack.last().first += childrenOutsets;
        }

        outsetsStack.append(std::make_pair(primitiveOutsets, level));
    });

    if (!result)
        return IntOutsets();

    ASSERT(!outsetsStack.isEmpty());

    // Calculate the whole filter outsets by going back to the lastNode of the graph.
    while (outsetsStack.size() > 1) {
        auto childrenOutsets = lastLevelOutsets(outsetsStack);
        outsetsStack.last().first += childrenOutsets;
    }

    return outsetsStack.takeLast().first;
}

FloatSize SVGFilterRenderer::calculateResolvedSize(const FloatSize& size, const FloatRect& targetBoundingBox, SVGUnitTypes::SVGUnitType primitiveUnits)
{
    return primitiveUnits == SVGUnitTypes::SVG_UNIT_TYPE_OBJECTBOUNDINGBOX ? size * targetBoundingBox.size() : size;
}

FloatSize SVGFilterRenderer::resolvedSize(const FloatSize& size) const
{
    return calculateResolvedSize(size, referenceBox(), m_primitiveUnits);
}

FloatPoint3D SVGFilterRenderer::resolvedPoint3D(const FloatPoint3D& point) const
{
    if (m_primitiveUnits != SVGUnitTypes::SVG_UNIT_TYPE_OBJECTBOUNDINGBOX) {
        // User space coordinates are relative to the origin of the reference box for CSS boxes (see FilterGeometry::userSpaceOffset).
        auto offset = userSpaceOffset();
        return { point.x() + offset.x(), point.y() + offset.y(), point.z() };
    }

    auto referenceBox = this->referenceBox();
    FloatPoint3D resolvedPoint;
    resolvedPoint.setX(referenceBox.x() + point.x() * referenceBox.width());
    resolvedPoint.setY(referenceBox.y() + point.y() * referenceBox.height());

    // https://www.w3.org/TR/SVG/filters.html#fePointLightZAttribute and https://www.w3.org/TR/SVG/coords.html#Units_viewport_percentage
    resolvedPoint.setZ(point.z() * euclidianDistance(referenceBox.minXMinYCorner(), referenceBox.maxXMaxYCorner()) / std::numbers::sqrt2_v<float>);

    return resolvedPoint;
}

OptionSet<FilterRenderingMode> SVGFilterRenderer::supportedFilterRenderingModes(OptionSet<FilterRenderingMode> preferredFilterRenderingModes) const
{
    ASSERT(!m_expression.isEmpty());
    ASSERT(isValidSVGFilterExpression(m_expression, m_effects));

    Vector<OptionSet<FilterRenderingMode>> stack;

    for (auto& term : m_expression) {
        Ref effect = m_effects[term.index];

        OptionSet<FilterRenderingMode> effectModes = preferredFilterRenderingModes;

        // FIXME: rdar://193025821 CoreGraphics filters should be able to operate in the linearSRGB color space.
        if (effect->operatingColorSpace() != ColorSpace::SRGB())
            effectModes.remove(FilterRenderingMode::GraphicsContext);

        for (unsigned i = 0; i < effect->numberOfEffectInputs(); ++i)
            effectModes = effectModes & stack.takeLast();

        effectModes = effect->supportedFilterRenderingModes(effectModes);

#if !LOG_DISABLED
        if (preferredFilterRenderingModes.contains(FilterRenderingMode::Accelerated) && !effectModes.contains(FilterRenderingMode::Accelerated))
            LOG_WITH_STREAM(Filters, stream << "SVGFilterRenderer::supportedFilterRenderingModes: accelerated rendering not supported by " << effect.get());
#endif

        stack.append(effectModes);
    }

    ASSERT(stack.size() == 1);
    ASSERT(stack.last());
    return stack.takeLast();
}

bool SVGFilterRenderer::renderingTaintsOrigin() const
{
    for (Ref effect : m_effects) {
        if (effect->renderingTaintsOrigin())
            return true;
    }
    return false;
}

FilterEffectVector SVGFilterRenderer::effectsOfType(FilterFunction::Type filterType) const
{
    FilterEffectVector effects;

    for (auto& effect : m_effects) {
        if (effect->filterType() == filterType)
            effects.append(effect);
    }

    return effects;
}

FilterResults& SVGFilterRenderer::ensureResults(NOESCAPE const FilterResultsCreator& resultsCreator)
{
    if (!m_results)
        lazyInitialize(m_results, resultsCreator());
    return *m_results;
}

void SVGFilterRenderer::clearEffectResult(FilterEffect& effect)
{
    if (m_results)
        m_results->clearEffectResult(effect);
}

void SVGFilterRenderer::mergeEffects(const FilterEffectVector& effects)
{
    ASSERT(m_effects.size() == effects.size());

    for (unsigned index = 0; index < m_effects.size(); ++index) {
        if (arePointingToEqualData(m_effects[index], effects[index]))
            continue;

        clearEffectResult(protect(m_effects[index]));
        m_effects[index] = effects[index];
    }
}

RefPtr<FilterImage> SVGFilterRenderer::apply(const Filter&, FilterImage& sourceImage, FilterResults& results)
{
    if (areEssentiallyEqual(sourceImage.primitiveSubregion(), filterRegion()))
        return apply(&sourceImage, results);

    // Per the SVG spec, standard inputs (SourceGraphic, SourceAlpha, etc.) use
    // the filter region as their default primitive subregion. The source image
    // may come from an outer CSSFilterRenderer whose filter region differs from
    // this SVG filter's region. Re-tag the source's primitive subregion to
    // match the SVG filter region so downstream effects aren't incorrectly clipped.
    if (RefPtr input = FilterImage::create(filterRegion(), sourceImage, results.allocator()))
        return apply(input.get(), results);

    return nullptr;
}

RefPtr<FilterImage> SVGFilterRenderer::apply(FilterImage* sourceImage, FilterResults& results)
{
    ASSERT(!m_expression.isEmpty());
    ASSERT(filterRenderingModes().contains(FilterRenderingMode::Software));
    ASSERT(isValidSVGFilterExpression(m_expression, m_effects));

    LOG_WITH_STREAM(Filters, stream << "\nSVGFilterRenderer " << this << " apply - filterRegion " << filterRegion() << " scale " << filterScale());

    FilterImageVector stack;

    for (auto& term : m_expression) {
        Ref effect = m_effects[term.index];
        auto& geometry = term.geometry;

        if (effect->filterType() == FilterEffect::Type::SourceGraphic) {
            if (RefPtr result = results.effectResult(effect)) {
                stack.append(result.releaseNonNull());
                continue;
            }

            if (!sourceImage)
                return nullptr;

            // Add sourceImage as an input to the SourceGraphic.
            stack.append(protect(*sourceImage));
        }

        // Need to remove the inputs here in case the effect already has a result.
        auto inputs = effect->takeImageInputs(stack);

        auto result = effect->apply(*this, inputs, results, geometry);
        if (!result)
            return nullptr;

        stack.append(result.releaseNonNull());
    }

    ASSERT(stack.size() == 1);
    return stack.takeLast();
}

bool SVGFilterRenderer::isValidSVGFilterExpression(const SVGFilterExpression& expression, const FilterEffectVector& effects)
{
    if (expression.isEmpty() || effects.isEmpty())
        return false;

    unsigned depth = 0;

    for (auto& term : expression) {
        if (term.index >= effects.size())
            return false;

        auto& effect = effects[term.index];
        auto numberOfEffectInputs = protect(effect)->numberOfEffectInputs();

        // This stimulates popping the inputs from the stack.
        if (depth < numberOfEffectInputs)
            return false;
        depth -= numberOfEffectInputs;

        // This simulates pushing the result into the stack.
        ++depth;
    }

    return depth == 1;
}

FilterStyleVector SVGFilterRenderer::createFilterStyles(GraphicsContext& context, const Filter&, const FilterStyle& sourceStyle) const
{
    return createFilterStyles(context, sourceStyle);
}

FilterStyleVector SVGFilterRenderer::createFilterStyles(GraphicsContext& context, const FilterStyle& sourceStyle) const
{
    ASSERT(!m_expression.isEmpty());
    ASSERT(filterRenderingModes().contains(FilterRenderingMode::GraphicsContext));

    FilterStyleVector styles;
    FilterStyle lastStyle = sourceStyle;

    for (auto& term : m_expression) {
        auto& effect = m_effects[term.index];
        auto& geometry = term.geometry;

        if (effect->filterType() == FilterEffect::Type::SourceGraphic)
            continue;

        ASSERT(effect->numberOfImageInputs() == 1);
        auto style = protect(effect)->createFilterStyle(context, *this, lastStyle, geometry);

        lastStyle = style;
        styles.append(style);
    }

    return styles;
}

TextStream& SVGFilterRenderer::externalRepresentation(TextStream& ts, FilterRepresentation representation) const
{
    for (auto it = m_expression.rbegin(), end = m_expression.rend(); it != end; ++it) {
        auto& term = *it;
        auto& effect = m_effects[term.index];

        // SourceAlpha is a built-in effect. No need to say SourceGraphic is its input.
        if (effect->filterType() == FilterEffect::Type::SourceAlpha)
            ++it;

        TextStream::IndentScope indentScope(ts, term.level);
        protect(effect)->externalRepresentation(ts, representation);
    }

    return ts;
}

} // namespace WebCore
