/**
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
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
 */

#pragma once

#include "RenderElementInlines.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "StyleBaselineShift.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleContentAlignmentData.h"

namespace WebCore {

inline const BorderValue& RenderTableCell::borderAdjoiningCellAfter(const RenderTableCell& cell)
{
    ASSERT_UNUSED(cell, table()->cellBefore(&cell) == this);
    return style().borderEnd(tableWritingMode());
}

inline const BorderValue& RenderTableCell::borderAdjoiningCellBefore(const RenderTableCell& cell)
{
    ASSERT_UNUSED(cell, table()->cellAfter(&cell) == this);
    return style().borderStart(tableWritingMode());
}

inline const BorderValue& RenderTableCell::borderAdjoiningTableEnd() const
{
    ASSERT(isFirstOrLastCellInRow());
    return style().borderEnd(tableWritingMode());
}

inline const BorderValue& RenderTableCell::borderAdjoiningTableStart() const
{
    ASSERT(isFirstOrLastCellInRow());
    return style().borderStart(tableWritingMode());
}

inline std::pair<Style::PreferredSize, Style::ZoomFactor> RenderTableCell::styleOrColLogicalWidth() const
{
    CheckedRef style = this->style();
    auto& styleWidth = style->logicalWidth();
    if (!styleWidth.isAuto())
        return { styleWidth, style->usedZoomForLength() };
    if (CheckedPtr firstColumn = protect(table())->colElement(col())) {
        // logicalWidthFromColumns will return a zoomed size so we return a zoom
        // factor of 1.0 to avoid double zooming.
        return { logicalWidthFromColumns(firstColumn, styleWidth), Style::ZoomFactor { 1.0f } };
    }
    return { styleWidth, style->usedZoomForLength() };
}

inline bool RenderTableCell::isBaselineAligned() const
{
    return verticalAlignment() == VerticalAlignment::Baseline;
}

inline RenderTableCell::VerticalAlignment RenderTableCell::verticalAlignment() const
{
    // align-content overrides vertical-align
    if (auto alignContent = usedStyle().alignContent(); !alignContent.isNormal()) {
        if (alignContent.position() == ContentPosition::Baseline)
            return VerticalAlignment::Baseline;
        if (alignContent.isCentered())
            return VerticalAlignment::Middle;
        if (alignContent.isStartward())
            return VerticalAlignment::Top;
        if (alignContent.isEndward())
            return VerticalAlignment::Bottom;
        ASSERT_NOT_REACHED(); // Fall through. But we shouldn't get here.
    }

    auto& baselineShift = style().baselineShift();
    if (baselineShift.isTop())
        return VerticalAlignment::Top;
    if (baselineShift.isCenter())
        return VerticalAlignment::Middle;
    if (baselineShift.isBottom())
        return VerticalAlignment::Bottom;

    switch (style().alignmentBaseline()) {
    case AlignmentBaseline::Middle:
        return VerticalAlignment::Middle;
    case AlignmentBaseline::WebkitBaselineMiddle:
        // This keeps the cell's content where it is, like top.
        return VerticalAlignment::Top;
    default:
        return VerticalAlignment::Baseline;
    }
}

inline bool RenderTableCell::isOrthogonal() const
{
    if (auto* row = this->row())
        return writingMode().isOrthogonal(row->writingMode());

    ASSERT_NOT_REACHED();
    return false;
}

} // namespace WebCore
