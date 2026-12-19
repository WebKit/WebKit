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

#pragma once

#include "FloatRect.h"
#include "PaintPhase.h"

namespace WebCore {

class CachedImage;
class GraphicsContext;
class RenderElement;
class SVGImageElement;
class SVGPreserveAspectRatioValue;
struct ImageDrawDescriptor;
struct NaturalDimensions;

namespace Style {
class ComputedStyle;
class Image;
}

// Resolves the <svg:image> object bounding box from the CSS 'width' / 'height' computed values and
// the source's intrinsic sizing, per SVG 2 §12.2. Shared by the LBSE and legacy SVG renderers.
FloatRect calculateSVGImageObjectBoundingBox(const SVGImageElement&, const Style::ComputedStyle&, CachedImage*);

// https://svgwg.org/svg2-draft/embedded.html#Placement
struct SVGImagePlacement {
    // https://svgwg.org/svg2-draft/embedded.html#TermImageRenderingRectangle
    FloatRect imageRenderingRectangle;
    FloatRect destination;
    FloatRect source;
};
SVGImagePlacement calculateSVGImagePlacement(const Style::Image&, const RenderElement&, const SVGPreserveAspectRatioValue&, const FloatRect& positioningRectangle);
ImageDrawDescriptor calculateSVGImageDrawDescriptor(const Style::Image&, RenderElement&, GraphicsContext&, const FloatSize& imageRenderingSize, const FloatSize& destinationSize, OptionSet<PaintBehavior>);

} // namespace WebCore
