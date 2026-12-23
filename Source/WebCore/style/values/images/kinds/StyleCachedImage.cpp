/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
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
#include "StyleCachedImage.h"

#include "BitmapImage.h"
#include "CSSImageValue.h"
#include "CachedImage.h"
#include "ContainerNodeInlines.h"
#include "DefaultSizing.h"
#include "DeprecatedCSSOMPrimitiveValue.h"
#include "GraphicsContext.h"
#include "ImageBuffer.h"
#include "ImageQualityController.h"
#include "LegacyRenderSVGResourceMasker.h"
#include "ReferencedSVGResources.h"
#include "RenderElement.h"
#include "RenderImage.h"
#include "RenderObjectInlines.h"
#include "RenderSVGResourceMasker.h"
#include "RenderView.h"
#include "SVGImage.h"
#include "SVGMaskElement.h"
#include "SVGSVGElement.h"
#include "SVGURIReference.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore::Style {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CachedImage);

Ref<CachedImage> CachedImage::create(URL&& url, Ref<CSSImageValue>&& cssValue, Resolution<> resolution)
{
    return adoptRef(*new CachedImage(WTF::move(url), WTF::move(cssValue), resolution));
}

Ref<CachedImage> CachedImage::create(const URL& url, const Ref<CSSImageValue>& cssValue, Resolution<> resolution)
{
    return CachedImage::create(URL { url }, cssValue.copyRef(), resolution);
}

Ref<CachedImage> CachedImage::create(WebCore::CachedImage& cachedImage, WTF::URL&& authoredURL, OptionSet<SVGReferencingMode> referencingModes, Resolution<> resolution)
{
    auto url = authoredURL.isNull() ? cachedImage.url() : WTF::move(authoredURL);
    return adoptRef(*new CachedImage(URL { .resolved = WTF::move(url), .modifiers = { } }, CSSImageValue::create(cachedImage), resolution, referencingModes));
}

Ref<CachedImage> CachedImage::copyOverridingResolution(CachedImage& other, Resolution<> resolution)
{
    if (other.m_resolution == resolution)
        return other;
    return adoptRef(*new CachedImage(URL { other.m_url }, other.m_cssValue.copyRef(), resolution, other.m_referencingModes));
}

CachedImage::CachedImage(URL&& url, Ref<CSSImageValue>&& cssValue, Resolution<> resolution)
    : CachedImage { WTF::move(url), WTF::move(cssValue), resolution, { SVGReferencingMode::AnimatedImageDocument, SVGReferencingMode::ResourceDocument } }
{
}

CachedImage::CachedImage(URL&& url, Ref<CSSImageValue>&& cssValue, Resolution<> resolution, OptionSet<SVGReferencingMode> referencingModes)
    : Image { Type::CachedImage }
    , m_url { WTF::move(url) }
    , m_cssValue { WTF::move(cssValue) }
    , m_referencingModes { referencingModes }
    , m_resolution { resolution }
{
    m_cachedImage = m_cssValue->cachedImage();
    if (m_cachedImage)
        m_isPending = false;
}

CachedImage::~CachedImage()
{
    if (m_cachedImage && !clients().isEmpty())
        protect(m_cachedImage)->removeClient(*this);
}

bool CachedImage::operator==(const Image& other) const
{
    auto* otherCachedImage = dynamicDowncast<CachedImage>(other);
    return otherCachedImage && equals(*otherCachedImage);
}

bool CachedImage::equals(const CachedImage& other) const
{
    if (&other == this)
        return true;
    if (m_resolution != other.m_resolution)
        return false;
    if (m_cssValue.ptr() == other.m_cssValue.ptr() || m_cssValue->equals(other.m_cssValue.get()))
        return true;
    if (m_cachedImage && m_cachedImage == other.m_cachedImage
        && m_url.resolved.fragmentIdentifier() == other.m_url.resolved.fragmentIdentifier())
        return true;
    return false;
}

URL CachedImage::url() const
{
    return m_url;
}

RefPtr<SVGSVGElement> CachedImage::svgImageRootElement(const RenderElement& renderer) const
{
    RefPtr image = dynamicDowncast<SVGImage>(protect(m_cachedImage)->image());
    if (!image)
        return nullptr;
    auto rendition = renditionOptionsForRenderer(renderer);
    auto concreteObjectSize = DefaultSizing { }.resolve(image->naturalDimensions(rendition));
    return image->rootElement(descriptorForRenderer(renderer, ImageDrawDescriptor { concreteObjectSize, WTF::move(rendition) }));
}

CheckedPtr<LegacyRenderSVGResourceContainer> CachedImage::uncheckedRenderSVGResource(TreeScope& treeScope, const AtomString& fragment) const
{
    CheckedPtr renderSVGResource = ReferencedSVGResources::referencedRenderResource(treeScope, fragment);
    m_isRenderSVGResource = !!renderSVGResource;
    return renderSVGResource;
}

CheckedPtr<LegacyRenderSVGResourceContainer> CachedImage::uncheckedRenderSVGResource(const RenderElement* renderer) const
{
    if (!renderer)
        return nullptr;

    if (!m_referencingModes.contains(SVGReferencingMode::ResourceDocument) || !contains(m_url.resolved.string(), '#')) {
        m_isRenderSVGResource = false;
        return nullptr;
    }

    if (!m_cachedImage) {
        auto fragmentIdentifier = SVGURIReference::fragmentIdentifierFromIRIString(m_url, protect(renderer->document()));
        return uncheckedRenderSVGResource(protect(renderer->treeScopeForSVGReferences()), fragmentIdentifier);
    }

    RefPtr rootElement = svgImageRootElement(*renderer);
    if (!rootElement)
        return nullptr;

    return uncheckedRenderSVGResource(protect(rootElement->treeScopeForSVGReferences()), m_url.resolved.fragmentIdentifier().toAtomString());
}

CheckedPtr<LegacyRenderSVGResourceContainer> CachedImage::legacyRenderSVGResource(const RenderElement* renderer) const
{
    if (m_isRenderSVGResource && !*m_isRenderSVGResource)
        return nullptr;
    return uncheckedRenderSVGResource(renderer);
}

RenderSVGResourceContainer* CachedImage::renderSVGResource(const RenderElement* renderer) const
{
    if (m_isRenderSVGResource)
        return nullptr;

    if (!renderer)
        return nullptr;

    if (!m_referencingModes.contains(SVGReferencingMode::ResourceDocument) || !contains(m_url.resolved.string(), '#'))
        return nullptr;

    if (!m_cachedImage) {
        if (RefPtr referencedMaskElement = ReferencedSVGResources::referencedMaskElement(protect(renderer->treeScopeForSVGReferences()), *this)) {
            if (auto* referencedMaskerRenderer = dynamicDowncast<RenderSVGResourceMasker>(referencedMaskElement->renderer()))
                return referencedMaskerRenderer;
        }
        return nullptr;
    }

    RefPtr rootElement = svgImageRootElement(*renderer);
    if (!rootElement)
        return nullptr;

    auto referencedMaskElement = ReferencedSVGResources::referencedMaskElement(protect(rootElement->treeScopeForSVGReferences()), m_url.resolved.fragmentIdentifier().toAtomString());
    if (!referencedMaskElement)
        return nullptr;

    return dynamicDowncast<RenderSVGResourceMasker>(referencedMaskElement->renderer());
}

bool CachedImage::isRenderSVGResource(const RenderElement* renderer) const
{
    return renderSVGResource(renderer) || legacyRenderSVGResource(renderer);
}

void CachedImage::load(CachedResourceLoader& loader, const ResourceLoaderOptions& options)
{
    ASSERT(m_isPending);
    m_isPending = false;
    m_cachedImage = m_cssValue->loadImage(loader, options);
    if (RefPtr resource = m_cachedImage; resource && !clients().isEmpty())
        resource->addClient(*this);
}

WebCore::CachedImage* CachedImage::cachedImage() const
{
    return m_cachedImage.get();
}

bool CachedImage::isOriginClean(SecurityOrigin& origin) const
{
    RefPtr cachedImage = m_cachedImage;
    return !cachedImage || cachedImage->isOriginClean(&origin);
}

Ref<CSSValue> CachedImage::computedStyleValue(const Style::ComputedStyle& style) const
{
    return m_cssValue->copyForComputedStyle(toCSS(m_url, style));
}

Ref<DeprecatedCSSOMValue> CachedImage::computedStyleDeprecatedCSSOMValue(CSSValuePool& pool, const Style::ComputedStyle& style, CSSStyleDeclaration& owner) const
{
    // We expose CachedImage as just the URI primitive values in the DeprecatedCSSOM to maintain existing behavior.
    return createDeprecatedCSSOMValue(pool, style, owner, m_url);
}

bool CachedImage::canRender(const RenderElement* renderer) const
{
    if (isRenderSVGResource(renderer))
        return true;
    if (!m_cachedImage)
        return false;
    return protect(m_cachedImage)->canRender();
}

bool CachedImage::isPending() const
{
    return m_isPending;
}

bool CachedImage::isLoaded(const RenderElement* renderer) const
{
    if (isRenderSVGResource(renderer))
        return true;
    if (!m_cachedImage)
        return false;
    return m_cachedImage->isLoaded();
}

bool CachedImage::errorOccurred() const
{
    if (!m_cachedImage)
        return false;
    return m_cachedImage->errorOccurred();
}

NaturalDimensions CachedImage::naturalDimensions(const RenderElement& renderer, const ImageSizingContext&) const
{
    if (isRenderSVGResource(&renderer))
        return NaturalDimensions::none();

    RefPtr cachedImage = m_cachedImage;
    if (!cachedImage)
        return NaturalDimensions::none();

    return cachedImage->naturalDimensions(renditionOptionsForRenderer(renderer), usedOrientation(renderer.imageOrientation()));
}

WebCore::ImageOrientation CachedImage::usedOrientation(WebCore::ImageOrientation orientation) const
{
    return (m_cachedImage && protect(m_cachedImage)->allowsOrientationOverride()) ? orientation : WebCore::ImageOrientation::Orientation::FromImage;
}

ImageRenditionOptions CachedImage::renditionOptionsForRenderer(const RenderElement& renderer) const
{
    Ref document = renderer.document();
    if (!m_parsedURL)
        m_parsedURL = ParsedImageURL { m_url.resolved, document->cssParserContext() };

    CheckedRef style = renderer.style();
    auto rendition = ImageRenditionOptions::forStyle(document, style.ptr(), *m_parsedURL, borrow(m_url.modifiers.linkParameters.value)->span());
    rendition.deviceScaleFactor = document->deviceScaleFactor();
    return rendition;
}

void CachedImage::didAddFirstClient()
{
    if (RefPtr resource = m_cachedImage)
        resource->addClient(*this);
}

void CachedImage::didRemoveLastClient()
{
    if (RefPtr resource = m_cachedImage)
        resource->removeClient(*this);
}

void CachedImage::sendInitialNotifications(ImageClient& client, const Image& shownImage) const
{
    RefPtr resource = m_cachedImage;
    if (!resource)
        return;
    if (RefPtr image = resource->hasImage() ? resource->image() : nullptr) {
        if (image->hasSomethingToDraw())
            client.imageChanged(shownImage);
        image->startAnimationAsynchronously();
    }
    if (!resource->isLoading() && !resource->stillNeedsLoad())
        client.imageFinishedLoading(shownImage);
}

void CachedImage::addClientWaitingForAsyncDecoding(ImageClient&)
{
    if (m_cachedImage)
        protect(m_cachedImage)->addClientWaitingForAsyncDecoding(*this);
}

bool CachedImage::isClientWaitingForAsyncDecoding(const ImageClient&) const
{
    return m_cachedImage && m_cachedImage->isClientWaitingForAsyncDecoding(*this);
}

void CachedImage::removeAllClientsWaitingForAsyncDecoding()
{
    if (m_cachedImage)
        protect(m_cachedImage)->removeAllClientsWaitingForAsyncDecoding();
}

void CachedImage::notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    clients().imageFinishedLoading(*this);
}

void CachedImage::imageChanged(WebCore::CachedImage*, const IntRect* changedRect)
{
    clients().imageChanged(*this, changedRect);
}

bool CachedImage::allowsAnimation() const
{
    return clients().allowsImageAnimation(*this);
}

bool CachedImage::canDestroyDecodedData() const
{
    return !clients().isShowingImageVisibly(*this);
}

VisibleInViewportState CachedImage::imageFrameAvailable(WebCore::CachedImage&, ImageAnimatingState animatingState, const IntRect* changedRect)
{
    bool isVisible = clients().frameAvailable(*this, animatingState == ImageAnimatingState::Yes, changedRect);
    return isVisible ? VisibleInViewportState::Yes : VisibleInViewportState::No;
}

VisibleInViewportState CachedImage::imageVisibleInViewport(const Document& document) const
{
    return clients().isShowingImageVisiblyInDocument(*this, document) ? VisibleInViewportState::Yes : VisibleInViewportState::No;
}

void CachedImage::imageContentChanged(WebCore::CachedImage&)
{
    clients().imageContentChanged(*this);
}

void CachedImage::scheduleRenderingUpdateForImage(WebCore::CachedImage&)
{
    clients().scheduleRenderingUpdateForImage(*this);
}

bool CachedImage::hasImage() const
{
    if (!m_cachedImage)
        return false;
    return m_cachedImage->hasImage();
}

bool CachedImage::hasDecodedImage() const
{
    return m_cachedImage && !m_cachedImage->errorOccurred() && m_cachedImage->hasImage();
}

RefPtr<WebCore::Image> CachedImage::resolvedImage() const
{
    ASSERT(!m_isPending);

    if (!m_cachedImage)
        return nullptr;

    return protect(m_cachedImage)->image();
}

CachedImage::ReferencedSVGResource CachedImage::referencedSVGResource(const RenderElement& renderer) const
{
    if (CheckedPtr resource = renderSVGResource(&renderer))
        return { resource.get(), nullptr };

    CheckedPtr legacyResource = legacyRenderSVGResource(&renderer);
    return { nullptr, legacyResource.get() };
}

ImageDrawResult CachedImage::drawSVGResource(GraphicsContext& context, const ReferencedSVGResource& referenced, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& source) const
{
    if (CheckedPtr masker = dynamicDowncast<RenderSVGResourceMasker>(referenced.resource.get())) {
        if (masker->drawContentIntoContext(context, destination, source, descriptor))
            return ImageDrawResult::DidDraw;
    }

    if (CheckedPtr masker = dynamicDowncast<LegacyRenderSVGResourceMasker>(referenced.legacyResource.get())) {
        if (masker->drawContentIntoContext(context, destination, source, descriptor))
            return ImageDrawResult::DidDraw;
    }

    return ImageDrawResult::DidNothing;
}

ImageDrawResult CachedImage::drawSVGResourceAsPattern(GraphicsContext& context, const ReferencedSVGResource& referenced, const ImageDrawDescriptor& descriptor, const FloatSize& size, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing) const
{
    RefPtr imageBuffer = context.createImageBuffer(size);
    if (!imageBuffer)
        return ImageDrawResult::DidNothing;

    auto imageRect = FloatRect { { }, size };
    auto result = drawSVGResource(imageBuffer->context(), referenced, descriptor, imageRect, imageRect);

    context.drawPattern(*imageBuffer, destination, tile, patternTransform, phase, spacing, descriptor.rasterDrawingOptions());
    return result;
}

static std::optional<FloatSize> fixedContentSize(const WebCore::Image& image, const ImageRenditionOptions& rendition, WebCore::ImageOrientation orientation = WebCore::ImageOrientation::Orientation::FromImage)
{
    if (image.usesConcreteObjectSizeAsViewport())
        return std::nullopt;

    auto naturalDimensions = image.naturalDimensions(rendition, orientation);
    if (!naturalDimensions.width || !naturalDimensions.height)
        return std::nullopt;
    return FloatSize { *naturalDimensions.width, *naturalDimensions.height };
}

NODELETE static ConcreteObjectSize viewportSize(const RenderElement& renderer, ConcreteObjectSize concreteObjectSize)
{
    auto zoom = renderer.style().usedZoom();
    return ConcreteObjectSize::fixed(concreteObjectSize.size() * concreteObjectSize.zoom() / zoom, zoom);
}

ConcreteObjectSize CachedImage::concreteSizeToDrawAt(const WebCore::Image& image, const RenderElement& renderer, const ImageDrawDescriptor& descriptor) const
{
    if (auto size = fixedContentSize(image, descriptor.rendition, descriptor.orientation))
        return ConcreteObjectSize::fixed(*size);
    return viewportSize(renderer, descriptor.concreteObjectSize);
}

NaturalDimensions CachedImage::tileNaturalDimensions(const WebCore::Image& image, const ImageRenditionOptions& rendition) const
{
    if (image.usesConcreteObjectSizeAsViewport())
        return NaturalDimensions::none();
    return image.naturalDimensions(rendition);
}

ImageDrawResult CachedImage::draw(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& source, bool) const
{
    if (isPending())
        return ImageDrawResult::DidNothing;

    if (auto referenced = referencedSVGResource(renderer))
        return drawSVGResource(context, referenced, descriptor, destination, source);

    RefPtr image = resolvedImage();
    if (!image || !image->hasSomethingToDraw())
        return ImageDrawResult::DidNothing;

    ImageDrawDescriptor imageDescriptor { descriptor, usedOrientation(descriptor.orientation) };
    auto concreteObjectSize = descriptor.concreteObjectSize;
    if (auto size = fixedContentSize(*image, imageDescriptor.rendition, imageDescriptor.orientation))
        return drawResolved(context, renderer, *image, ImageDrawDescriptor { imageDescriptor, ConcreteObjectSize::fixed(*size) }, destination, mapSourceToSize(source, concreteObjectSize, *size));
    return drawResolved(context, renderer, *image, ImageDrawDescriptor { imageDescriptor, viewportSize(renderer, concreteObjectSize) }, destination, source);
}

ImageDrawResult CachedImage::drawAsPattern(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing, bool) const
{
    if (context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    auto concreteObjectSize = descriptor.concreteObjectSize;
    if (auto referenced = referencedSVGResource(renderer))
        return drawSVGResourceAsPattern(context, referenced, descriptor, concreteObjectSize.size() * concreteObjectSize.zoom(), destination, tile, patternTransform, phase, spacing);

    RefPtr image = resolvedImage();
    if (!image)
        return ImageDrawResult::DidNothing;

    ImageDrawDescriptor imageDescriptor { descriptor, usedOrientation(descriptor.orientation) };
    imageDescriptor.concreteObjectSize = concreteSizeToDrawAt(*image, renderer, imageDescriptor);
    return drawResolvedAsPattern(context, renderer, *image, imageDescriptor, destination, tile, patternTransform, phase, spacing);
}

ImageDrawResult CachedImage::drawTiled(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatPoint& phase, const FloatSize& tileSize, const FloatSize& spacing, bool) const
{
    if (context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    if (auto referenced = referencedSVGResource(renderer)) {
        return drawTiledUsing(context, NaturalDimensions::none(), [&](GraphicsContext& context, ConcreteObjectSize, const FloatRect& destination, const FloatRect& source) {
            return drawSVGResource(context, referenced, descriptor, destination, source);
        }, [&](GraphicsContext& context, ConcreteObjectSize tileConcreteObjectSize, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing) {
            return drawSVGResourceAsPattern(context, referenced, descriptor, tileConcreteObjectSize.size(), destination, tile, patternTransform, phase, spacing);
        }, ImageDrawDescriptor { descriptor, ConcreteObjectSize::fixed(tileSize) }, destination, phase, tileSize, spacing);
    }

    RefPtr image = resolvedImage();
    if (!image)
        return ImageDrawResult::DidNothing;

    ImageDrawDescriptor imageDescriptor { descriptor, usedOrientation(descriptor.orientation) };
    imageDescriptor.concreteObjectSize = concreteSizeToDrawAt(*image, renderer, imageDescriptor);
    return drawResolvedTiled(context, renderer, *image, tileNaturalDimensions(*image, imageDescriptor.rendition), imageDescriptor, destination, phase, tileSize, spacing);
}

ImageDrawResult CachedImage::drawNinePiece(GraphicsContext& context, const RenderElement& renderer, const ImageDrawDescriptor& descriptor, const NinePieceGeometry& geometry) const
{
    if (context.paintingDisabled())
        return ImageDrawResult::DidNothing;

    auto concreteObjectSize = descriptor.concreteObjectSize;
    if (auto referenced = referencedSVGResource(renderer)) {
        ImageDrawDescriptor patternDescriptor { concreteObjectSize, descriptor.rendition, descriptor.compositeOperator };
        return drawNinePieceUsing(context, [&](GraphicsContext& context, ConcreteObjectSize, const FloatRect& destination, const FloatRect& source) {
            return drawSVGResource(context, referenced, descriptor, destination, source);
        }, [&](GraphicsContext& context, ConcreteObjectSize pieceConcreteObjectSize, const FloatRect& destination, const FloatRect& tile, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing) {
            return drawSVGResourceAsPattern(context, referenced, patternDescriptor, pieceConcreteObjectSize.size(), destination, tile, patternTransform, phase, spacing);
        }, ConcreteObjectSize::fixed(concreteObjectSize.size() * concreteObjectSize.zoom()), geometry);
    }

    RefPtr image = resolvedImage();
    if (!image)
        return ImageDrawResult::DidNothing;

    ImageDrawDescriptor imageDescriptor { descriptor, usedOrientation(descriptor.orientation) };
    imageDescriptor.concreteObjectSize = concreteSizeToDrawAt(*image, renderer, imageDescriptor);
    return drawResolvedNinePiece(context, renderer, *image, imageDescriptor, geometry);
}

bool CachedImage::currentFrameIsComplete(const RenderElement*) const
{
    return m_cachedImage && protect(m_cachedImage)->currentFrameIsComplete();
}

Resolution<> CachedImage::imageResolution() const
{
    // "If the image reference is for a raster image, it also specifies the image's natural resolution".
    // https://drafts.csswg.org/css-images-4/#image-set-notation
    if (drawsSVGImage())
        return 1;
    return m_resolution;
}

bool CachedImage::knownToBeOpaque(const RenderElement&) const
{
    return m_cachedImage && protect(m_cachedImage)->currentFrameKnownToBeOpaque();
}

bool CachedImage::canDraw(const RenderElement& renderer) const
{
    if (m_isPending)
        return false;
    if (renderSVGResource(&renderer) || legacyRenderSVGResource(&renderer))
        return true;
    RefPtr image = m_cachedImage ? protect(m_cachedImage)->image() : nullptr;
    return image && image->hasSomethingToDraw();
}

bool CachedImage::canDrawAtSize(const RenderElement& renderer, const FloatSize& size) const
{
    return !size.isEmpty() && canDraw(renderer);
}

RefPtr<NativeImage> CachedImage::nativeImage(const RenderElement& renderer, const ImageDrawDescriptor& descriptor, float resolutionScale) const
{
    if (!referencedSVGResource(renderer)) {
        if (RefPtr bitmapImage = dynamicDowncast<BitmapImage>(resolvedImage()); bitmapImage && bitmapImage->canUseNativeImageAsIs(usedOrientation(descriptor.orientation)))
            return bitmapImage->nativeImage();
    }
    return Image::nativeImage(renderer, descriptor, resolutionScale);
}

std::optional<IntPoint> CachedImage::hotSpot() const
{
    RefPtr image = resolvedImage();
    return image ? image->hotSpot() : std::nullopt;
}

ColorSpace CachedImage::colorSpace(const ColorSpace& defaultColorSpace) const
{
    if (m_isPending)
        return defaultColorSpace;
    RefPtr image = resolvedImage();
    return image ? image->colorSpace(defaultColorSpace) : defaultColorSpace;
}

bool CachedImage::drawsSVGImage() const
{
    RefPtr image = m_cachedImage ? protect(m_cachedImage)->image() : nullptr;
    return image && image->drawsSVGImage();
}

bool CachedImage::hasHDRContent() const
{
    return m_cachedImage && protect(m_cachedImage)->hasHDRContent();
}

WTF::String CachedImage::accessibilityDescription() const
{
    return m_cachedImage ? protect(m_cachedImage)->accessibilityDescription() : WTF::String();
}

bool CachedImage::isAnimated() const
{
    return m_cachedImage ? protect(m_cachedImage)->isAnimated() : false;
}

void CachedImage::startAnimation()
{
    if (m_cachedImage)
        protect(m_cachedImage)->startAnimation();
}

void CachedImage::stopAnimation()
{
    if (m_cachedImage)
        protect(m_cachedImage)->stopAnimation();
}

void CachedImage::clearAnimationOverride()
{
    if (m_cachedImage)
        protect(m_cachedImage)->clearAnimationOverride();
}

void CachedImage::resetAnimation()
{
    if (m_cachedImage)
        protect(m_cachedImage)->resetAnimation();
}

DecodingMode CachedImage::decodingModeForImageDraw(const RenderBoxModelObject& renderer, const PaintInfo& paintInfo) const
{
    if (!m_cachedImage || renderSVGResource(&renderer) || legacyRenderSVGResource(&renderer))
        return Image::decodingModeForImageDraw(renderer, paintInfo);
    return renderer.decodingModeForImageDraw(*protect(protect(m_cachedImage)->image()), paintInfo);
}

InterpolationQuality CachedImage::interpolationQualityForImageDraw(GraphicsContext& context, const RenderElement& renderer, ConcreteObjectSize concreteObjectSize, const void* layer, const LayoutSize& size) const
{
    if (!m_cachedImage || renderSVGResource(&renderer) || legacyRenderSVGResource(&renderer))
        return Image::interpolationQualityForImageDraw(context, renderer, concreteObjectSize, layer, size);
    auto contentSize = fixedContentSize(*protect(protect(m_cachedImage)->image()), renditionOptionsForRenderer(renderer));
    if (!contentSize)
        return InterpolationQuality::Default;
    return ImageQualityController::chooseInterpolationQuality(context, renderer, IntSize(*contentSize), layer, size);
}

FloatRect CachedImage::mapChangedRectToSource(const RenderElement& renderer, ConcreteObjectSize concreteObjectSize, const FloatRect& changedRect) const
{
    if (isPending())
        return Image::mapChangedRectToSource(renderer, concreteObjectSize, changedRect);

    RefPtr image = resolvedImage();
    if (!image)
        return Image::mapChangedRectToSource(renderer, concreteObjectSize, changedRect);

    if (auto size = fixedContentSize(*image, renditionOptionsForRenderer(renderer), usedOrientation(renderer.imageOrientation())))
        return mapSizeToSource(changedRect, *size, concreteObjectSize);
    return mapSizeToSource(changedRect, viewportSize(renderer, concreteObjectSize).size(), concreteObjectSize);
}

bool CachedImage::usesDataProtocol() const
{
    return m_url.resolved.protocolIsData();
}

} // namespace WebCore::Style
