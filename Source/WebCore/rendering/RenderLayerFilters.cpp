/*
 * Copyright (C) 2012 Adobe Systems Incorporated. All rights reserved.
 * Copyright (C) 2013-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include "config.h"
#include "RenderLayerFilters.h"

#include "CSSFilterRenderer.h"
#include "CachedSVGDocument.h"
#include "CachedSVGDocumentReference.h"
#include "ContainerNodeInlines.h"
#include "GraphicsContextSwitcher.h"
#include "LegacyRenderSVGResourceFilter.h"
#include "Logging.h"
#include "RenderObjectInlines.h"
#include "RenderSVGShape.h"
#include "SVGTransformComputation.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleTransformResolver.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderLayerFilters);

Ref<RenderLayerFilters> RenderLayerFilters::create(RenderLayer& layer)
{
    return adoptRef(*new RenderLayerFilters(layer));
}

RenderLayerFilters::RenderLayerFilters(RenderLayer& layer)
    : m_layer(&layer)
{
}

RenderLayerFilters::~RenderLayerFilters()
{
    removeReferenceFilterClients();
}

bool RenderLayerFilters::hasFilterThatMovesPixels() const
{
    return m_filter && m_filter->hasFilterThatMovesPixels();
}

bool RenderLayerFilters::hasFilterThatShouldBeRestrictedBySecurityOrigin() const
{
    return m_filter && m_filter->hasFilterThatShouldBeRestrictedBySecurityOrigin();
}

bool RenderLayerFilters::hasSourceImage() const
{
    return m_targetSwitcher && m_targetSwitcher->hasSourceImage();
}

void RenderLayerFilters::notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    CheckedPtr layer = m_layer.get();
    if (!layer)
        return;

    // FIXME: This really shouldn't have to invalidate layer composition,
    // but tests like css3/filters/effect-reference-delete.html fail if that doesn't happen.
    if (RefPtr enclosingElement = layer->enclosingElement())
        enclosingElement->invalidateStyleAndLayerComposition();
    layer->renderer().repaint();
}

void RenderLayerFilters::updateReferenceFilterClients(const Style::Filter& filter)
{
    removeReferenceFilterClients();

    for (auto& value : filter) {
        WTF::switchOn(value,
            [&](const Style::FilterReference& filterReference) {
                RefPtr documentReference = filterReference.cachedSVGDocumentReference;
                if (RefPtr cachedSVGDocument = documentReference ? documentReference->document() : nullptr) {
                    // Reference is external; wait for notifyFinished().
                    cachedSVGDocument->addClient(*this);
                    m_externalSVGReferences.append(cachedSVGDocument.releaseNonNull());
                } else {
                    // Reference is internal; add layer as a client so we can trigger filter repaint on SVG attribute change.
                    CheckedPtr layer = m_layer.get();
                    if (!layer)
                        return;
                    RefPtr filterElement = protect(layer->renderer().document())->getElementById(filterReference.cachedFragment);
                    if (!filterElement)
                        return;
                    CheckedPtr renderer = dynamicDowncast<LegacyRenderSVGResourceFilter>(filterElement->renderer());
                    if (!renderer)
                        return;
                    renderer->addClientRenderLayer(*layer);
                    m_internalSVGReferences.append(filterElement.releaseNonNull());
                }
            },
            []<CSSValueID C, typename T>(const FunctionNotation<C, T>&) { }
        );
    }
}

void RenderLayerFilters::removeReferenceFilterClients()
{
    for (auto& resourceHandle : m_externalSVGReferences)
        protect(resourceHandle)->removeClient(*this);

    m_externalSVGReferences.clear();

    if (CheckedPtr layer = m_layer.get()) {
        for (auto& filterElement : m_internalSVGReferences) {
            if (CheckedPtr renderer = filterElement->renderer())
                downcast<LegacyRenderSVGResourceContainer>(*renderer).removeClientRenderLayer(*layer);
        }
    }
    m_internalSVGReferences.clear();
}

IntOutsets RenderLayerFilters::calculateOutsets(RenderElement& renderer, const FloatRect& targetBoundingBox)
{
    const auto& filter = renderer.style().filter();

    if (!filter.hasFilterThatMovesPixels())
        return { };

    return CSSFilterRenderer::calculateOutsets(renderer, filter, targetBoundingBox);
}

GraphicsContext* RenderLayerFilters::beginFilterEffect(RenderElement& renderer, GraphicsContext& context, OptionSet<PaintBehavior> paintBehavior, const LayoutRect& filterBoxRect, const LayoutRect& dirtyRect, const LayoutRect& layerRepaintRect, const LayoutRect& clipRect, NOESCAPE const Function<void(GraphicsContext&)>& applyAdditionalDestinationClip)
{
    // With the layer-based SVG engine, an <feImage> can paint this layer again while the layer still draws its source
    // image, see SVGFEImageElement::imageBufferForEffect(). Such a nested paint keeps the current filter and target
    // switcher: a new target switcher would free the source image that the outer paint still draws into.
    bool isNestedPaint = !!m_sourceImageDrawingDepth;

    auto preferredFilterRenderingModes = protect(renderer.page())->preferredFilterRenderingModes(context);
    auto outsets = calculateOutsets(renderer, filterBoxRect);

    auto dirtyFilterRegion = dirtyRect;
    auto filterRegion = dirtyRect;

    // LBSE seeds the filter region with objectBoundingBox, expandFilterRegionForSVGReferences()
    // grows it to cover <filter> reference regions. The caller passes the nominal SVG position
    // as the offset, so the buffer shares the SVG coordinate space and needs no shift compensation.
    bool usesSVGUserSpace = renderer.isSVGLayerAwareRenderer() && !renderer.isRenderSVGRoot();
    if (usesSVGUserSpace) {
        auto boundingBox = renderer.objectBoundingBox();
        filterRegion = dirtyFilterRegion = enclosingLayoutRect(boundingBox);
    } else {
        if (!outsets.isZero()) {
            // FIXME: This flipping was added for drop-shadow, but it's not obvious that it's correct.
            LayoutBoxExtent flippedOutsets { outsets.bottom(), outsets.left(), outsets.top(), outsets.right() };
            dirtyFilterRegion.expand(flippedOutsets);
        }

        dirtyFilterRegion = intersection(filterBoxRect, dirtyFilterRegion);
        // Nothing to filter when the target doesn't overlap the dirty rect.
        if (dirtyFilterRegion.isEmpty())
            return nullptr;
        filterRegion = dirtyFilterRegion;

        if (!outsets.isZero())
            filterRegion.expand(toLayoutBoxExtent(outsets));
    }

    if (filterRegion.isEmpty() && !usesSVGUserSpace)
        return nullptr;

    auto geometryReferenceGeometryChanged = [](auto& existingGeometry, auto& newGeometry) {
        return existingGeometry.referenceBox != newGeometry.referenceBox || existingGeometry.scale != newGeometry.scale;
    };

    // The reference box must stay in the original SVG coordinate system (objectBoundingBox,
    // as legacy does) with no shift, otherwise filter region resolution is wrong.
    auto referenceBox = filterBoxRect;
    if (usesSVGUserSpace)
        referenceBox = enclosingLayoutRect(renderer.objectBoundingBox());

    auto deviceScaleFactor = renderer.page().deviceScaleFactor();
    auto filterScale = FloatSize { deviceScaleFactor, deviceScaleFactor };
    if (usesSVGUserSpace)
        filterScale = (filterScale * SVGTransformComputation(downcast<RenderLayerModelObject>(renderer)).computeAccumulatedSVGAncestorTransformScale()).expandedTo(context.scaleFactor());

    auto geometry = FilterGeometry {
        .referenceBox = referenceBox,
        .filterRegion = filterRegion,
        .scale = filterScale,
    };

    OptionSet<FilterRenderingOption> renderingOptions;
    if (renderer.settings().showDebugBorders())
        renderingOptions.add(FilterRenderingOption::ShowDebugOverlay);
    if (paintBehavior.contains(PaintBehavior::FastAndLowQualityFilters))
        renderingOptions.add(FilterRenderingOption::FastAndLowQuality);
    if (usesSVGUserSpace)
        renderingOptions.add(FilterRenderingOption::ApplyToSVGRenderer);

    bool hasUpdatedBackingStore = false;
    // FEGaussianBlur reads the rendering options when the filter is applied. So a filter that was created for a
    // FastAndLowQualityFilters snapshot must not be used for normal painting, and vice versa. A nested paint is the
    // exception, see above.
    if (!isNestedPaint && (!m_filter || geometryReferenceGeometryChanged(m_filter->geometry(), geometry)
        || m_preferredFilterRenderingModes != preferredFilterRenderingModes
        || m_filter->renderingOptions() != renderingOptions)) {
        // FIXME: This rebuilds the entire effects chain even if the filter style didn't change.
        m_filter = CSSFilterRenderer::create(renderer, renderer.style().filter(), geometry, preferredFilterRenderingModes, renderingOptions, context);
        m_lastUnclampedFilterScale = filterScale;
        hasUpdatedBackingStore = true;
    } else if (!isNestedPaint && !usesSVGUserSpace && filterRegion != m_filter->filterRegion()) {
        protect(m_filter)->setFilterRegion(filterRegion);
        hasUpdatedBackingStore = true;
    }

    // Read back the region expandFilterRegionForSVGReferences() produced - it may have
    // grown to cover SVG reference regions and clamped the scale.
    if (usesSVGUserSpace && m_filter) {
        filterRegion = enclosingLayoutRect(m_filter->filterRegion());
        dirtyFilterRegion = filterRegion;
    }

    if (!isNestedPaint)
        m_preferredFilterRenderingModes = preferredFilterRenderingModes;

    if (!m_filter || filterRegion.isEmpty())
        return nullptr;

    Ref filter = *m_filter;
    // Like the legacy engine, paint the whole SVG source graphic, so the result does not depend on the dirty rect.
    if (usesSVGUserSpace)
        m_repaintRect = filterRegion;
    else if (!filter->hasFilterThatMovesPixels())
        m_repaintRect = dirtyRect;
    else if (hasUpdatedBackingStore || !hasSourceImage())
        m_repaintRect = filterRegion;
    else {
        m_repaintRect = dirtyRect;
        m_repaintRect.unite(layerRepaintRect);
        m_repaintRect.intersect(filterRegion);
    }

    resetDirtySourceRect();

    if (!m_targetSwitcher || hasUpdatedBackingStore) {
        FloatRect sourceImageRect;
        if (usesSVGUserSpace) {
            // If the region was clamped to MaxClampedArea, source from the bounding box to
            // avoid a huge mostly-transparent buffer. Otherwise source the full region.
            bool filterRegionOversized = !referenceBox.isEmpty() && m_filter->filterScale() != m_lastUnclampedFilterScale;
            sourceImageRect = filterRegionOversized ? FloatRect(referenceBox) : FloatRect(dirtyFilterRegion);
        } else
            sourceImageRect = dirtyFilterRegion;

        // SVG spec: color-interpolation-filters defaults to linearRGB, so SVG filter
        // operations should happen in linear color space. Match legacy SVG filter behavior.
        auto colorSpace = ColorSpace::SRGB();
#if !USE(CAIRO)
        if (usesSVGUserSpace)
            colorSpace = ColorSpace::LinearSRGB();
#endif

        m_targetSwitcher = GraphicsContextSwitcher::create(context, sourceImageRect, colorSpace, { WTF::move(filter) });
    }

    if (!m_targetSwitcher)
        return nullptr;

    m_targetSwitcher->beginClipAndDrawSourceImage(context, m_repaintRect, clipRect, applyAdditionalDestinationClip);
    ++m_sourceImageDrawingDepth;

    return m_targetSwitcher->drawingContext(context);
}

void RenderLayerFilters::applyFilterEffect(GraphicsContext& destinationContext)
{
    LOG_WITH_STREAM(Filters, stream << "\nRenderLayerFilters " << this << " applyFilterEffect");

    ASSERT(m_targetSwitcher);
    ASSERT(m_sourceImageDrawingDepth);

    auto colorSpace = ColorSpace::SRGB();
#if !USE(CAIRO)
    if (CheckedPtr layer = m_layer.get()) {
        if (layer->renderer().isSVGLayerAwareRenderer() && !layer->renderer().isRenderSVGRoot())
            colorSpace = ColorSpace::LinearSRGB();
    }
#endif

    m_targetSwitcher->endClipAndDrawSourceImage(destinationContext, colorSpace);
    --m_sourceImageDrawingDepth;

    LOG_WITH_STREAM(Filters, stream << "RenderLayerFilters " << this << " applyFilterEffect done\n");
}

} // namespace WebCore
