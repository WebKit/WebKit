/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "SVGImageIntrinsicSizing.h"

#include "CachedImage.h"
#include "GraphicsContext.h"
#include "Image.h"
#include "ImageDrawDescriptor.h"
#include "RenderElement.h"
#include "RenderObjectInlines.h"
#include "SVGImageElement.h"
#include "SVGImageElementSizing.h"
#include "SVGLengthContext.h"
#include "SVGPreserveAspectRatioValue.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleImage.h"

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {

struct SVGImageIntrinsicSizing {
    FloatSize size;
    std::optional<FloatSize> ratio;
};

// CSS Images Level 3 default sizing algorithm for <svg:image> sources.
// https://www.w3.org/TR/css-images-3/#default-sizing-algorithm
//
// The ratio is only set for a real intrinsic aspect ratio, not for the 300x150 fallback: callers must not
// resolve 'auto' dimensions against a fallback ratio, or they get the wrong size.
static SVGImageIntrinsicSizing resolveSVGImageIntrinsicSizing(const Style::Image& styleImage, const RenderElement& renderer)
{
    RefPtr cachedImage = styleImage.cachedImage();
    if (!cachedImage)
        return { };

    auto naturalDimensions = cachedImage->naturalDimensions(styleImage.renditionOptionsForRenderer(renderer));

    RefPtr image = cachedImage->image();

    // Raster (non-SVG) sources: the intrinsic size *is* the ratio.
    if (!image || !image->isSVGImage()) {
        auto size = naturalDimensions.width && naturalDimensions.height ? FloatSize { *naturalDimensions.width, *naturalDimensions.height } : FloatSize { };
        size.scale(renderer.style().usedZoom());
        return { size, size.isEmpty() ? std::nullopt : std::make_optional(size) };
    }

    auto concreteObjectSize = SVGImageElementSizing { }.resolve(naturalDimensions);

    return { concreteObjectSize.size(), naturalDimensions.aspectRatio };
}

FloatRect calculateSVGImageObjectBoundingBox(const SVGImageElement& imageElement, const RenderElement& renderer, const Style::Image* styleImage)
{
    SVGImageIntrinsicSizing sizing;
    if (styleImage)
        sizing = resolveSVGImageIntrinsicSizing(*styleImage, renderer);

    CheckedRef style = renderer.style();

    SVGLengthContext lengthContext(&imageElement);

    auto& width = style->width();
    auto& height = style->height();
    auto usedZoom = style->usedZoomForLength();

    float concreteWidth;
    if (!width.isAuto())
        concreteWidth = lengthContext.valueForLength(width, usedZoom, SVGLengthMode::Width);
    else if (!height.isAuto() && sizing.ratio)
        concreteWidth = lengthContext.valueForLength(height, usedZoom, SVGLengthMode::Height) * sizing.ratio->width() / sizing.ratio->height();
    else
        concreteWidth = sizing.size.width();

    float concreteHeight;
    if (!height.isAuto())
        concreteHeight = lengthContext.valueForLength(height, usedZoom, SVGLengthMode::Height);
    else if (!width.isAuto() && sizing.ratio)
        concreteHeight = lengthContext.valueForLength(width, usedZoom, SVGLengthMode::Width) * sizing.ratio->height() / sizing.ratio->width();
    else
        concreteHeight = sizing.size.height();

    return { imageElement.x().value(lengthContext), imageElement.y().value(lengthContext), concreteWidth, concreteHeight };
}

static NaturalDimensions calculateSVGImageNaturalDimensions(const Style::Image& styleImage, const RenderElement& renderer)
{
    if (styleImage.errorOccurred()) {
        if (RefPtr cachedImage = styleImage.cachedImage()) {
            if (RefPtr image = cachedImage->image())
                return image->naturalDimensions(styleImage.renditionOptionsForRenderer(renderer), renderer.imageOrientation());
        }
    }
    return styleImage.naturalDimensions(renderer, SVGImageElementSizing { });
}

SVGImagePlacement calculateSVGImagePlacement(const Style::Image& styleImage, const RenderElement& renderer, const SVGPreserveAspectRatioValue& preserveAspectRatio, const FloatRect& positioningRectangle)
{
    // "The dimensions of the positioning rectangle ... define the specified size for the embedded object. A concrete
    // object size and final position must be determined for the object using the Default Sizing Algorithm"
    // https://svgwg.org/svg2-draft/embedded.html#Placement
    // FIXME: Apply 'object-fit' and 'object-position'.
    auto concreteObjectSize = styleImage.negotiate(renderer, SVGImageElementSizing { { positioningRectangle.width(), positioningRectangle.height() } });
    FloatRect objectRect { positioningRectangle.location(), concreteObjectSize.size() };

    // "The 'preserveAspectRatio' attribute determines how the referenced image is scaled and positioned to fit into
    // the concrete object size."
    // https://svgwg.org/svg2-draft/embedded.html#ImageElement
    auto imageRenderingRectangle = [&] -> FloatRect {
        auto naturalDimensions = calculateSVGImageNaturalDimensions(styleImage, renderer);
        auto naturalAspectRatio = naturalDimensions.width && naturalDimensions.height ? std::optional<FloatSize> { { *naturalDimensions.width, *naturalDimensions.height } } : naturalDimensions.aspectRatio;
        if (!naturalAspectRatio || naturalAspectRatio->isEmpty() || objectRect.isEmpty())
            return objectRect;

        auto transform = preserveAspectRatio.getCTM(0, 0, naturalAspectRatio->width(), naturalAspectRatio->height(), objectRect.width(), objectRect.height());
        auto rectangle = transform.mapRect(FloatRect { { }, *naturalAspectRatio });
        rectangle.moveBy(objectRect.location());
        return rectangle;
    }();

    auto destination = intersection(imageRenderingRectangle, positioningRectangle);
    return { imageRenderingRectangle, destination, { destination.location() - toFloatSize(imageRenderingRectangle.location()), destination.size() } };
}

ImageDrawDescriptor calculateSVGImageDrawDescriptor(const Style::Image& styleImage, RenderElement& renderer, GraphicsContext& context, const FloatSize& imageRenderingSize, const FloatSize& destinationSize, OptionSet<PaintBehavior> paintBehavior)
{
#if ENABLE(ADAPTIVE_DARK_MODE)
    auto invertContent = [&] {
        if (styleImage.drawsSVGImage())
            return AXCustomColorModeController::shouldInvertSVGImage(renderer, styleImage) ? InvertContent::Yes : InvertContent::No;
        if (AXCustomColorModeController::shouldForceInvertBitmapImage(renderer, styleImage))
            return InvertContent::Forced;
        return AXCustomColorModeController::shouldInvertContentImage(renderer, destinationSize) ? InvertContent::Yes : InvertContent::No;
    };
#endif

    Ref settings = renderer.settings();
    auto concreteObjectSize = ConcreteObjectSize::fixed(imageRenderingSize);
    return ImageDrawDescriptor {
        concreteObjectSize,
        styleImage.renditionOptionsForRenderer(renderer),
        IgnoreRootPreserveAspectRatio::Yes,
        renderer.imageOrientation(),
        styleImage.interpolationQualityForImageDraw(context, renderer, concreteObjectSize, &styleImage, LayoutSize(destinationSize)),
        settings->imageSubsamplingEnabled() ? AllowImageSubsampling::Yes : AllowImageSubsampling::No,
        settings->showDebugBorders() ? ShowDebugBackground::Yes : ShowDebugBackground::No,
        settings->hdrAcceleratedApplyGainMapEnabled() ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No,
        paintBehavior.contains(PaintBehavior::DrawsHDRContent) ? DrawsHDRContent::Yes : DrawsHDRContent::No,
        renderer.style().dynamicRangeLimit().toPlatformDynamicRangeLimit(),
#if ENABLE(ADAPTIVE_DARK_MODE)
        invertContent(),
#endif
    };
}

} // namespace WebCore
