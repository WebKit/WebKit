/*
 * Copyright (C) 1997 Martin Jones (mjones@kde.org)
 *           (C) 1997 Torben Weis (weis@kde.org)
 *           (C) 1998 Waldo Bastian (bastian@kde.org)
 *           (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2019 Google Inc. All rights reserved.
 * Copyright (C) 2006 Alexey Proskuryakov (ap@nypop.com)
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
#include "TableHitTester.h"

#include "DisplayIteratorBox.h"
#include "HitTestLocation.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "PaintContentsClip.h"
#include "PaintDispatcher.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderTable.h"
#include "RenderTableCellInlines.h"
#include "RenderTableInlines.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderTableSectionInlines.h"

namespace WebCore {
namespace Paint {

bool TableHitTester::hitTestTable(const DisplayIterator::TableBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef table = box.renderer();
    // Check kids first.
    if (!clipsContents(box, ContentsClipUse::HitTesting) || locationInContainer.intersects(contentsClipRect(box, origin, ContentsClipUse::HitTesting))) {
        for (auto child = DisplayIterator::lastChildFor(box); child; child.traversePreviousSibling()) {
            CheckedRef childRenderer = child->renderer();
            if (!childRenderer->hasSelfPaintingLayer() && (childRenderer->isRenderTableSection() || childRenderer->isRenderTableCaption())) {
                auto childOrigin = origin + child->offsetInParent();
                if (Paint::hitTest(*child, request, result, locationInContainer, childOrigin, action)) {
                    table->updateHitTestResult(result, toLayoutPoint(locationInContainer.point() - childOrigin + child->blockStartRelativeOffsetInParent()));
                    return true;
                }
            }
        }
    }

    // Check our bounds next.
    LayoutRect boundsRect(origin, table->borderBoxSize());
    if (table->visibleToHitTesting(request) && (action == HitTestAction::BlockBackground || action == HitTestAction::ChildBlockBackground) && locationInContainer.intersects(boundsRect)) {
        table->updateHitTestResult(result, box.physicalToBlockStartRelative(locationInContainer.point() - toLayoutSize(origin)));
        if (result.addNodeToListBasedTestResult(protect(table->nodeForHitTest()).get(), request, locationInContainer, boundsRect) == HitTestProgress::Stop)
            return true;
    }

    return false;
}

bool TableHitTester::hitTestSection(const DisplayIterator::TableSectionBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef section = box.renderer();
    // If we have no children then we have nothing to do.
    if (!section->firstRow())
        return false;

    // Table sections cannot ever be hit tested. Effectively they do not exist.
    // Just forward to our children always.
    if (clipsContents(box, ContentsClipUse::HitTesting) && !locationInContainer.intersects(contentsClipRect(box, origin, ContentsClipUse::HitTesting)))
        return false;

    if (section->hasOverflowingCell()) {
        for (auto child = DisplayIterator::lastChildFor(box); child; child.traversePreviousSibling()) {
            CheckedPtr row = dynamicDowncast<RenderTableRow>(child->renderer());
            // FIXME: We have to skip over inline flows, since they can show up inside table rows
            // at the moment (a demoted inline <form> for example). If we ever implement a
            // table-specific hit-test method (which we should do for performance reasons anyway),
            // then we can remove this check.
            if (!row || row->hasSelfPaintingLayer())
                continue;
            if (Paint::hitTest(*child, request, result, locationInContainer, origin + child->offsetInParent(), action))
                return true;
        }
        return false;
    }

    // Layout recalculates the cells.
    ASSERT(!section->needsCellRecalc());

    LayoutRect hitTestRect = locationInContainer.boundingBox();
    hitTestRect.moveBy(-origin);

    LayoutRect tableAlignedRect = section->logicalRectForWritingModeAndDirection(hitTestRect);
    CellSpan rowSpan = section->spannedRows(tableAlignedRect, RenderTableSection::DoNotIncludeAllIntersectingCells);
    CellSpan columnSpan = section->spannedColumns(tableAlignedRect, RenderTableSection::DoNotIncludeAllIntersectingCells);

    // Now iterate over the spanned rows and columns.
    for (unsigned hitRow = rowSpan.start; hitRow < rowSpan.end; ++hitRow) {
        for (unsigned hitColumn = columnSpan.start; hitColumn < columnSpan.end; ++hitColumn) {
            const RenderTableSection::CellStruct& current = section->cellAt(hitRow, hitColumn);

            // If the cell is empty, there's nothing to do
            if (!current.hasCells())
                continue;

            for (unsigned i = current.cells.size() ; i; ) {
                --i;
                CheckedPtr cell = current.cells[i];
                CheckedRef row = downcast<RenderTableRow>(*cell->parent());
                auto cellBox = DisplayIterator::boxFor(*cell);
                auto cellOrigin = origin + DisplayIterator::boxFor(row)->offsetInParent() + cellBox->offsetInParent();
                if (Paint::hitTest(*cellBox, request, result, locationInContainer, cellOrigin, action)) {
                    section->updateHitTestResult(result, locationInContainer.point() - toLayoutSize(cellOrigin) + cellBox->blockStartRelativeOffsetInParent());
                    return true;
                }
            }
            if (!request.resultIsElementList())
                break;
        }
        if (!request.resultIsElementList())
            break;
    }

    return false;
}

bool TableHitTester::hitTestRow(const DisplayIterator::TableRowBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef row = box.renderer();
    // Table rows cannot ever be hit tested. Effectively they do not exist.
    // Just forward to our children always.
    if (!row->section())
        return false;

    for (auto child = DisplayIterator::lastChildFor(box); child; child.traversePreviousSibling()) {
        CheckedPtr cell = dynamicDowncast<RenderTableCell>(child->renderer());
        // FIXME: We have to skip over inline flows, since they can show up inside table rows
        // at the moment (a demoted inline <form> for example). If we ever implement a
        // table-specific hit-test method (which we should do for performance reasons anyway),
        // then we can remove this check.
        if (!cell || cell->hasSelfPaintingLayer())
            continue;
        auto cellOrigin = origin + child->offsetInParent();
        if (Paint::hitTest(*child, request, result, locationInContainer, cellOrigin, action)) {
            row->updateHitTestResult(result, locationInContainer.point() - toLayoutSize(cellOrigin) + child->blockStartRelativeOffsetInParent());
            return true;
        }
    }

    return false;
}

} // namespace Paint
} // namespace WebCore
