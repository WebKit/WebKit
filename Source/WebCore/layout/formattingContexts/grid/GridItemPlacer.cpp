/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "GridItemPlacer.h"

#include "ImplicitGrid.h"
#include <wtf/Borrow.h>

namespace WebCore::Layout {

GridItemPlacer::GridItemPlacer(PackingStrategy packingStrategy)
    : m_packingStrategy(packingStrategy)
{
}

static UnplacedGridItems constructUnplacedGridItems(const GridAutoFlowRelativeItemPositions& itemPositions, GridAutoFlowRelativeTrackCounts leadingImplicitTrackCounts, GridAutoFlowRelativeTrackCounts explicitTrackCounts)
{
    return WTF::map(itemPositions, [&](auto& itemPosition) {
        return UnplacedGridItem {
            itemPosition.nonAutoFlowStart,
            itemPosition.nonAutoFlowEnd,
            itemPosition.autoFlowStart,
            itemPosition.autoFlowEnd,
            explicitTrackCounts.nonAutoFlowTracksCount,
            explicitTrackCounts.autoFlowTracksCount,
            leadingImplicitTrackCounts.nonAutoFlowTracksCount,
            leadingImplicitTrackCounts.autoFlowTracksCount
        };
    });
}

// 8.5. Grid Item Placement Algorithm.
// https://drafts.csswg.org/css-grid-1/#auto-placement-algo
//
// Step 3 (determining the non-auto-flow tracks in the implicit grid, the columns for grid-auto-flow: row) is handled while the grid is built, in
// ImplicitGrid::createInitialGrid().
GridAutoFlowRelativePlacementResult GridItemPlacer::placeItems(const GridAutoFlowRelativeItemPositions& itemPositions, GridAutoFlowRelativeTrackCounts leadingImplicitTrackCounts, GridAutoFlowRelativeTrackCounts explicitTrackCounts) const
{
    auto unplacedGridItems = constructUnplacedGridItems(itemPositions, leadingImplicitTrackCounts, explicitTrackCounts);
    auto implicitGrid = ImplicitGrid::createInitialGrid(unplacedGridItems, leadingImplicitTrackCounts.nonAutoFlowTracksCount, leadingImplicitTrackCounts.autoFlowTracksCount, explicitTrackCounts.nonAutoFlowTracksCount, explicitTrackCounts.autoFlowTracksCount);

    // Grid areas are kept in order-modified document order. The steps below must run in spec order,
    // since each one depends on the cells occupied by the ones before it, so each step fills in the
    // lines of its own items.
    Vector<GridAutoFlowRelativeAreaLines> gridAreas(unplacedGridItems.size());
    auto gridItemIndexesFor = [&](auto predicate) {
        return std::views::iota(size_t { 0 }, unplacedGridItems.size()) | std::views::filter([&unplacedGridItems, predicate](size_t itemIndex) {
            return predicate(borrow(unplacedGridItems)[itemIndex]);
        });
    };

    // 1. Position anything that's not auto-positioned.
    for (auto itemIndex : gridItemIndexesFor(isNonAutoPositioned))
        gridAreas[itemIndex] = implicitGrid.insertUnplacedGridItem(borrow(unplacedGridItems)[itemIndex]);

    // 2. Process the items locked to a given auto-flow track.
    for (auto itemIndex : gridItemIndexesFor(isDefiniteAutoFlowPositioned))
        gridAreas[itemIndex] = implicitGrid.insertDefiniteAutoFlowItem(borrow(unplacedGridItems)[itemIndex], m_packingStrategy);

    // 4. Position the remaining grid items.
    for (auto itemIndex : gridItemIndexesFor(isAutoPositioned))
        gridAreas[itemIndex] = implicitGrid.insertAutoPositionedItem(borrow(unplacedGridItems)[itemIndex], m_packingStrategy);

    // Every item belongs to exactly one of the steps above, so none is left with its empty
    // placeholder lines.
    ASSERT(std::ranges::all_of(gridAreas, [](auto& lines) {
        return lines.nonAutoFlowEndLine > lines.nonAutoFlowStartLine && lines.autoFlowEndLine > lines.autoFlowStartLine;
    }));

    return { WTF::move(gridAreas), { implicitGrid.nonAutoFlowTracksCount(), implicitGrid.autoFlowTracksCount() } };
}

} // namespace WebCore::Layout
