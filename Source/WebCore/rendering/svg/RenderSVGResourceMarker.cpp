/*
 * Copyright (C) 2004, 2005, 2007, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007, 2008 Rob Buis <buis@kde.org>
 * Copyright (C) Research In Motion Limited 2009-2010. All rights reserved.
 * Copyright (C) 2022, 2023, 2024 Igalia S.L.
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
#include "RenderSVGResourceMarker.h"

#include "Element.h"
#include "ElementIterator.h"
#include "FloatPoint.h"
#include "Image.h"
#include "ImageBuffer.h"
#include "IntRect.h"
#include "RenderLayer.h"
#include "RenderLayerInlines.h"
#include "RenderSVGModelObjectInlines.h"
#include "RenderSVGResourceMarkerInlines.h"
#include "SVGElementTypeHelpers.h"
#include "SVGGraphicsElement.h"
#include "SVGLengthContext.h"
#include "StyleTransformResolver.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGResourceMarker);

RenderSVGResourceMarker::RenderSVGResourceMarker(SVGMarkerElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGResourceContainer(Type::SVGResourceMarker, element, WTF::move(style))
{
}

RenderSVGResourceMarker::~RenderSVGResourceMarker() = default;

void RenderSVGResourceMarker::invalidateMarker()
{
    // Repainting all clients is sufficient to handle invalidation.
    repaintAllClients();
}

FloatRect RenderSVGResourceMarker::computeViewport() const
{
    GCKeepAliveRef useMarkerElement = markerElement();
    SVGLengthContext lengthContext(useMarkerElement.ptr());
    return { 0, 0, useMarkerElement->markerWidth().value(lengthContext), useMarkerElement->markerHeight().value(lengthContext) };
}

bool RenderSVGResourceMarker::updateLayoutSizeIfNeeded()
{
    auto previousViewportSize = viewportSize();
    m_viewport = computeViewport();
    return selfNeedsLayout() || previousViewportSize != viewportSize();
}

void RenderSVGResourceMarker::layout()
{
    // RenderSVGResourceContainer inherits from RenderSVGHiddenContainer which has a no-op layout() implementation.
    // Markers are always painted indirectly, but their children need to be laid out such as they would be regular
    // children of a SVG container element, thus skip RenderSVGHiddenContainer::layout() and use RenderSVGContainer::layout().
    RenderSVGContainer::layout();
}

void RenderSVGResourceMarker::updateFromStyle()
{
    RenderSVGContainer::updateFromStyle();

    if (SVGRenderSupport::isOverflowHidden(*this))
        setHasNonVisibleOverflow();
}

void RenderSVGResourceMarker::updateSupplementalTransform()
{
    GCKeepAliveRef markerElement = this->markerElement();
    if (markerElement->hasAttribute(SVGNames::viewBoxAttr) && !markerElement->hasEmptyViewBox()) {
        auto viewportSize = this->viewportSize();
        m_supplementalTransform = markerElement->viewBoxToViewTransform(viewportSize.width(), viewportSize.height());
    } else
        m_supplementalTransform.makeIdentity();
}

void RenderSVGResourceMarker::updateLayerTransform()
{
    // An empty viewBox disables the rendering -- dirty the visible descendant status!
    if (hasLayer()) {
        GCKeepAliveRef markerElement = this->markerElement();
        if (markerElement->hasAttribute(SVGNames::viewBoxAttr) && markerElement->hasEmptyViewBox())
            layer()->dirtyVisibleContentStatus();
    }

    RenderSVGContainer::updateLayerTransform();
}

void RenderSVGResourceMarker::applyTransform(TransformationMatrix& transform, const Style::ComputedStyle& style, const FloatRect& boundingBox, OptionSet<Style::TransformResolverOption> options) const
{
    // This code resembles RenderLayerModelObject::applySVGTransform(), but supporting non-SVGGraphicsElement derived elements,
    // such as SVGMarkerElement, that do not allow user-specified transformations (no SMIL, no SVG/CSS transformations) - only
    // the marker-induced transformations when applying markers to path elements.

    Style::TransformResolver transformResolver { transform, style };

    FloatPoint3D originTranslate;
    if (options.contains(Style::TransformResolverOption::TransformOrigin) && !m_supplementalTransform.isIdentityOrTranslation())
        originTranslate = transformResolver.computeTransformOrigin(boundingBox);

    transformResolver.applyTransformOrigin(originTranslate);
    transform.multiplyAffineTransform(m_supplementalTransform);
    transformResolver.unapplyTransformOrigin(originTranslate);
}

LayoutRect RenderSVGResourceMarker::overflowClipRect(const LayoutPoint& location, OverlayScrollbarSizeRelevancy, PaintPhase) const
{
    GCKeepAliveRef useMarkerElement = markerElement();

    auto clipRect = enclosingLayoutRect(viewport());
    if (useMarkerElement->hasAttribute(SVGNames::viewBoxAttr)) {
        if (useMarkerElement->hasEmptyViewBox())
            return { };

        if (!m_supplementalTransform.isIdentity())
            clipRect = enclosingLayoutRect(m_supplementalTransform.inverse().value_or(AffineTransform { }).mapRect(viewport()));
    }

    clipRect.moveBy(location);
    return clipRect;
}

AffineTransform RenderSVGResourceMarker::computeMarkerTransform(const FloatPoint& origin, float autoAngle, float strokeWidth) const
{
    AffineTransform transform;
    transform.translate(origin);
    transform.rotate(angle().value_or(autoAngle));

    // The 'referencePoint()' coordinate maps to SVGs refX/refY, given in coordinates relative to the viewport established by the marker
    auto mappedOrigin = m_supplementalTransform.mapPoint(referencePoint());

    if (markerUnits() == SVGMarkerUnitsType::StrokeWidth)
        transform.scaleNonUniform(strokeWidth, strokeWidth);

    transform.translate(-mappedOrigin);
    return transform;
}

FloatRect RenderSVGResourceMarker::computeMarkerBoundingBox(const SVGBoundingBoxComputation::DecorationOptions& options, const AffineTransform& markerTransform) const
{
    SVGBoundingBoxComputation boundingBoxComputation(*this);
    auto boundingBox = boundingBoxComputation.computeDecoratedBoundingBox(options);

    // Map repaint rect into parent coordinate space, in which the marker boundaries have to be evaluated
    return markerTransform.mapRect(m_supplementalTransform.mapRect(boundingBox));
}

}
