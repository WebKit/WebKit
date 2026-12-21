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
#include "GridItemSizer.h"

#include "GridAreaSizes.h"
#include "GridLayoutUtils.h"
#include "LayoutBoxGeometry.h"
#include "LayoutElementBox.h"
#include "PlacedGridItem.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TrackSizingFunctions.h"
#include <wtf/Borrow.h>
#include <wtf/Vector.h>

namespace WebCore::Layout {

GridItemSizer::GridItemSizer(const GridFormattingContext& gridFormattingContext, GridItemMeasurements& gridItemMeasurements)
    : m_gridFormattingContext(gridFormattingContext)
    , m_gridItemMeasurements(gridItemMeasurements)
{
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
std::pair<UsedInlineSizes, UsedBlockSizes> GridItemSizer::sizeGridItems(const PlacedGridItems& placedGridItems, const GridAreaSizes& gridAreaSizes,
    const TrackSizingFunctionsList& columnTrackSizingFunctions, const TrackSizingFunctionsList& rowTrackSizingFunctions) const
{
    auto gridItemsCount = placedGridItems.size();
    UsedInlineSizes usedInlineSizes(ReserveCapacityTag { }, gridItemsCount);
    UsedBlockSizes usedBlockSizes(ReserveCapacityTag { }, gridItemsCount);

    auto& formattingContext = this->formattingContext();
    auto& integrationUtils = formattingContext.integrationUtils();
    Borrow measurements = m_gridItemMeasurements;
    for (auto [gridItemIndex, gridItem] : WTF::indexedRange(placedGridItems)) {
        auto gridAreaInlineSize = gridAreaSizes.inlineSizes[gridItemIndex];
        auto gridAreaBlockSize = gridAreaSizes.blockSizes[gridItemIndex];
        auto& perPassMeasurements = measurements[gridItemIndex];

        auto [inlineBorderAndPadding, blockBorderAndPadding] = integrationUtils.borderAndPaddingForGridItem(gridItem.layoutBox(), gridAreaInlineSize);

        // A preferred aspect ratio makes the size in one axis depend on the size in the other.
        if (GridLayoutUtils::sizeDependsOnAspectRatio(gridItem)) {
            auto [inlineUsedSize, blockUsedSize] = GridLayoutUtils::usedSizesForAspectRatioItem(gridItem, columnTrackSizingFunctions, rowTrackSizingFunctions, inlineBorderAndPadding, blockBorderAndPadding,
                gridAreaInlineSize, gridAreaBlockSize, formattingContext, perPassMeasurements.measurement, perPassMeasurements.contentLogicalWidths);
            usedInlineSizes.append(inlineUsedSize);
            usedBlockSizes.append(blockUsedSize);
            integrationUtils.layoutGridItem(gridItem.layoutBox(), inlineUsedSize, blockUsedSize, gridAreaInlineSize, gridAreaBlockSize, perPassMeasurements.measurement);
            continue;
        }

        auto inlineUsedSize = GridLayoutUtils::inlineUsedSize(gridItem, columnTrackSizingFunctions, inlineBorderAndPadding, gridAreaInlineSize, integrationUtils, gridAreaBlockSize, perPassMeasurements.contentLogicalWidths);
        usedInlineSizes.append(inlineUsedSize);

        // When the grid item has a fit-content block height RenderGrid just calls layout on it, so
        // we do the same to match behavior instead of running layout to compute the min-content and
        // max-content sizes as well which is what blockUsedSize does.
        bool hasFitContentBlockSize = GridLayoutUtils::hasFitContentBlockSize(gridItem);
        if (!hasFitContentBlockSize) {
            auto usedBlockSize = GridLayoutUtils::blockUsedSize(gridItem, rowTrackSizingFunctions, blockBorderAndPadding, gridAreaBlockSize, formattingContext, gridAreaInlineSize, perPassMeasurements.measurement);
            integrationUtils.layoutGridItem(gridItem.layoutBox(), inlineUsedSize, usedBlockSize, gridAreaInlineSize, gridAreaBlockSize, perPassMeasurements.measurement);
            usedBlockSizes.append(usedBlockSize);
        } else {
            integrationUtils.layoutGridItem(gridItem.layoutBox(), inlineUsedSize, { }, gridAreaInlineSize, gridAreaBlockSize, perPassMeasurements.measurement);
            // The item's padding in its box geometry is resolved against the grid container rather than
            // the grid area, so only take the content box size from it.
            usedBlockSizes.append(formattingContext.geometryForGridItem(gridItem.layoutBox()).contentBoxHeight() + blockBorderAndPadding);
        }
    }
    return { WTF::move(usedInlineSizes), WTF::move(usedBlockSizes) };
}

} // namespace WebCore::Layout
