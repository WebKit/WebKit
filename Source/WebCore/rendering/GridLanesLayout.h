/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#pragma once

#include "GridArea.h"
#include "GridTrackSizingAlgorithm.h"
#include "LayoutUnit.h"
#include "RenderBox.h"
#include "StyleGridAutoFlow.h"
#include <wtf/CheckedRef.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

namespace Style {
enum class GridTrackSizingDirection : bool;
}

class RenderGrid;

class GridLanesResult {
public:
    // Where placement put an item's margin box in the stacking axis, and the size of its alignment container there.
    struct StackingAxisPosition {
        LayoutUnit marginBoxStart;
        // "The alignment subject is the item’s margin box, and the alignment container is that box plus the adjacent “gap”."
        // std::nullopt for an item that isn't adjacent to a gap, since self-alignment doesn't apply to it.
        std::optional<LayoutUnit> alignmentContainerSize;
    };

    GridLanesResult() = default;
    GridLanesResult(HashMap<SingleThreadWeakRef<const RenderBox>, StackingAxisPosition>&& stackingAxisPositions, LayoutUnit gridContentSize)
        : m_stackingAxisPositions(WTF::move(stackingAxisPositions))
        , m_gridContentSize(gridContentSize)
    {
    }

    NODELETE StackingAxisPosition stackingAxisPositionForGridItem(const RenderBox&) const;

    LayoutUnit gridContentSize() const { return m_gridContentSize; }

private:
    HashMap<SingleThreadWeakRef<const RenderBox>, StackingAxisPosition> m_stackingAxisPositions;
    LayoutUnit m_gridContentSize;
};

class GridLanesLayout {
public:
    // Construction repopulates the grid, so it has to happen immediately before placement.
    GridLanesLayout(RenderGrid&, unsigned gridAxisTracksCount, Style::GridTrackSizingDirection stackingAxisDirection);

    enum class Phase : bool {
        Layout,
        MaxContent // https://github.com/w3c/csswg-drafts/issues/12843
    };

    using ResolvedFitTolerance = Variant<LayoutUnit, CSS::Keyword::Infinite>;

    // The space left in a track above an item placed below the track's running position.
    struct SkippedSpace {
        LayoutUnit start;
        LayoutUnit end;
    };

    GridLanesResult performGridLanesPlacement(const GridTrackSizingAlgorithm&, ResolvedFitTolerance, Phase, Style::GridAutoFlow::Packing);

private:
    GridArea gridAreaForIndefiniteGridAxisItem(const RenderBox& item, ResolvedFitTolerance);
    NODELETE GridArea gridAreaForDefiniteGridAxisItem(const RenderBox&) const;

    struct StackingAxisPlacement {
        LayoutUnit marginBoxStart;
        LayoutUnit marginBoxEnd;
    };

    struct ItemPlacement {
        GridArea area;
        StackingAxisPlacement placement;
    };

    struct PlacedItem {
        CheckedRef<RenderBox> gridItem;
        GridArea area;
        LayoutUnit marginBoxStart;
    };

    enum class IsAutoPlacedInGridAxis : bool { No, Yes };

    // The skipped spaces of each grid axis track, from highest to lowest.
    using SkippedSpaces = Vector<Vector<SkippedSpace>>;

    GridLanesResult placeGridLanesItems(const GridTrackSizingAlgorithm&, ResolvedFitTolerance, Phase, Style::GridAutoFlow::Packing);
    HashMap<SingleThreadWeakRef<const RenderBox>, GridLanesResult::StackingAxisPosition> stackingAxisPositions(const Vector<PlacedItem>&) const;
    void setItemContainingBlockToGridArea(const GridTrackSizingAlgorithm&, RenderBox&);
    void layoutGridItem(const GridTrackSizingAlgorithm&, RenderBox&, const GridArea&, Phase);
    LayoutUnit calculateGridLanesIntrinsicLogicalWidth(RenderBox&, Phase);

    LayoutUnit stackingAxisMarginBoxForItem(const RenderBox& gridItem);
    GridSpan clampedGridAxisTracks(const GridArea&) const;
    StackingAxisPlacement updateRunningPositions(const GridArea&, LayoutUnit marginBoxSize);

    ItemPlacement placeItemSparsely(const GridArea&, LayoutUnit marginBoxSize, IsAutoPlacedInGridAxis);
    ItemPlacement placeItemDensely(SkippedSpaces&, const Vector<UniqueRef<GridTrack>>& gridAxisTracks, const GridArea& normalPlacementArea, LayoutUnit marginBoxSize, IsAutoPlacedInGridAxis, ResolvedFitTolerance);
    std::optional<ItemPlacement> placeIntoSkippedSpace(SkippedSpaces&, const Vector<UniqueRef<GridTrack>>& gridAxisTracks, const GridArea& normalPlacementArea, LayoutUnit marginBoxSize, IsAutoPlacedInGridAxis, ResolvedFitTolerance);
    Vector<std::optional<LayoutUnit>> skippedSpacePositions(const SkippedSpaces&, const Vector<UniqueRef<GridTrack>>& gridAxisTracks, const GridSpan& normalPlacementTracks, LayoutUnit spaceNeeded, IsAutoPlacedInGridAxis) const;
    std::optional<LayoutUnit> highestPositionWithRoom(const SkippedSpaces&, const GridSpan& tracks, LayoutUnit normalPlacementPosition, LayoutUnit spaceNeeded) const;
    void recordSkippedSpaces(SkippedSpaces&, const GridSpan&) const;
    NODELETE LayoutUnit maxRunningPositionForSpan(unsigned startLine, unsigned spanLength) const;
    bool tracksAcceptAutoPlacedItem(unsigned startLine, unsigned trackCount) const;
    NODELETE inline Style::GridTrackSizingDirection gridAxisDirection() const;

    unsigned gridAxisTracksCount() const { return static_cast<unsigned>(m_runningPositions.size()); }

    bool hasDefiniteGridAxisPosition(const RenderBox& gridItem, Style::GridTrackSizingDirection gridAxisDirection) const;
    NODELETE GridArea gridAreaFromGridAxisSpan(const GridSpan&) const;
    NODELETE GridSpan gridAxisSpanFromArea(const GridArea&) const;

    Vector<LayoutUnit> m_runningPositions;
    const CheckedRef<RenderGrid> m_renderGrid;
    const LayoutUnit m_stackingAxisGridGap;

    const Style::GridTrackSizingDirection m_stackingAxisDirection;

    unsigned m_autoFlowNextCursor { 0 };
};

} // end namespace WebCore
