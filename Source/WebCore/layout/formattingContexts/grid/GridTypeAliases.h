/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include "LayoutUnit.h"
#include <optional>
#include <wtf/BitVector.h>

namespace WTF {
template <typename T>
class Range;
}

namespace WebCore {

namespace Layout {

class ElementBox;
class PlacedGridItem;
class UnplacedGridItem;

struct BaselineSharingGroup;
struct ComputedSizes;
struct FlexTrack;
struct GridAreaLines;
struct GridAutoFlowRelativeAreaLines;
struct GridItemRect;
struct TrackSizingFunctions;
struct TrackSizingItem;
struct UnsizedTrack;

struct MeasuredGridItemBaselines {
    std::optional<LayoutUnit> firstBaseline;
    std::optional<LayoutUnit> lastBaseline;
};

struct GridItemMeasurement {
    LayoutUnit gridAreaInlineSize;
    LayoutUnit borderBoxWidth;
    LayoutUnit borderBoxHeight;
    std::optional<MeasuredGridItemBaselines> baselines;
};

// The content-box min-content and max-content widths of a grid item from a single
// computeIntrinsicLogicalWidths(), reusable for the rest of the pass when they cannot depend on
// the grid area the item is queried against (see IntegrationUtils).
struct GridItemContentLogicalWidths {
    LayoutUnit minContentWidth;
    LayoutUnit maxContentWidth;
};

// The sizes of one grid item that are expensive to recompute within a pass: its measurement at a
// grid area inline size, and its content logical widths.
struct PerPassGridItemMeasurements {
    std::optional<GridItemMeasurement> measurement;
    std::optional<GridItemContentLogicalWidths> contentLogicalWidths;
};

using AxisBaselineSharingGroups = Vector<BaselineSharingGroup>;
using BorderBoxPositions = Vector<LayoutUnit>;
using FlexTracks = Vector<FlexTrack>;
using GridAreas = Vector<std::pair<UnplacedGridItem, GridAreaLines>>;
using GridItemIndexes = Vector<size_t>;
using GridItemMeasurements = Vector<PerPassGridItemMeasurements>;
using GridItemRects = Vector<GridItemRect>;
// One auto-flow track of the implicit grid: the bit is set where a grid item covers the cell.
using AutoFlowTrack = BitVector;
using GridMatrix = Vector<AutoFlowTrack>;
using LogicalGridItems = Vector<WTF::CheckedRef<const ElementBox>>;
using PlacedGridItems = Vector<PlacedGridItem>;
using PlacedGridItemSpanList = Vector<WTF::Range<size_t>>;
using TrackIndexes = Vector<size_t>;
using TrackSizes = Vector<LayoutUnit>;
using TrackSizingFunctionsList = Vector<TrackSizingFunctions>;
using TrackSizingItemList = Vector<TrackSizingItem>;
using UnplacedGridItems = Vector<UnplacedGridItem>;
using UnsizedTracks = Vector<UnsizedTrack>;
using UsedBlockSizes = Vector<LayoutUnit>;
using UsedInlineSizes = Vector<LayoutUnit>;
} // namespace Layout
} // namespace WebCore
