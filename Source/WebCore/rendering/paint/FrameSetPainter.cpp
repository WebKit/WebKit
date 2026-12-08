/**
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Simon Hausmann <hausmann@kde.org>
 *           (C) 2000 Stefan Schimanski (1Stein@gmx.de)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
#include "FrameSetPainter.h"

#include "GraphicsContext.h"
#include "HTMLFrameSetElement.h"
#include "PaintDispatcher.h"
#include "PaintInfo.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderFrameSet.h"
#include "RenderObjectInlines.h"

namespace WebCore {
namespace Paint {

static constexpr auto borderStartEdgeColor = SRGBA<uint8_t> { 170, 170, 170 };
static constexpr auto borderEndEdgeColor = Color::black;
static constexpr auto borderFillColor = SRGBA<uint8_t> { 208, 208, 208 };

void FrameSetPainter::paint(const RenderFrameSet& frameSet, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (paintInfo.phase != PaintPhase::Foreground)
        return;

    CheckedPtr child = frameSet.firstChild();
    if (!child)
        return;

    LayoutPoint adjustedPaintOffset = paintOffset + frameSet.location();

    size_t rows = frameSet.m_rows.m_sizes.size();
    size_t cols = frameSet.m_cols.m_sizes.size();
    LayoutUnit borderThickness = frameSet.frameSetElement().border();

    LayoutUnit yPos;
    for (size_t r = 0; r < rows; r++) {
        LayoutUnit xPos;
        for (size_t c = 0; c < cols; c++) {
            Paint::paint(downcast<RenderBox>(*child), paintInfo, adjustedPaintOffset);
            xPos += frameSet.m_cols.m_sizes[c];
            if (borderThickness && frameSet.m_cols.m_allowBorder[c + 1]) {
                paintColumnBorder(frameSet, paintInfo, snappedIntRect(LayoutRect(adjustedPaintOffset.x() + xPos, adjustedPaintOffset.y() + yPos, borderThickness, frameSet.borderBoxHeight())));
                xPos += borderThickness;
            }
            child = child->nextSibling();
            if (!child)
                return;
        }
        yPos += frameSet.m_rows.m_sizes[r];
        if (borderThickness && frameSet.m_rows.m_allowBorder[r + 1]) {
            paintRowBorder(frameSet, paintInfo, snappedIntRect(LayoutRect(adjustedPaintOffset.x(), adjustedPaintOffset.y() + yPos, frameSet.borderBoxWidth(), borderThickness)));
            yPos += borderThickness;
        }
    }
}

void FrameSetPainter::paintColumnBorder(const RenderFrameSet& frameSet, const PaintInfo& paintInfo, const IntRect& borderRect)
{
    if (!paintInfo.rect.intersects(borderRect))
        return;

    // FIXME: We should do something clever when borders from distinct framesets meet at a join.

    // Fill first.
    GraphicsContext& context = paintInfo.context();
    context.fillRect(borderRect, frameSet.frameSetElement().hasBorderColor() ? protect(frameSet.style())->visitedDependentBorderLeftColorApplyingColorFilter() : borderFillColor);

    // Now stroke the edges but only if we have enough room to paint both edges with a little
    // bit of the fill color showing through.
    if (borderRect.width() >= 3) {
        context.fillRect(IntRect(borderRect.location(), IntSize(1, frameSet.borderBoxHeight())), borderStartEdgeColor);
        context.fillRect(IntRect(IntPoint(borderRect.maxX() - 1, borderRect.y()), IntSize(1, frameSet.borderBoxHeight())), borderEndEdgeColor);
    }
}

void FrameSetPainter::paintRowBorder(const RenderFrameSet& frameSet, const PaintInfo& paintInfo, const IntRect& borderRect)
{
    if (!paintInfo.rect.intersects(borderRect))
        return;

    // FIXME: We should do something clever when borders from distinct framesets meet at a join.

    // Fill first.
    GraphicsContext& context = paintInfo.context();
    context.fillRect(borderRect, frameSet.frameSetElement().hasBorderColor() ? protect(frameSet.style())->visitedDependentBorderLeftColorApplyingColorFilter() : borderFillColor);

    // Now stroke the edges but only if we have enough room to paint both edges with a little
    // bit of the fill color showing through.
    if (borderRect.height() >= 3) {
        context.fillRect(IntRect(borderRect.location(), IntSize(frameSet.borderBoxWidth(), 1)), borderStartEdgeColor);
        context.fillRect(IntRect(IntPoint(borderRect.x(), borderRect.maxY() - 1), IntSize(frameSet.borderBoxWidth(), 1)), borderEndEdgeColor);
    }
}

} // namespace Pain
} // namespace WebCore
