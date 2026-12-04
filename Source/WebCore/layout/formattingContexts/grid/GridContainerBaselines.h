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

#include "GridAreaLines.h"
#include "LayoutUnit.h"
#include <optional>
#include <span>
#include <wtf/Function.h>

namespace WebCore {

namespace Style {
enum class BaselineAlignmentPreferenceKind : bool;
}

namespace Layout {


// A baseline is nullopt when the grid container has no grid items, so it has no baseline set.
// https://drafts.csswg.org/css-grid-2/#grid-baselines
struct GridContainerBaselines {
    std::optional<LayoutUnit> first;
    std::optional<LayoutUnit> last;
};

struct GridContainerBaselineItem {
    GridAreaLines gridAreaLines;
    LayoutUnit borderBoxBlockStart;
    LayoutUnit borderBoxBlockSize;
};

class GridContainerBaselineResolver {
public:
    // A grid item's own first or last baseline in the grid's block axis, as an offset from the block-start edge of its border
    // box, or nullopt if it has no baseline set in that axis. Takes the item's index into the items passed to resolve.
    using ItemBaselineFunction = Function<std::optional<LayoutUnit>(size_t gridItemIndex, Style::BaselineAlignmentPreferenceKind)>;

    static GridContainerBaselines resolve(std::span<const GridContainerBaselineItem>, const ItemBaselineFunction&);
};

} // namespace Layout
} // namespace WebCore
