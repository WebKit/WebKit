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
#include "StyleSelfAlignmentData.h"
#include <optional>
#include <wtf/Variant.h>
#include <wtf/Vector.h>

namespace WebCore {

namespace Style {
enum class BaselineAlignmentPreferenceKind : bool;
}

namespace Layout {

inline bool isBaselineSelfAlignment(const StyleSelfAlignmentData& alignment)
{
    return alignment.position() == ItemPosition::Baseline || alignment.position() == ItemPosition::LastBaseline;
}

// https://drafts.csswg.org/css-align-3/#baseline-values
inline StyleSelfAlignmentData fallbackAlignment(const StyleSelfAlignmentData& baselineAlignment)
{
    ASSERT(isBaselineSelfAlignment(baselineAlignment));
    return { baselineAlignment.position() == ItemPosition::Baseline ? ItemPosition::SelfStart : ItemPosition::SelfEnd, OverflowAlignment::Safe };
}

struct GridItemBaseline {
    // https://drafts.csswg.org/css-align-3/#synthesize-baseline
    enum class SynthesizedEdge : uint8_t { Start, End, Center };

    static GridItemBaseline blockAxis(std::optional<LayoutUnit> baselineFromBorderBoxStart);

    // The offset of the baseline from the border-box start edge of a border box of the given size.
    LayoutUnit resolve(LayoutUnit borderBoxSize) const;

    Variant<LayoutUnit, SynthesizedEdge> value;
};

struct GridItemBaselines {
    GridItemBaseline first;
    GridItemBaseline last;
};

struct GridItemBaselineMeasurement {
    GridItemBaselines baselines;
    BorderBoxSize borderBoxSize;
};

// https://drafts.csswg.org/css-align-3/#baseline-sharing-group
struct BaselineSharingGroup {
    // Items that span multiple tracks share a group with the items of their start-most track
    // (first baseline) or their end-most track (last baseline).
    size_t trackIndex { 0 };
    Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference { };
    GridItemIndexes gridItemIndexes;
};

// Which grid items participate in baseline alignment, and with which other items, in each axis.
// This is decided once per layout and shared by every grid sizing pass and by alignment, since
// https://drafts.csswg.org/css-grid-2/#row-align
// "Whether the fallback alignment is used or not does not change over the course of layout: if a cycle
// exists, it exists."
struct BaselineSharingGroups {
    AxisBaselineSharingGroups inlineAxis;
    AxisBaselineSharingGroups blockAxis;
};

} // namespace Layout
} // namespace WebCore
