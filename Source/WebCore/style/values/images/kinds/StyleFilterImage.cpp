/*
 * Copyright (C) 2022-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "StyleFilterImage.h"

#include "CSSFilterImageValue.h"
#include "CSSFilterRenderer.h"
#include "CSSValuePool.h"
#include "CachedImage.h"
#include "CachedResourceLoader.h"
#include "DeprecatedCSSOMValue.h"
#include "FilterResults.h"
#include "HostWindow.h"
#include "ImageBuffer.h"
#include "ImageQualityController.h"
#include "NullGraphicsContext.h"
#include "RenderBoxModelObject.h"
#include "RenderElement.h"
#include "RenderObjectInlines.h"
#include "Settings.h"
#include "StyleFilter.h"
#include "TransparencyLayerContextSwitcher.h"
#include <wtf/PointerComparison.h>

namespace WebCore::Style {

FilterImage::FilterImage(RefPtr<Image>&& image, Filter&& filter)
    : GeneratedImage { Type::FilterImage }
    , m_image { WTF::move(image) }
    , m_filter { WTF::move(filter) }
{
}

FilterImage::~FilterImage()
{
    ASSERT(!m_isClientOfInput);
}

bool FilterImage::operator==(const Image& other) const
{
    auto* otherFilterImage = dynamicDowncast<FilterImage>(other);
    return otherFilterImage && equals(*otherFilterImage);
}

bool FilterImage::equals(const FilterImage& other) const
{
    return equalInputImages(other) && m_filter == other.m_filter;
}

bool FilterImage::equalInputImages(const FilterImage& other) const
{
    return arePointingToEqualData(m_image, other.m_image);
}

Ref<CSSValue> FilterImage::computedStyleValue(const Style::ComputedStyle& style, PropertyValueType valueType) const
{
    RefPtr image = m_image;
    return CSSFilterImageValue::create(
        image ? image->computedStyleValue(style, valueType) : upcast<CSSValue>(CSSKeywordValue::create(CSSValueID::None)),
        toCSS(m_filter, style, valueType)
    );
}

Ref<DeprecatedCSSOMValue> FilterImage::computedStyleDeprecatedCSSOMValue(CSSValuePool&, const Style::ComputedStyle& style, CSSStyleDeclaration& owner) const
{
    return computedStyleValue(style, PropertyValueType::Resolved)->createDeprecatedCSSOMWrapper(owner);
}

bool FilterImage::isPending() const
{
    RefPtr image = m_image;
    return image && image->isPending();
}

void FilterImage::load(CachedResourceLoader& cachedResourceLoader, const ResourceLoaderOptions& options)
{
    if (RefPtr image = m_image)
        image->load(cachedResourceLoader, options);

    updateIsClientOfInput();
}

void FilterImage::updateIsClientOfInput()
{
    bool shouldBeClientOfInput = !clients().isEmpty() && !isPending();
    if (shouldBeClientOfInput == m_isClientOfInput)
        return;
    m_isClientOfInput = shouldBeClientOfInput;

    RefPtr image = m_image;
    if (!image)
        return;
    if (shouldBeClientOfInput)
        image->addClient(*this);
    else
        image->removeClient(*this);
}

void FilterImage::sendInitialNotifications(ImageClient& client, const Image& shownImage) const
{
    if (RefPtr image = m_image)
        image->sendInitialNotifications(client, shownImage);
}

bool FilterImage::isAnimated() const
{
    RefPtr image = m_image;
    return image && image->isAnimated();
}

bool FilterImage::hasAnimation() const
{
    RefPtr image = m_image;
    return image && image->hasAnimation();
}

void FilterImage::startAnimation()
{
    if (RefPtr image = m_image)
        image->startAnimation();
}

void FilterImage::stopAnimation()
{
    if (RefPtr image = m_image)
        image->stopAnimation();
}

void FilterImage::clearAnimationOverride()
{
    if (RefPtr image = m_image)
        image->clearAnimationOverride();
}

void FilterImage::resetAnimation()
{
    if (RefPtr image = m_image)
        image->resetAnimation();
}

bool FilterImage::hasHDRContent() const
{
    RefPtr image = m_image;
    return image && image->hasHDRContent();
}

RefPtr<ImageBuffer> FilterImage::resolvedImage(const RenderElement& renderElement, const FloatSize& size, const GraphicsContext& destinationContext, bool isForFirstLine) const
{
    CheckedRef renderer = renderElement;

    if (size.isEmpty())
        return nullptr;

    RefPtr styleImage = m_image;
    if (!styleImage || !styleImage->canDrawAtSize(renderer, size))
        return nullptr;

    auto preferredFilterRenderingModes = protect(renderer->page())->preferredFilterRenderingModes(destinationContext, IsRenderingSVGFilter::No);
    auto sourceImageRect = FloatRect { { }, size };

    auto renderingOptions(protect(renderer->settings())->showDebugBorders() ? std::make_optional(FilterRenderingOption::ShowDebugOverlay) : std::nullopt);
    auto cssFilter = CSSFilterRenderer::create(const_cast<RenderElement&>(renderer.get()), m_filter, {
            .referenceBox = sourceImageRect,
            .filterRegion = sourceImageRect,
            .userSpaceOffset = { },
            .scale = { 1, 1 },
        }, preferredFilterRenderingModes, renderingOptions, NullGraphicsContext());
    if (!cssFilter)
        return nullptr;

    cssFilter->setFilterRegion(sourceImageRect);

    auto sourceImage = ImageBuffer::create(size, destinationContext.renderingModeForCompatibleBuffer(), RenderingPurpose::DOM, 1, ColorSpace::SRGB(), PixelFormat::BGRA8, renderer->hostWindow());
    if (!sourceImage)
        return nullptr;

    auto drawSourceImage = [&](GraphicsContext& context) {
        styleImage->draw(context, renderer, ImageDrawDescriptor { ConcreteObjectSize::fixed(size), styleImage->renditionOptionsForRenderer(renderer) }, sourceImageRect, sourceImageRect, isForFirstLine);
    };

    if (cssFilter->filterRenderingModes().contains(FilterRenderingMode::GraphicsContext)) {
        auto& context = sourceImage->context();
        TransparencyLayerContextSwitcher switcher { context, sourceImageRect, WTF::move(cssFilter) };
        switcher.beginDrawSourceImage(context);
        drawSourceImage(context);
        switcher.endDrawSourceImage(context, sourceImage->colorSpace());
        return sourceImage;
    }

    drawSourceImage(sourceImage->context());

    auto filteredImage = ImageBuffer::create(size, destinationContext.renderingModeForCompatibleBuffer(), RenderingPurpose::DOM, 1, ColorSpace::SRGB(), PixelFormat::BGRA8, renderer->hostWindow());
    if (!filteredImage)
        return nullptr;

    FilterResults results;
    filteredImage->context().drawFilteredImageBuffer(sourceImage.get(), sourceImageRect, *cssFilter, results);
    return filteredImage;
}

bool FilterImage::isOriginClean(SecurityOrigin& origin) const
{
    return !m_image || protect(m_image)->isOriginClean(origin);
}

ImageDrawResult FilterImage::draw(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& source, bool isForFirstLine) const
{
    if (isPending())
        return ImageDrawResult::DidNothing;

    RefPtr image = resolvedImage(renderer, flooredIntSize(destination.size()), context, isForFirstLine);
    if (!image)
        return ImageDrawResult::DidNothing;

    return drawResolved(context, *image, descriptor, destination, mapSourceToSize(source, descriptor.concreteObjectSize, image->logicalSize()));
}

ImageDrawResult FilterImage::drawAsPattern(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing, bool isForFirstLine) const
{
    RefPtr image = resolvedImage(renderer, descriptor.concreteObjectSize.size() * descriptor.concreteObjectSize.zoom(), context, isForFirstLine);
    if (!image || context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    return drawResolvedAsPattern(context, *image, descriptor, destination, tile, patternTransform, phase, spacing);
}

ImageDrawResult FilterImage::drawTiled(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatPoint& phase, const FloatSize& tileSize, const FloatSize& spacing, bool isForFirstLine) const
{
    RefPtr image = resolvedImage(renderer, tileSize, context, isForFirstLine);
    if (!image || context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    return drawResolvedTiled(context, *image, descriptor, destination, phase, tileSize, spacing);
}

ImageDrawResult FilterImage::drawNinePiece(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const NinePieceGeometry& geometry) const
{
    RefPtr image = resolvedImage(renderer, descriptor.concreteObjectSize.size() * descriptor.concreteObjectSize.zoom(), context, false);
    if (!image || context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    return drawResolvedNinePiece(context, *image, descriptor, geometry);
}

bool FilterImage::knownToBeOpaque(const RenderElement&) const
{
    return false;
}

bool FilterImage::canDrawAtSize(const RenderElement& renderer, const FloatSize& size) const
{
    return !size.isEmpty() && m_image && m_image->canDrawAtSize(renderer, size);
}

DecodingMode FilterImage::decodingModeForImageDraw(const RenderBoxModelObject& renderer, const PaintInfo& paintInfo) const
{
    if (!m_image)
        return Image::decodingModeForImageDraw(renderer, paintInfo);
    return m_image->decodingModeForImageDraw(renderer, paintInfo);
}

InterpolationQuality FilterImage::interpolationQualityForImageDraw(GraphicsContext& context, const RenderElement& renderer, ConcreteObjectSize, const void* layer, const LayoutSize& size) const
{
    return ImageQualityController::chooseInterpolationQuality(context, renderer, calculateImageBufferBackendSize(size, 1), layer, size);
}

bool FilterImage::containsCurrentColor() const
{
    return (m_image && m_image->containsCurrentColor())
        || m_filter.hasFilterThatRequiresRepaintForCurrentColorChange();
}

NaturalDimensions FilterImage::naturalDimensions(const RenderElement& renderer, const ImageSizingContext& context) const
{
    if (RefPtr image = m_image)
        return image->naturalDimensions(renderer, context);
    return NaturalDimensions::zero();
}

} // namespace WebCore::Style
