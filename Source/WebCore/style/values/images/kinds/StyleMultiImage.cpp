/*
 * Copyright (C) 2003-2021 Apple Inc. All rights reserved.
 * Copyright (C) 2020 Noam Rosenthal (noam@webkit.org)
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
 *
 */

#include "config.h"
#include "StyleMultiImage.h"

#include "CSSCanvasValue.h"
#include "CSSCrossfadeValue.h"
#include "CSSFilterImageValue.h"
#include "CSSGradientValue.h"
#include "CSSImageSetValue.h"
#include "CSSImageValue.h"
#include "CSSNamedImageValue.h"
#include "CSSPaintImageValue.h"
#include "CSSVariableData.h"
#include "CachedImage.h"
#include "CachedResourceLoader.h"
#include "NinePieceGeometry.h"
#include "RenderElement.h"
#include "RenderView.h"
#include "StyleCachedImage.h"
#include "StyleCanvasImage.h"
#include "StyleCrossfadeImage.h"
#include "StyleFilterImage.h"
#include "StyleGradientImage.h"
#include "StyleNamedImage.h"
#include "StylePaintImage.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore::Style {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MultiImage);

MultiImage::MultiImage(Type type)
    : Image { type }
{
}

MultiImage::~MultiImage()
{
    if (RefPtr selectedImage = m_selectedImage; selectedImage && !clients().isEmpty())
        selectedImage->removeClient(*this);
}

bool MultiImage::equals(const MultiImage& other) const
{
    return !m_isPending && !other.m_isPending && m_selectedResolution == other.m_selectedResolution && arePointingToEqualData(m_selectedImage, other.m_selectedImage);
}

void MultiImage::load(CachedResourceLoader& loader, const ResourceLoaderOptions& options)
{
    ASSERT(m_isPending);
    ASSERT(loader.document());

    m_isPending = false;

    auto bestFitImage = selectBestFitImage(protect(*loader.document()));

    ASSERT(is<CachedImage>(bestFitImage.image) || is<GeneratedImage>(bestFitImage.image));

    m_selectedImage = bestFitImage.image;
    m_selectedResolution = bestFitImage.resolution;
    if (is<GeneratedImage>(bestFitImage.image) || protect(m_selectedImage)->isPending())
        protect(m_selectedImage)->load(loader, options);

    if (RefPtr selectedImage = m_selectedImage; selectedImage && !clients().isEmpty())
        selectedImage->addClient(*this);
}

WebCore::CachedImage* MultiImage::cachedImage() const
{
    if (!m_selectedImage)
        return nullptr;
    return m_selectedImage->cachedImage();
}

bool MultiImage::isOriginClean(SecurityOrigin& origin) const
{
    return !m_selectedImage || protect(m_selectedImage)->isOriginClean(origin);
}

bool MultiImage::canRender(const RenderElement* renderer) const
{
    return m_selectedImage && protect(m_selectedImage)->canRender(renderer);
}

bool MultiImage::isLoaded(const RenderElement* renderer) const
{
    return m_selectedImage && protect(m_selectedImage)->isLoaded(renderer);
}

bool MultiImage::errorOccurred() const
{
    return m_selectedImage && m_selectedImage->errorOccurred();
}

bool MultiImage::hasDecodedImage() const
{
    return m_selectedImage && protect(m_selectedImage)->hasDecodedImage();
}

NaturalDimensions MultiImage::naturalDimensions(const RenderElement& renderer, const ImageSizingContext& context) const
{
    if (!m_selectedImage)
        return NaturalDimensions::none();
    return protect(m_selectedImage)->naturalDimensions(renderer, context).densityCorrected(narrowPrecisionToFloat(naturalResolution().value));
}

ImageRenditionOptions MultiImage::renditionOptionsForRenderer(const RenderElement& renderer) const
{
    if (!m_selectedImage)
        return ImageRenditionOptions::withoutURL("No image is selected, so there is no URL"_s);
    return protect(m_selectedImage)->renditionOptionsForRenderer(renderer);
}

void MultiImage::didAddFirstClient()
{
    if (RefPtr selectedImage = m_selectedImage)
        selectedImage->addClient(*this);
}

void MultiImage::didRemoveLastClient()
{
    if (RefPtr selectedImage = m_selectedImage)
        selectedImage->removeClient(*this);
}

void MultiImage::sendInitialNotifications(ImageClient& client, const Image& shownImage) const
{
    if (RefPtr selectedImage = m_selectedImage)
        selectedImage->sendInitialNotifications(client, shownImage);
}

void MultiImage::addClientWaitingForAsyncDecoding(ImageClient&)
{
    if (RefPtr selectedImage = m_selectedImage)
        selectedImage->addClientWaitingForAsyncDecoding(*this);
}

bool MultiImage::isClientWaitingForAsyncDecoding(const ImageClient&) const
{
    return m_selectedImage && protect(m_selectedImage)->isClientWaitingForAsyncDecoding(*this);
}

void MultiImage::removeAllClientsWaitingForAsyncDecoding()
{
    if (RefPtr selectedImage = m_selectedImage)
        selectedImage->removeAllClientsWaitingForAsyncDecoding();
}

ImageDrawResult MultiImage::draw(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& source, bool isForFirstLine) const
{
    if (!m_selectedImage)
        return ImageDrawResult::DidNothing;
    return protect(m_selectedImage)->draw(context, renderer, descriptor, destination, source, isForFirstLine);
}

ImageDrawResult MultiImage::drawAsPattern(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing, bool isForFirstLine) const
{
    if (!m_selectedImage)
        return ImageDrawResult::DidNothing;
    return protect(m_selectedImage)->drawAsPattern(context, renderer, descriptor, destination, tile, patternTransform, phase, spacing, isForFirstLine);
}

ImageDrawResult MultiImage::drawTiled(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatPoint& phase, const FloatSize& tileSize, const FloatSize& spacing, bool isForFirstLine) const
{
    if (!m_selectedImage)
        return ImageDrawResult::DidNothing;
    return protect(m_selectedImage)->drawTiled(context, renderer, descriptor, destination, phase, tileSize, spacing, isForFirstLine);
}

ImageDrawResult MultiImage::drawNinePiece(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const NinePieceGeometry& geometry) const
{
    if (!m_selectedImage)
        return ImageDrawResult::DidNothing;

    auto resolution = narrowPrecisionToFloat(naturalResolution().value);
    if (resolution == 1)
        return protect(m_selectedImage)->drawNinePiece(context, renderer, descriptor, geometry);

    // The selected image's source rectangles are in image pixels.
    auto imageGeometry = geometry;
    for (auto piece : allImagePieces) {
        imageGeometry.sourceRects[piece].scale(resolution);
        imageGeometry.tileScales[piece].scale(1 / resolution);
    }
    auto concreteObjectSize = descriptor.concreteObjectSize;
    auto imageConcreteObjectSize = ConcreteObjectSize::fixed(concreteObjectSize.size() * resolution, concreteObjectSize.zoom());
    return protect(m_selectedImage)->drawNinePiece(context, renderer, ImageDrawDescriptor { descriptor, imageConcreteObjectSize }, imageGeometry);
}

bool MultiImage::currentFrameIsComplete(const RenderElement* renderer) const
{
    return m_selectedImage && protect(m_selectedImage)->currentFrameIsComplete(renderer);
}

Resolution<> MultiImage::naturalResolution() const
{
    // "If the image reference is for a raster image, it also specifies the image's natural resolution".
    // https://drafts.csswg.org/css-images-4/#image-set-notation
    if (!cachedImage() || protect(m_selectedImage)->drawsSVGImage())
        return 1;
    return m_selectedResolution;
}

bool MultiImage::knownToBeOpaque(const RenderElement& renderer) const
{
    return m_selectedImage && protect(m_selectedImage)->knownToBeOpaque(renderer);
}

bool MultiImage::canDraw(const RenderElement& renderer) const
{
    return m_selectedImage && protect(m_selectedImage)->canDraw(renderer);
}

bool MultiImage::canDrawAtSize(const RenderElement& renderer, const FloatSize& size) const
{
    return m_selectedImage && protect(m_selectedImage)->canDrawAtSize(renderer, size);
}

RefPtr<NativeImage> MultiImage::nativeImage(const RenderElement& renderer, const ImageDrawDescriptor& descriptor, float resolutionScale) const
{
    return m_selectedImage ? protect(m_selectedImage)->nativeImage(renderer, descriptor, resolutionScale) : nullptr;
}

std::optional<IntPoint> MultiImage::hotSpot() const
{
    return m_selectedImage ? protect(m_selectedImage)->hotSpot() : std::nullopt;
}

bool MultiImage::drawsSVGImage() const
{
    return m_selectedImage && protect(m_selectedImage)->drawsSVGImage();
}

bool MultiImage::hasHDRContent() const
{
    return m_selectedImage && protect(m_selectedImage)->hasHDRContent();
}

WTF::String MultiImage::accessibilityDescription() const
{
    if (!m_selectedImage)
        return { };
    return protect(m_selectedImage)->accessibilityDescription();
}

bool MultiImage::isAnimated() const
{
    return m_selectedImage && protect(m_selectedImage)->isAnimated();
}

void MultiImage::startAnimation()
{
    if (m_selectedImage)
        protect(m_selectedImage)->startAnimation();
}

void MultiImage::stopAnimation()
{
    if (m_selectedImage)
        protect(m_selectedImage)->stopAnimation();
}

void MultiImage::clearAnimationOverride()
{
    if (m_selectedImage)
        protect(m_selectedImage)->clearAnimationOverride();
}

void MultiImage::resetAnimation()
{
    if (m_selectedImage)
        protect(m_selectedImage)->resetAnimation();
}

DecodingMode MultiImage::decodingModeForImageDraw(const RenderBoxModelObject& renderer, const PaintInfo& paintInfo) const
{
    if (!m_selectedImage)
        return Image::decodingModeForImageDraw(renderer, paintInfo);
    return protect(m_selectedImage)->decodingModeForImageDraw(renderer, paintInfo);
}

InterpolationQuality MultiImage::interpolationQualityForImageDraw(GraphicsContext& context, const RenderElement& renderer, ConcreteObjectSize concreteObjectSize, const void* layer, const LayoutSize& size) const
{
    if (!m_selectedImage)
        return Image::interpolationQualityForImageDraw(context, renderer, concreteObjectSize, layer, size);
    return protect(m_selectedImage)->interpolationQualityForImageDraw(context, renderer, concreteObjectSize, layer, size);
}

FloatRect MultiImage::mapChangedRectToSource(const RenderElement& renderer, ConcreteObjectSize concreteObjectSize, const FloatRect& changedRect) const
{
    if (!m_selectedImage)
        return Image::mapChangedRectToSource(renderer, concreteObjectSize, changedRect);
    return protect(m_selectedImage)->mapChangedRectToSource(renderer, concreteObjectSize, changedRect);
}

bool MultiImage::containsCurrentColor() const
{
    return m_selectedImage && protect(m_selectedImage)->containsCurrentColor();
}

} // namespace WebCore::Style
