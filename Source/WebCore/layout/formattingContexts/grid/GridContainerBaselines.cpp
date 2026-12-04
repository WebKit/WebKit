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
#include "GridContainerBaselines.h"

#include "BaselineSharingGroups.h"
#include "StyleBaselineAlignmentPreference.h"
#include <wtf/IndexedRange.h>
#include <wtf/Vector.h>

namespace WebCore {
namespace Layout {

using BaselineAlignmentPreference = Style::BaselineAlignmentPreferenceKind;

static size_t firstOrLastNonEmptyRow(std::span<const GridContainerBaselineItem> gridItems, BaselineAlignmentPreference preference)
{
    ASSERT(!gridItems.empty());
    if (preference == BaselineAlignmentPreference::First)
        return std::ranges::min(gridItems | std::views::transform([](auto& gridItem) { return gridItem.gridAreaLines.rowStartLine; }));
    return std::ranges::max(gridItems | std::views::transform([](auto& gridItem) { return gridItem.gridAreaLines.rowEndLine - 1; }));
}

static Vector<size_t> gridItemsInRow(std::span<const GridContainerBaselineItem> gridItems, size_t row, BaselineAlignmentPreference preference)
{
    bool isFirstBaselineSet = preference == BaselineAlignmentPreference::First;
    Vector<size_t> gridItemIndexes;
    for (auto [gridItemIndex, gridItem] : WTF::indexedRange(gridItems)) {
        auto& gridAreaLines = gridItem.gridAreaLines;
        bool isPlacedInRow = (isFirstBaselineSet ? gridAreaLines.rowStartLine : gridAreaLines.rowEndLine - 1) == row;
        if (isPlacedInRow)
            gridItemIndexes.append(gridItemIndex);
    }

    // Steps 3 and 4 take the items in grid order, which within a row is by column, with ties in order-modified document
    // order. The last baseline set takes them in reverse.
    if (isFirstBaselineSet) {
        std::ranges::sort(gridItemIndexes, std::ranges::less { }, [&](size_t gridItemIndex) {
            return std::pair { gridItems[gridItemIndex].gridAreaLines.columnStartLine, gridItemIndex };
        });
    } else {
        std::ranges::sort(gridItemIndexes, std::ranges::greater { }, [&](size_t gridItemIndex) {
            return std::pair { gridItems[gridItemIndex].gridAreaLines.columnEndLine, gridItemIndex };
        });
    }
    return gridItemIndexes;
}

// "Last baselines are analogous (with "first"/"last" and "start"/"end" inverted)."
static std::optional<LayoutUnit> resolveBaselineSet(BaselineAlignmentPreference preference, std::span<const GridContainerBaselineItem> gridItems,
    const GridContainerBaselineResolver::ItemBaselineFunction& itemBaselineFunction)
{
    auto row = firstOrLastNonEmptyRow(gridItems, preference);
    auto gridItemIndexes = gridItemsInRow(gridItems, row, preference);
    ASSERT(!gridItemIndexes.isEmpty());

    // 3. "Otherwise, if any grid items intersecting that track have a baseline set in the relevant axis at all, take the
    // baseline set from the first such grid item in grid order."
    for (auto gridItemIndex : gridItemIndexes) {
        if (auto itemBaseline = itemBaselineFunction(gridItemIndex, preference))
            return gridItems[gridItemIndex].borderBoxBlockStart + *itemBaseline;
    }

    // 4. "Otherwise, if there are any grid items at all, synthesize a baseline set from the first grid item in grid order."
    auto& gridItem = gridItems[gridItemIndexes.first()];
    return gridItem.borderBoxBlockStart + GridItemBaseline::blockAxis({ }).resolve(gridItem.borderBoxBlockSize);
}

// https://drafts.csswg.org/css-grid-2/#grid-baselines
GridContainerBaselines GridContainerBaselineResolver::resolve(std::span<const GridContainerBaselineItem> gridItems, const ItemBaselineFunction& itemBaselineFunction)
{
    // 5. "Otherwise, the grid container has no first baseline set in the relevant axis."
    if (gridItems.empty())
        return { };

    return {
        resolveBaselineSet(BaselineAlignmentPreference::First, gridItems, itemBaselineFunction),
        resolveBaselineSet(BaselineAlignmentPreference::Last, gridItems, itemBaselineFunction)
    };
}

} // namespace Layout
} // namespace WebCore
