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

#pragma once

#include "GridTypeAliases.h"
#include "UnplacedGridItem.h"

namespace WebCore::Layout {

enum class PackingStrategy : bool;

struct GridAutoFlowRelativeItemPosition {
    CheckedRef<const ElementBox> gridItem;
    Style::GridPosition nonAutoFlowStart;
    Style::GridPosition nonAutoFlowEnd;
    Style::GridPosition autoFlowStart;
    Style::GridPosition autoFlowEnd;
};

using GridAutoFlowRelativeItemPositions = Vector<GridAutoFlowRelativeItemPosition>;

struct GridAutoFlowRelativeTrackCounts {
    size_t nonAutoFlowTracksCount { 0 };
    size_t autoFlowTracksCount { 0 };
};

struct GridAutoFlowRelativePlacementResult {
    Vector<std::pair<UnplacedGridItem, GridAutoFlowRelativeAreaLines>> gridAreas;
    GridAutoFlowRelativeTrackCounts trackCounts;
};

class GridItemPlacer {
public:
    NODELETE GridItemPlacer(PackingStrategy);

    // Runs the grid item placement algorithm over the grid's in-flow children.
    GridAutoFlowRelativePlacementResult placeItems(const GridAutoFlowRelativeItemPositions&, GridAutoFlowRelativeTrackCounts leadingImplicitTrackCounts, GridAutoFlowRelativeTrackCounts explicitTrackCounts) const;

private:
    const PackingStrategy m_packingStrategy;
};

} // namespace WebCore::Layout
