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
#include "BaselineAlignmentResolver.h"

#include "AxisConstraint.h"
#include "GridLayoutConstraints.h"
#include "GridLayoutUtils.h"
#include "PlacedGridItem.h"
#include "StyleBaselineAlignmentPreference.h"
#include "TrackSizingFunctions.h"
#include <wtf/Borrow.h>

namespace WebCore {
namespace Layout {

// https://drafts.csswg.org/css-grid-2/#row-align
// "If baseline alignment is specified on a grid item whose size in that axis depends on the size of an
// intrinsically-sized track (whose size is therefore dependent on both the item's size and baseline alignment,
// creating a cyclic dependency), that item does not participate in baseline alignment, and instead uses its
// fallback alignment as if that were originally specified. For this purpose, <flex> track sizes count as
// "intrinsically-sized" when the grid container has an indefinite size in the relevant axis."
static bool hasCyclicSizingDependency(const ComputedSizes& computedSizes, std::span<const TrackSizingFunctions> spannedTrackSizingFunctions,
    const AxisConstraint& axisConstraint)
{
    if (!GridLayoutUtils::sizeDependsOnContainingBlockSize(computedSizes.preferredSize)
        && !GridLayoutUtils::sizeDependsOnContainingBlockSize(computedSizes.minimumSize)
        && !GridLayoutUtils::sizeDependsOnContainingBlockSize(computedSizes.maximumSize))
        return false;

    bool flexibleTracksAreIntrinsicallySized = axisConstraint.scenario() != AxisConstraint::FreeSpaceScenario::Definite;
    auto isIntrinsicallySized = [&](const TrackSizingFunctions& track) {
        if (track.max.isFlex())
            return flexibleTracksAreIntrinsicallySized;
        return track.min.isContentSized() || track.max.isContentSized();
    };
    return std::ranges::any_of(spannedTrackSizingFunctions, isIntrinsicallySized);
}

static bool participatesInBaselineAlignment(const StyleSelfAlignmentData& alignment, const ComputedSizes& computedSizes, std::span<const TrackSizingFunctions> spannedTrackSizingFunctions,
    const AxisConstraint& axisConstraint)
{
    if (!isBaselineSelfAlignment(alignment))
        return false;

    if (GridLayoutUtils::hasAutoMarginsForAxis(computedSizes))
        return false;

    return !hasCyclicSizingDependency(computedSizes, spannedTrackSizingFunctions, axisConstraint);
}

static Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference(const StyleSelfAlignmentData& baselineAlignment)
{
    ASSERT(isBaselineSelfAlignment(baselineAlignment));
    return baselineAlignment.position() == ItemPosition::Baseline ? Style::BaselineAlignmentPreferenceKind::First : Style::BaselineAlignmentPreferenceKind::Last;
}

// Items that span multiple tracks participate in first/last baseline alignment within their
// start-most/end-most track.
static size_t trackIndexForBaselineSharingGroup(Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference, size_t startLine, size_t endLine)
{
    return baselineAlignmentPreference == Style::BaselineAlignmentPreferenceKind::First ? startLine : endLine - 1;
}

// https://drafts.csswg.org/css-align-3/#baseline-terms
static AxisBaselineSharingGroups resolveForAxis(const PlacedGridItems& placedGridItems, LogicalBoxAxis alignmentAxis, const TrackSizingFunctionsList& trackSizingFunctions,
    const AxisConstraint& axisConstraint)
{
    AxisBaselineSharingGroups groups;
    for (auto [gridItemIndex, gridItem] : WTF::indexedRange(placedGridItems)) {
        auto& alignment = alignmentAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisAlignment() : gridItem.blockAxisAlignment();
        auto& computedSizes = alignmentAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes() : gridItem.blockAxisSizes();
        auto [startLine, endLine] = alignmentAxis == LogicalBoxAxis::Inline
            ? std::pair { gridItem.columnStartLine(), gridItem.columnEndLine() }
            : std::pair { gridItem.rowStartLine(), gridItem.rowEndLine() };
        if (!participatesInBaselineAlignment(alignment, computedSizes, borrow(trackSizingFunctions)->subspan(startLine, endLine - startLine), axisConstraint))
            continue;

        auto preference = baselineAlignmentPreference(alignment);
        auto trackIndex = trackIndexForBaselineSharingGroup(preference, startLine, endLine);
        auto groupIndex = groups.findIf([&](auto& group) {
            return group.trackIndex == trackIndex && group.baselineAlignmentPreference == preference;
        });
        if (groupIndex == notFound)
            groups.append({ trackIndex, preference, { gridItemIndex } });
        else
            groups[groupIndex].gridItemIndexes.append(gridItemIndex);
    }
    return groups;
}

BaselineSharingGroups BaselineAlignmentResolver::resolve(const PlacedGridItems& placedGridItems, const TrackSizingFunctionsList& columnTrackSizingFunctions,
    const TrackSizingFunctionsList& rowTrackSizingFunctions, const GridLayoutConstraints& layoutConstraints)
{
    return {
        resolveForAxis(placedGridItems, LogicalBoxAxis::Inline, columnTrackSizingFunctions, layoutConstraints.inlineAxis),
        resolveForAxis(placedGridItems, LogicalBoxAxis::Block, rowTrackSizingFunctions, layoutConstraints.blockAxis)
    };
}

} // namespace Layout
} // namespace WebCore
