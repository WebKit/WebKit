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

#include "GridSizeTypes.h"
#include "GridTypeAliases.h"
#include "LayoutUnit.h"
#include <wtf/Function.h>

namespace WebCore::Layout {

class GridFormattingContext;
class IntegrationUtils;
class PlacedGridItem;
struct AxisConstraint;
struct GridItemBaselineMeasurement;
struct UsedMargins;

// When resolving intrinsic track sizes, the track sizing algorithm queries each
// grid item for a few different sizes: its min-content contribution, its
// max-content contribution, and its used minimum size. How each is computed
// depends on the axis being sized, so GridItemSizingFunctions supplies them as
// callbacks — built with inlineAxis() for columns and blockAxis() for rows.
// All three are outer sizes.
struct GridItemSizingFunctions {
    // The per-item data each callback needs, pulled off the TrackSizingItem by the
    // converting constructors so the callbacks never see the full TrackSizingItem.
    struct ContentContributionItem {
        ContentContributionItem(const TrackSizingItem&);

        const PlacedGridItem& gridItem;
        const std::optional<LayoutUnit> oppositeAxisConstraint;
        const size_t gridItemIndex;
    };

    struct UsedMinimumSizeItem {
        UsedMinimumSizeItem(const TrackSizingItem&);

        const PlacedGridItem& gridItem;
        const LayoutUnit borderAndPadding;
        const UsedMargins& usedMargins;
        const std::optional<LayoutUnit> oppositeAxisConstraint;
        const std::optional<LayoutUnit> oppositeAxisGridAreaMaximumSize;
        const size_t gridItemIndex;
    };

    struct BaselinesItem {
        BaselinesItem(const TrackSizingItem&);

        const PlacedGridItem& gridItem;
        const std::optional<LayoutUnit> oppositeAxisGridAreaSize;
        const size_t gridItemIndex;
    };

    // Shared by the min-content and max-content contributions.
    using ContentContributionFunction = Function<MarginBoxSize(const ContentContributionItem&)>;
    using UsedMinimumSizeFunction = Function<MarginBoxSize(const UsedMinimumSizeItem&, const TrackSizingFunctionsList&, LayoutUnit gapSize, const AxisConstraint&)>;
    using BaselinesFunction = Function<GridItemBaselineMeasurement(const BaselinesItem&)>;

    GridItemSizingFunctions(ContentContributionFunction minContentContributionFunction, ContentContributionFunction maxContentContributionFunction, UsedMinimumSizeFunction usedMinimumSizeFunction,
        BaselinesFunction baselinesFunction)
        : minContentContribution(WTF::move(minContentContributionFunction))
        , maxContentContribution(WTF::move(maxContentContributionFunction))
        , usedMinimumSize(WTF::move(usedMinimumSizeFunction))
        , baselines(WTF::move(baselinesFunction))
    {
    }

    static GridItemSizingFunctions inlineAxis(const IntegrationUtils&, GridItemMeasurements&);
    static GridItemSizingFunctions blockAxis(const GridFormattingContext&, GridItemMeasurements&);

    ContentContributionFunction minContentContribution;
    ContentContributionFunction maxContentContribution;
    UsedMinimumSizeFunction usedMinimumSize;
    BaselinesFunction baselines;
};

} // namespace WebCore::Layout
