/*
 * Copyright (C) 2006 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Google, Inc.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved. 
 * Copyright (C) 2020, 2021, 2022 Igalia S.L.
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
#include "RenderSVGForeignObject.h"

#include "BlockPainter.h"
#include "GraphicsContext.h"
#include "HitTestResult.h"
#include "LayoutRepainter.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderLayer.h"
#include "RenderObject.h"
#include "RenderObjectNode.h"
#include "RenderSVGBlockInlines.h"
#include "RenderView.h"
#include "SVGElementTypeHelpers.h"
#include "SVGForeignObjectElement.h"
#include "SVGRenderSupport.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TransformState.h"
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGForeignObject);

RenderSVGForeignObject::RenderSVGForeignObject(SVGForeignObjectElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGBlock(Type::SVGForeignObject, element, WTF::move(style))
{
    ASSERT(isRenderSVGForeignObject());
}

RenderSVGForeignObject::~RenderSVGForeignObject() = default;

SVGForeignObjectElement& RenderSVGForeignObject::foreignObjectElement() const
{
    return downcast<SVGForeignObjectElement>(RenderSVGBlock::graphicsElement());
}

void RenderSVGForeignObject::paint(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // No visibility check: each CSS box checks its own visibility.
    if (paintInfo.context().paintingDisabled() || !paintInfo.shouldPaintWithinRoot(*this))
        return;

    if (style().display() == Style::DisplayType::None)
        return;

    if (paintInfo.phase == PaintPhase::ClippingMask) {
        paintSVGClippingMask(paintInfo, objectBoundingBox());
        return;
    }

    auto adjustedPaintOffset = paintOffset + location();
    if (paintInfo.phase == PaintPhase::Mask) {
        paintSVGMask(paintInfo, adjustedPaintOffset);
        return;
    }

    GraphicsContextStateSaver stateSaver(paintInfo.context());
    paintInfo.context().translate(adjustedPaintOffset.x(), adjustedPaintOffset.y());
    Paint::BlockPainter::paint(*this, paintInfo, paintOffset);
}

void RenderSVGForeignObject::updateLogicalWidth()
{
    auto viewportRect = enclosingLayoutRect(m_viewport);
    setLogicalWidth(writingMode().isHorizontal() ? viewportRect.width() : viewportRect.height());
}

RenderBox::LogicalExtentComputedValues RenderSVGForeignObject::computeLogicalHeight(LayoutUnit, LayoutUnit logicalTop) const
{
    auto viewportRect = enclosingLayoutRect(m_viewport);
    return { writingMode().isHorizontal() ? viewportRect.height() : viewportRect.width(), logicalTop, ComputedMarginValues() };
}

void RenderSVGForeignObject::layout()
{
    StackStats::LayoutCheckPoint layoutCheckPoint;
    ASSERT(needsLayout());

    LayoutRepainter repainter(*this);

    GCKeepAliveRef useForeignObjectElement = foreignObjectElement();
    SVGLengthContext lengthContext(useForeignObjectElement.ptr());
    CheckedRef usedStyle = style();
    auto usedZoom = usedStyle->usedZoomForLength();

    // Cache viewport boundaries
    auto x = lengthContext.valueForLength(usedStyle->x(), usedZoom, SVGLengthMode::Width);
    auto y = lengthContext.valueForLength(usedStyle->y(), usedZoom, SVGLengthMode::Height);
    auto width = std::max(0.0f, lengthContext.valueForLength(usedStyle->width(), usedZoom, SVGLengthMode::Width));
    auto height = std::max(0.0f, lengthContext.valueForLength(usedStyle->height(), usedZoom, SVGLengthMode::Height));
    m_viewport = { x, y, width, height };

    RenderSVGBlock::layout();
    ASSERT(!needsLayout());

    setLocation(enclosingLayoutRect(m_viewport).location());
    updateTransform();

    repainter.repaintAfterLayout();
}

LayoutRect RenderSVGForeignObject::overflowClipRect(const LayoutPoint& location, OverlayScrollbarSizeRelevancy, PaintPhase) const
{
    return enclosingLayoutRect(LayoutRect { location, m_viewport.size() });
}

void RenderSVGForeignObject::updateFromStyle()
{
    RenderSVGBlock::updateFromStyle();

    if (SVGRenderSupport::isOverflowHidden(*this))
        setHasNonVisibleOverflow();
}

void RenderSVGForeignObject::applyTransform(TransformationMatrix& transform, const Style::ComputedStyle& style, const FloatRect& boundingBox, OptionSet<Style::TransformResolverOption> options) const
{
    applySVGTransform(transform, foreignObjectElement(), style, boundingBox, std::nullopt, std::nullopt, options);
}

}
