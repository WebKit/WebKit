/*
 * Copyright (C) 2011-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Google Inc. All rights reserved.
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

#include "config.h"
#include "CSSFilterRenderer.h"

#include "Logging.h"
#include "ReferencedSVGResources.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "SVGFilterElement.h"
#include "SVGFilterRenderer.h"
#include "SourceGraphic.h"
#include "StyleFilter.h"
#include "StylePrimitiveNumericTypes+Logging.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSSFilterRenderer);

RefPtr<CSSFilterRenderer> CSSFilterRenderer::create(RenderElement& renderer, const Style::Filter& filter, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    return create(&renderer, protect(renderer.style()), filter, geometry, preferredRenderingModes, renderingOptions, destinationContext);
}

RefPtr<CSSFilterRenderer> CSSFilterRenderer::create(const Style::ComputedStyle& style, const Style::Filter& filter, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    return create(nullptr, style, filter, geometry, preferredRenderingModes, renderingOptions, destinationContext);
}

RefPtr<CSSFilterRenderer> CSSFilterRenderer::create(RenderElement* renderer, const Style::ComputedStyle& style, const Style::Filter& filter, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    bool hasFilterThatMovesPixels = filter.hasFilterThatMovesPixels();
    bool hasFilterThatShouldBeRestrictedBySecurityOrigin = filter.hasFilterThatShouldBeRestrictedBySecurityOrigin();

    Ref filterRenderer = adoptRef(*new CSSFilterRenderer(geometry, renderingOptions, hasFilterThatMovesPixels, hasFilterThatShouldBeRestrictedBySecurityOrigin));

    if (!filterRenderer->buildFilterFunctions(renderer, style, filter, preferredRenderingModes, renderingOptions, destinationContext)) {
        LOG_WITH_STREAM(Filters, stream << "CSSFilterRenderer::create: failed to build filters " << filter);
        return nullptr;
    }

    if (renderingOptions.contains(FilterRenderingOption::ApplyToSVGRenderer))
        filterRenderer->expandFilterRegionForSVGReferences();

    filterRenderer->computeEnclosingFilterRegion();
    filterRenderer->setFilterRenderingModes(preferredRenderingModes);

    LOG_WITH_STREAM(Filters, stream << "CSSFilterRenderer::create built filter " << filterRenderer.get() << " for " << filter << " supported rendering mode(s) " << filterRenderer->filterRenderingModes());

    return filterRenderer;
}

Ref<CSSFilterRenderer> CSSFilterRenderer::create(Vector<Ref<FilterFunction>>&& functions, const FilterGeometry& geometry, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions)
{
    Ref filter = adoptRef(*new CSSFilterRenderer(WTF::move(functions), geometry, renderingOptions));
    // Setting filter rendering modes cannot be moved to the constructor because it ends up
    // calling supportedFilterRenderingModes() which is a virtual function.
    filter->setFilterRenderingModes(preferredRenderingModes);
    filter->computeEnclosingFilterRegion();
    return filter;
}

CSSFilterRenderer::CSSFilterRenderer(const FilterGeometry& geometry, OptionSet<FilterRenderingOption> renderingOptions, bool hasFilterThatMovesPixels, bool hasFilterThatShouldBeRestrictedBySecurityOrigin)
    : Filter(Filter::Type::CSSFilterRenderer, geometry, renderingOptions)
    , m_hasFilterThatMovesPixels(hasFilterThatMovesPixels)
    , m_hasFilterThatShouldBeRestrictedBySecurityOrigin(hasFilterThatShouldBeRestrictedBySecurityOrigin)
{
}

CSSFilterRenderer::CSSFilterRenderer(Vector<Ref<FilterFunction>>&& functions, const FilterGeometry& geometry, OptionSet<FilterRenderingOption> renderingOptions)
    : Filter(Type::CSSFilterRenderer, geometry, renderingOptions)
    , m_functions(WTF::move(functions))
{
    clampFilterRegionIfNeeded();
}

static RefPtr<SVGFilterElement> referenceFilterElement(const Style::FilterReference& filterReference, const RenderElement& renderer)
{
    RefPtr filterElement = ReferencedSVGResources::referencedFilterElement(protect(renderer.treeScopeForSVGReferences()), filterReference);

    if (!filterElement) {
        LOG_WITH_STREAM(Filters, stream << " buildReferenceFilter: failed to find filter renderer, adding pending resource " << filterReference.url);
        // Although we did not find the referenced filter, it might exist later in the document.
        // FIXME: This skips anonymous RenderObjects. <https://webkit.org/b/131085>
        // FIXME: Unclear if this does anything.
        return nullptr;
    }

    return filterElement;
}

static bool isIdentityReferenceFilter(const Style::FilterReference& filterReference, const RenderElement& renderer)
{
    RefPtr filterElement = referenceFilterElement(filterReference, renderer);
    if (!filterElement)
        return false;

    return SVGFilterRenderer::isIdentity(*filterElement);
}

static bool hasFEImageTaintingOriginReferenceFilter(const Style::FilterReference& filterReference, const RenderElement& renderer, SecurityOrigin& origin)
{
    RefPtr filterElement = referenceFilterElement(filterReference, renderer);
    if (!filterElement)
        return false;

    return SVGFilterRenderer::hasFEImageTaintingOrigin(*filterElement, origin);
}

#if ENABLE(ACCELERATED_REFERENCE_FILTERS)
static std::optional<ColorSpace> acceleratedColorSpaceForReferenceFilter(const Style::FilterReference& filterReference, const RenderElement& renderer)
{
    RefPtr filterElement = referenceFilterElement(filterReference, renderer);
    if (!filterElement)
        return std::nullopt;

    return SVGFilterRenderer::acceleratedColorSpace(*filterElement);
}
#endif

static IntOutsets calculateReferenceFilterOutsets(const Style::FilterReference& filterReference, const RenderElement& renderer, const FloatRect& targetBoundingBox)
{
    RefPtr filterElement = referenceFilterElement(filterReference, renderer);
    if (!filterElement)
        return { };

    return SVGFilterRenderer::calculateOutsets(*filterElement, targetBoundingBox);
}

static RefPtr<SVGFilterRenderer> createReferenceFilter(const CSSFilterRenderer& filter, const Style::FilterReference& filterReference, RenderElement* renderer, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    // Reference filters need the element they are applied to.
    if (!renderer)
        return nullptr;

    RefPtr filterElement = referenceFilterElement(filterReference, *renderer);
    if (!filterElement)
        return nullptr;

    RefPtr contextElement = dynamicDowncast<SVGElement>(renderer->element());

    auto geometry = filter.geometry();
    auto referenceBox = geometry.referenceBox;

    // Resolve filter x/y/w/h per filterUnits, producing a filterRegion in painting coords.
    // The reference box is the border box for both filterUnits values.
    // https://github.com/w3c/csswg-drafts/issues/13964
    if (filterElement->filterUnits() == SVGUnitTypes::SVG_UNIT_TYPE_OBJECTBOUNDINGBOX)
        geometry.filterRegion = SVGLengthContext::resolveRectangle(contextElement.get(), *filterElement, filterElement->filterUnits(), referenceBox);
    else {
        geometry.filterRegion = SVGLengthContext::resolveRectangle(contextElement.get(), *filterElement, filterElement->filterUnits(), FloatRect({ }, referenceBox.size()));
        geometry.filterRegion.moveBy(geometry.userSpaceOffset);
    }
    if (geometry.filterRegion.isEmpty())
        return nullptr;

    if (renderingOptions.contains(FilterRenderingOption::ApplyToSVGRenderer))
        ImageBuffer::sizeNeedsClamping(geometry.filterRegion.size(), geometry.scale);

    return SVGFilterRenderer::create(contextElement.get(), *filterElement, geometry, preferredRenderingModes, renderingOptions, destinationContext);
}

RefPtr<FilterFunction> CSSFilterRenderer::buildFilterFunction(RenderElement* renderer, const Style::ComputedStyle& style, const Style::FilterValue& filterValue, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    return WTF::switchOn(filterValue,
        [&](const Style::FilterReference& filterReference) -> RefPtr<FilterFunction> {
            return createReferenceFilter(*this, filterReference, renderer, preferredRenderingModes, renderingOptions, destinationContext);
        },
        [&](const Style::BlurFunction& blurFunction) -> RefPtr<FilterFunction> {
            return Style::evaluate<Ref<FilterEffect>>(blurFunction, style);
        },
        [&](const Style::DropShadowFunction& dropShadowFunction) -> RefPtr<FilterFunction> {
            return Style::evaluate<Ref<FilterEffect>>(dropShadowFunction, style);
        },
        []<CSSValueID C, typename T>(const FunctionNotation<C, T>& filterFunction) -> RefPtr<FilterFunction> {
            return Style::evaluate<Ref<FilterEffect>>(filterFunction);
        }
    );
}

bool CSSFilterRenderer::buildFilterFunctions(RenderElement* renderer, const Style::ComputedStyle& style, const Style::Filter& filter, OptionSet<FilterRenderingMode> preferredRenderingModes, OptionSet<FilterRenderingOption> renderingOptions, const GraphicsContext& destinationContext)
{
    for (auto& value : filter) {
        auto function = buildFilterFunction(renderer, style, value, preferredRenderingModes, renderingOptions, destinationContext);
        if (!function)
            continue;

        if (m_functions.isEmpty())
            m_functions.append(SourceGraphic::create());

        m_functions.append(function.releaseNonNull());
    }

    // If we didn't make any effects, tell our caller we are not valid.
    if (m_functions.isEmpty())
        return false;

    m_functions.shrinkToFit();
    return true;
}

FilterEffectVector CSSFilterRenderer::effectsOfType(FilterFunction::Type filterType) const
{
    FilterEffectVector effects;

    for (auto& function : m_functions) {
        if (function->filterType() == filterType) {
            effects.append({ downcast<FilterEffect>(function.get()) });
            continue;
        }

        if (RefPtr filter = dynamicDowncast<SVGFilterRenderer>(function))
            effects.appendVector(filter->effectsOfType(filterType));
    }

    return effects;
}

OptionSet<FilterRenderingMode> CSSFilterRenderer::supportedFilterRenderingModes(OptionSet<FilterRenderingMode> preferredFilterRenderingModes) const
{
    OptionSet<FilterRenderingMode> modes = allFilterRenderingModes;

    for (Ref function : m_functions)
        modes = modes & function->supportedFilterRenderingModes(preferredFilterRenderingModes);

    ASSERT(modes);
    return modes;
}

bool CSSFilterRenderer::renderingTaintsOrigin() const
{
    for (Ref function : m_functions) {
        if (function->renderingTaintsOrigin())
            return true;
    }
    return false;
}

void CSSFilterRenderer::expandFilterRegionForSVGReferences()
{
    // Each function contributes the area it paints into, and the filter region is their union.
    // A referenced <filter> brings its own region, which alone decides where it paints. The CSS
    // shorthand functions instead operate on the source graphic, so they contribute the region
    // we already have, which is based on the object bounding box.
    //
    // Starting from that bounding box unconditionally would be wrong: an element with a very
    // large bounding box and a small userSpaceOnUse filter region would end up with a region far
    // bigger than the image buffer limits, and the resulting scale clamping would make the filter
    // output vanish.
    auto expandedRegion = FloatRect();
    auto minScale = filterScale();

    for (auto& function : m_functions) {
        RefPtr svgFilter = dynamicDowncast<SVGFilterRenderer>(function);
        if (!svgFilter) {
            // SourceGraphic is the input of the chain, not a function that paints on its own.
            if (function->filterType() != FilterEffect::Type::SourceGraphic)
                expandedRegion.unite(filterRegion());
            continue;
        }

        expandedRegion.unite(svgFilter->filterRegion());

        auto candidateScale = svgFilter->filterScale();
        minScale = { std::min(minScale.width(), candidateScale.width()), std::min(minScale.height(), candidateScale.height()) };
    }

    Filter::setFilterRegion(expandedRegion);
    setFilterScale(minScale);

    for (auto& function : m_functions) {
        if (auto* svgFilter = dynamicDowncast<SVGFilterRenderer>(function))
            svgFilter->setFilterScale(minScale);
    }

    clampFilterRegionIfNeeded();
}

void CSSFilterRenderer::computeEnclosingFilterRegion()
{
#if USE(CORE_IMAGE)
    // For SVG renderers, expandFilterRegionForSVGReferences() has already made this enclose the regions of the inner filters.
    // For CSS boxes, don't unite them. The region of a referenced <filter> can be so large that floats can't represent single
    // pixels at its edges, while the coordinates of the repainted area are small.
    auto enclosingFilterRegion = filterRegion();
    setEnclosingFilterRegion(enclosingFilterRegion);

    // Propagate to inner filters so CoreImage coordinate spaces stay consistent across the chain.
    for (auto& function : m_functions) {
        if (auto* filter = dynamicDowncast<Filter>(function))
            filter->setEnclosingFilterRegion(enclosingFilterRegion);
    }
#endif
}

RefPtr<FilterImage> CSSFilterRenderer::apply(FilterImage* sourceImage, FilterResults& results)
{
    ASSERT(filterRenderingModes().contains(FilterRenderingMode::Software));

    if (!sourceImage)
        return nullptr;

    LOG_WITH_STREAM(Filters, stream << "\nCSSFilterRenderer " << this << " apply - filterRegion " << filterRegion() << " scale " << filterScale());
    RefPtr<FilterImage> result = sourceImage;

    for (Ref function : m_functions) {
        result = function->apply(*this, *result, results);
        if (!result)
            return nullptr;
    }

    return result;
}

FilterStyleVector CSSFilterRenderer::createFilterStyles(GraphicsContext& context, const FilterStyle& sourceStyle) const
{
    ASSERT(filterRenderingModes().contains(FilterRenderingMode::GraphicsContext));

    FilterStyleVector styles;
    FilterStyle lastStyle = sourceStyle;

    for (Ref function : m_functions) {
        if (function->filterType() == FilterEffect::Type::SourceGraphic)
            continue;

        auto result = function->createFilterStyles(context, *this, lastStyle);
        if (result.isEmpty())
            return { };

        lastStyle = result.last();
        styles.appendVector(WTF::move(result));
    }

    return styles;
}

void CSSFilterRenderer::setFilterRegion(const FloatRect& filterRegion)
{
    Filter::setFilterRegion(filterRegion);
    clampFilterRegionIfNeeded();
}

bool CSSFilterRenderer::isIdentity(const RenderElement& renderer, const Style::Filter& filter)
{
    if (!renderer.isSVGLayerAwareDescendantRenderer() && filter.hasFilterThatShouldBeRestrictedBySecurityOrigin())
        return false;

    for (auto& value : filter) {
        auto hasNonIdentityComponent = WTF::switchOn(value,
            [&](const Style::FilterReference& filterReference) {
                return !isIdentityReferenceFilter(filterReference, renderer);
            },
            [](const auto& filterFunction) {
                return !filterFunction->isIdentity();
            }
        );
        if (hasNonIdentityComponent)
            return false;
    }

    return true;
}

bool CSSFilterRenderer::hasFEImageTaintingOrigin(const RenderElement& renderer, const Style::Filter& filter)
{
    Ref origin = protect(renderer.document())->securityOrigin();
    return std::ranges::any_of(filter, [&](auto& value) {
        return WTF::switchOn(value,
            [&](const Style::FilterReference& filterReference) {
                return hasFEImageTaintingOriginReferenceFilter(filterReference, renderer, origin);
            },
            [](const auto&) { return false; }
        );
    });
}

#if ENABLE(ACCELERATED_REFERENCE_FILTERS)
bool CSSFilterRenderer::canAccelerateReferenceFilters(const RenderElement& renderer, const Style::Filter& filter)
{
    // The Core Image appliers don't convert colors between effects, so all the filters have to use the same color space.
    std::optional<ColorSpace> commonColorSpace;

    for (auto& value : filter) {
        auto colorSpace = WTF::switchOn(value,
            [&](const Style::FilterReference& filterReference) {
                return acceleratedColorSpaceForReferenceFilter(filterReference, renderer);
            },
            [](const auto&) -> std::optional<ColorSpace> { return std::nullopt; }
        );

        if (!colorSpace || (commonColorSpace && *commonColorSpace != *colorSpace))
            return false;

        commonColorSpace = colorSpace;
    }

    return commonColorSpace.has_value();
}
#endif

IntOutsets CSSFilterRenderer::calculateOutsets(const RenderElement& renderer, const Style::Filter& filter, const FloatRect& targetBoundingBox)
{
    return calculateOutsets(&renderer, protect(renderer.style()), filter, targetBoundingBox);
}

IntOutsets CSSFilterRenderer::calculateOutsets(const Style::ComputedStyle& style, const Style::Filter& filter, const FloatRect& targetBoundingBox)
{
    return calculateOutsets(nullptr, style, filter, targetBoundingBox);
}

IntOutsets CSSFilterRenderer::calculateOutsets(const RenderElement* renderer, const Style::ComputedStyle& style, const Style::Filter& filter, const FloatRect& targetBoundingBox)
{
    IntOutsets outsets;

    auto zoom = style.usedZoomForLength();

    for (auto& value : filter) {
        WTF::switchOn(value,
            [&](const Style::FilterReference& filterReference) {
                // Reference filters need the element they are applied to.
                if (!renderer)
                    return;
                outsets += calculateReferenceFilterOutsets(filterReference, *renderer, targetBoundingBox);
            },
            [&](const Style::BlurFunction& blurFunction) {
                outsets += blurFunction->calculateOutsets(zoom);
            },
            [&](const Style::DropShadowFunction& dropShadowFunction) {
                outsets += dropShadowFunction->calculateOutsets(zoom);
            },
            []<CSSValueID C, typename T>(const FunctionNotation<C, T>&) { }
        );
    }

    return outsets;
}

TextStream& CSSFilterRenderer::externalRepresentation(TextStream& ts, FilterRepresentation representation) const
{
    unsigned level = 0;

    for (auto it = m_functions.rbegin(), end = m_functions.rend(); it != end; ++it) {
        auto& function = *it;

        // SourceAlpha is a built-in effect. No need to say SourceGraphic is its input.
        if (function->filterType() == FilterEffect::Type::SourceAlpha)
            ++it;

        TextStream::IndentScope indentScope(ts, level++);
        protect(function)->externalRepresentation(ts, representation);
    }

    return ts;
}

} // namespace WebCore
