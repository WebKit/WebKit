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
#include "ExtraSpaceDistributor.h"

#include "GridLayoutUtils.h"
#include "TrackSizingAlgorithm.h"
#include <wtf/ZippedRange.h>

namespace WebCore::Layout {

// https://drafts.csswg.org/css-grid-1/#extra-space
// The state of steps 2.2–2.4 for a single item: the space left to distribute, and the
// item-incurred increases so far.
struct ItemSpaceDistributionState {
    LayoutUnit remainingSpace;
    // Keyed by track index.
    Vector<LayoutUnit> itemIncurredIncreases;
};

// Used for space distribution.
static Vector<size_t> indexesForUnfrozenAffectedTracks(const Vector<size_t>& spannedAffectedTracks,
    const UnsizedTracks& unsizedTracks, const Vector<LayoutUnit>& itemIncurredIncreases, ExtraSpaceDistributionTarget target, SpaceDistributionStep step)
{
    Vector<size_t> indexes;
    for (auto trackIndex : spannedAffectedTracks) {
        auto& track = unsizedTracks[trackIndex];
        if (track.affectedSize(target) + itemIncurredIncreases[trackIndex] < track.freezeLimit(target, step))
            indexes.append(trackIndex);
    }
    return indexes;
}

// Distributes space equally among trackIndexes in successive rounds, freezing tracks (per
// spaceDistributedToTrack, below) as needed, until space is exhausted or no tracks remain unfrozen.
static ItemSpaceDistributionState distributeSpaceEquallyAmongTracks(ItemSpaceDistributionState&& itemSpaceDistributionState, const Vector<size_t>& trackIndexes,
    const UnsizedTracks& unsizedTracks, ExtraSpaceDistributionTarget target, SpaceDistributionStep step)
{
    auto unfrozenTrackIndexes = indexesForUnfrozenAffectedTracks(trackIndexes, unsizedTracks, itemSpaceDistributionState.itemIncurredIncreases, target, step);
    while (!unfrozenTrackIndexes.isEmpty() && itemSpaceDistributionState.remainingSpace > 0) {
        auto tracksRemainingForDistributionCount = unfrozenTrackIndexes.size();

        // https://drafts.csswg.org/css-grid-1/#extra-space
        // Step 2.2, "Distribute space up to limits" (SpaceDistributionStep::UpToLimits): "Find the
        // item-incurred increase for each affected track by: distributing the space equally among these
        // tracks, freezing a track's item-incurred increase as its affected size + item-incurred increase
        // reaches its limit (and continuing to grow the unfrozen tracks as needed)."
        auto spaceDistributedToTrack = [&](size_t trackIndex) {
            auto spaceDistributed = itemSpaceDistributionState.remainingSpace / tracksRemainingForDistributionCount;
            auto& track = unsizedTracks[trackIndex];
            auto spaceRemainingUntilLimit = track.freezeLimit(target, step) - (track.affectedSize(target) + itemSpaceDistributionState.itemIncurredIncreases[trackIndex]);
            return std::min(spaceDistributed, spaceRemainingUntilLimit);
        };

        for (auto trackIndex : unfrozenTrackIndexes) {
            auto spaceDistributed = spaceDistributedToTrack(trackIndex);
            itemSpaceDistributionState.itemIncurredIncreases[trackIndex] += spaceDistributed;
            itemSpaceDistributionState.remainingSpace -= spaceDistributed;
            --tracksRemainingForDistributionCount;
        }

        unfrozenTrackIndexes = indexesForUnfrozenAffectedTracks(trackIndexes, unsizedTracks, itemSpaceDistributionState.itemIncurredIncreases, target, step);
    }
    return itemSpaceDistributionState;
}

// https://drafts.csswg.org/css-grid-1/#algo-spanning-flex-items
static ItemSpaceDistributionState distributeSpaceAmongFlexibleTracks(ItemSpaceDistributionState&& itemSpaceDistributionState, const TrackIndexes& spannedAffectedTracks,
    const UnsizedTracks& unsizedTracks)
{
    if (spannedAffectedTracks.isEmpty())
        return itemSpaceDistributionState;

    auto flexFactor = [&](size_t trackIndex) {
        // Only flexible tracks are affected in this phase, per isTrackAffectedForSpaceDistributionInPhase.
        ASSERT(unsizedTracks[trackIndex].trackSizingFunction.max.isFlex());
        return unsizedTracks[trackIndex].trackSizingFunction.max.flex().value;
    };

    double flexFactorSum = 0;
    for (auto trackIndex : spannedAffectedTracks)
        flexFactorSum += flexFactor(trackIndex);

    // Track the difference between the ideal share (double, the track's fraction of the flex factor
    // sum) and the snapped share (LayoutUnit, rounding down from the ideal share).
    double lastTrackRoundingError = 0;
    auto distributeToTrack = [&](size_t trackIndex, double share) {
        // Carry the fraction lost when snapping the previous track so flooring errors don't accumulate.
        share += lastTrackRoundingError;

        LayoutUnit spaceDistributed { share };
        lastTrackRoundingError = share - spaceDistributed.toDouble();
        ASSERT(lastTrackRoundingError >= 0);

        itemSpaceDistributionState.itemIncurredIncreases[trackIndex] += spaceDistributed;
        itemSpaceDistributionState.remainingSpace -= spaceDistributed;
    };

    // "if the sum of the flexible sizing functions of all flexible tracks spanned by the item is
    // greater than or equal to one, distributing space to such tracks according to the ratios of
    // their flexible sizing functions rather than distributing space equally; and if the sum is less
    // than one, distributing that proportion of space according to the ratios of their flexible
    // sizing functions..."
    // A span of 0fr tracks has no ratios to distribute by, so all of its space is distributed equally below.
    if (flexFactorSum) {
        auto spaceDistributedByRatio = std::min(flexFactorSum, 1.0) * itemSpaceDistributionState.remainingSpace.toDouble();
        for (auto trackIndex : spannedAffectedTracks)
            distributeToTrack(trackIndex, spaceDistributedByRatio * flexFactor(trackIndex) / flexFactorSum);
    }

    // "...and the rest equally"
    if (flexFactorSum < 1) {
        auto equalShare = itemSpaceDistributionState.remainingSpace.toDouble() / spannedAffectedTracks.size();
        for (auto trackIndex : spannedAffectedTracks)
            distributeToTrack(trackIndex, equalShare);
    }
    // All space should be distributed to flexible tracks as they do not have growth limits, though
    // flooring each share in double can leave a LayoutUnit undistributed or over-distributed.
    ASSERT(itemSpaceDistributionState.remainingSpace.abs() <= LayoutUnit::epsilon());
    return itemSpaceDistributionState;
}

// https://drafts.csswg.org/css-grid-1/#extra-space
// 2.4: whether distributing space beyond limits prioritizes this affected track.
NODELETE static bool isPrioritizedTrack(const UnsizedTrack& track, AffectedTrackSizingFunction affectedTrackSizingFunction)
{
    auto& maxTrackSizingFunction = track.trackSizingFunction.max;
    // FIXME: Treat a fit-content() track's max track sizing function as a fixed sizing function of its
    // argument once the track reaches its argument.
    switch (affectedTrackSizingFunction) {
    // "...when accommodating minimum contributions or accommodating min-content contributions into base
    // sizes: any affected track that happens to also have an intrinsic max track sizing function..."
    case AffectedTrackSizingFunction::IntrinsicMinimum:
    case AffectedTrackSizingFunction::ContentBasedMinimum:
        return maxTrackSizingFunction.isContentSized();
    // "...when accommodating max-content contributions into base sizes: any affected track that happens
    // to also have a max-content max track sizing function..."
    case AffectedTrackSizingFunction::AutoOrMaxContentMinimum:
    case AffectedTrackSizingFunction::MaxContentMinimum:
        if (auto breadth = maxTrackSizingFunction.tryBreadth())
            return breadth->isAuto() || (breadth->isLength() && breadth->length().isMaxContent());
        return true;
    // "...when accommodating any contribution into growth limits: any affected track that has an
    // intrinsic max track sizing function."
    case AffectedTrackSizingFunction::IntrinsicMaximum:
    case AffectedTrackSizingFunction::MaxContentMaximum:
        return maxTrackSizingFunction.isContentSized();
    }
    ASSERT_NOT_REACHED();
    return false;
}

// https://drafts.csswg.org/css-grid-1/#extra-space
// "This step prioritizes the distribution of space for accommodating size contributions beyond the
// tracks' current growth limits based on the types of their max track sizing functions."
static Vector<size_t> prioritizedTracks(const Vector<size_t>& spannedAffectedTracks,
    const UnsizedTracks& unsizedTracks, AffectedTrackSizingFunction affectedTrackSizingFunction)
{
    Vector<size_t> trackIndexes;
    for (auto trackIndex : spannedAffectedTracks) {
        if (isPrioritizedTrack(unsizedTracks[trackIndex], affectedTrackSizingFunction))
            trackIndexes.append(trackIndex);
    }
    return trackIndexes;
}

// https://drafts.csswg.org/css-grid-1/#extra-space
// 2.4: whether space beyond limits is distributed to all affected tracks when there are no such tracks.
NODELETE static bool fallsBackToAllAffectedTracks(AffectedTrackSizingFunction affectedTrackSizingFunction)
{
    switch (affectedTrackSizingFunction) {
    // "when accommodating minimum contributions or accommodating min-content contributions into base
    // sizes: any affected track that happens to also have an intrinsic max track sizing function; if
    // there are no such tracks, then all affected tracks."
    // "when accommodating max-content contributions into base sizes: any affected track that happens
    // to also have a max-content max track sizing function; if there are no such tracks, then all
    // affected tracks."
    case AffectedTrackSizingFunction::IntrinsicMinimum:
    case AffectedTrackSizingFunction::ContentBasedMinimum:
    case AffectedTrackSizingFunction::AutoOrMaxContentMinimum:
    case AffectedTrackSizingFunction::MaxContentMinimum:
        return true;
    // "when accommodating any contribution into growth limits: any affected track that has an
    // intrinsic max track sizing function."
    case AffectedTrackSizingFunction::IntrinsicMaximum:
    case AffectedTrackSizingFunction::MaxContentMaximum:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

// https://drafts.csswg.org/css-grid-1/#extra-space
// Some tracks may need their growth limit changed from infinite to finite while distributing to
// intrinsic maximums.
TrackIndexes ExtraSpaceDistributor::distributeExtraSpace(ExtraSpaceDistributionTarget spaceDistributionTarget, AffectedTrackSizingFunction affectedTrackSizingFunction,
    const TrackIndexes& affectedTracksIndexes, const Vector<LayoutUnit>& sizeContributions, const GridItemIndexes& accommodatedItemsIndexes,
    const PlacedGridItemSpanList& gridItemSpanList, UnsizedTracks& unsizedTracks, LayoutUnit gapSize, ResolveIntrinsicTrackSizesPhase phase)
{
    ASSERT(accommodatedItemsIndexes.size() == sizeContributions.size());

    // 1. Maintain separately for each affected track a planned increase, initially set to 0. The
    // vector is keyed by track index. Non-affected tracks that receive space in 2.3 also get a
    // planned increase, per https://github.com/w3c/csswg-drafts/issues/3648.
    Vector<LayoutUnit> plannedIncreases(unsizedTracks.size());

    TrackIndexes spannedAffectedTracksIndexes;
    TrackIndexes nonAffectedTracksIndexes;

    // 2. For each accommodated item...
    for (auto [contributionIndex, gridItemIndex] : WTF::indexedRange(accommodatedItemsIndexes)) {
        // considering only tracks the item spans:
        auto itemSpan = gridItemSpanList[gridItemIndex];

        // Partition the spanned tracks into the affected tracks, which receive space in 2.2, and
        // the non-affected tracks, which can only receive space in 2.3.
        Vector<size_t> spannedAffectedTracks;
        Vector<size_t> spannedNonAffectedTracks;
        for (size_t trackIndex = itemSpan.begin(); trackIndex < itemSpan.end(); ++trackIndex) {
            if (affectedTracksIndexes.contains(trackIndex))
                spannedAffectedTracks.append(trackIndex);
            else
                spannedNonAffectedTracks.append(trackIndex);
        }
        for (auto trackIndex : spannedAffectedTracks)
            spannedAffectedTracksIndexes.appendIfNotContains(trackIndex);

        // https://drafts.csswg.org/css-grid-1/#extra-space
        // 2.1. "Find the space to distribute: Subtract the affected size of every spanned track
        // (not just the affected tracks) from the item's size contribution, flooring it at
        // zero. (For infinite growth limits, substitute the track's base size.)
        //  This remaining size contribution is the space to distribute."
        // https://drafts.csswg.org/css-grid-1/#gutters
        // For the purpose of track sizing, each gutter is treated as an extra, empty,
        // fixed-size track of the specified size, which is spanned by any
        // grid items that span across its corresponding grid line.
        LayoutUnit spannedSizes;
        for (size_t trackIndex = itemSpan.begin(); trackIndex < itemSpan.end(); ++trackIndex)
            spannedSizes += unsizedTracks[trackIndex].affectedSize(spaceDistributionTarget);
        auto spannedGutters = GridLayoutUtils::totalGuttersSize(itemSpan.distance(), { }, gapSize);
        auto initialSpaceToDistribute = std::max(0_lu, sizeContributions[contributionIndex] - spannedSizes - spannedGutters);
        if (!initialSpaceToDistribute)
            continue;

        // 2.2. Distribute space up to limits:
        ItemSpaceDistributionState itemSpaceDistributionState { initialSpaceToDistribute, Vector<LayoutUnit>(unsizedTracks.size()) };
        if (phase == ResolveIntrinsicTrackSizesPhase::FlexibleTracks)
            itemSpaceDistributionState = distributeSpaceAmongFlexibleTracks(WTF::move(itemSpaceDistributionState), spannedAffectedTracks, unsizedTracks);
        else
            itemSpaceDistributionState = distributeSpaceEquallyAmongTracks(WTF::move(itemSpaceDistributionState), spannedAffectedTracks, unsizedTracks, spaceDistributionTarget, SpaceDistributionStep::UpToLimits);

        // https://drafts.csswg.org/css-grid-1/#extra-space
        // 2.3. "Distribute space to non-affected tracks: If extra space remains at this point, and
        // the item spans both affected tracks and non-affected tracks, distribute space as for the
        // previous step, but into the non-affected tracks instead."
        if (itemSpaceDistributionState.remainingSpace > 0 && !spannedAffectedTracks.isEmpty() && !spannedNonAffectedTracks.isEmpty()) {
            itemSpaceDistributionState = distributeSpaceEquallyAmongTracks(WTF::move(itemSpaceDistributionState), spannedNonAffectedTracks, unsizedTracks, spaceDistributionTarget, SpaceDistributionStep::ToNonAffectedTracks);
            // Several items can span the same non-affected track, so only record it once.
            for (auto trackIndex : spannedNonAffectedTracks) {
                if (itemSpaceDistributionState.itemIncurredIncreases[trackIndex])
                    nonAffectedTracksIndexes.appendIfNotContains(trackIndex);
            }
        }

        // https://drafts.csswg.org/css-grid-1/#extra-space
        // 2.4. "Distribute space beyond limits: If extra space remains at this point, unfreeze and
        // continue to distribute space to the item-incurred increase of…"
        if (itemSpaceDistributionState.remainingSpace > 0) {
            auto prioritizedTracks = Layout::prioritizedTracks(spannedAffectedTracks, unsizedTracks, affectedTrackSizingFunction);
            itemSpaceDistributionState = distributeSpaceEquallyAmongTracks(WTF::move(itemSpaceDistributionState), prioritizedTracks, unsizedTracks, spaceDistributionTarget, SpaceDistributionStep::BeyondLimitsToPrioritizedTracks);

            // "(which can change which tracks continue to receive space in this step)"
            // FIXME: Stop prioritizing a fit-content() track that reaches its argument.
            // "...if there are no such tracks, then all affected tracks."
            if (fallsBackToAllAffectedTracks(affectedTrackSizingFunction) && prioritizedTracks.isEmpty())
                itemSpaceDistributionState = distributeSpaceEquallyAmongTracks(WTF::move(itemSpaceDistributionState), spannedAffectedTracks, unsizedTracks, spaceDistributionTarget, SpaceDistributionStep::BeyondLimitsToAllAffectedTracks);
        }

        // 2.5. For each affected track, if its item-incurred increase is larger than its planned
        // increase, set the planned increase to that value. This covers every spanned track, since
        // non-affected tracks can also have received space in 2.3.
        for (size_t trackIndex = itemSpan.begin(); trackIndex < itemSpan.end(); ++trackIndex)
            plannedIncreases[trackIndex] = std::max(plannedIncreases[trackIndex], itemSpaceDistributionState.itemIncurredIncreases[trackIndex]);
    }

    // 3. "Update the tracks' affected sizes by adding in the planned increase [...] (If the affected
    // size is an infinite growth limit, set it to the track's base size plus the planned increase.)"
    if (spaceDistributionTarget == ExtraSpaceDistributionTarget::BaseSizes) {
        for (auto trackIndex : spannedAffectedTracksIndexes)
            unsizedTracks[trackIndex].baseSize += plannedIncreases[trackIndex];
        for (auto trackIndex : nonAffectedTracksIndexes)
            unsizedTracks[trackIndex].baseSize += plannedIncreases[trackIndex];
        return { };
    }

    ASSERT(spaceDistributionTarget == ExtraSpaceDistributionTarget::GrowthLimits);
    TrackIndexes tracksWhoseGrowthLimitBecameFinite;
    auto updateGrowthLimit = [&](size_t trackIndex) {
        auto& track = unsizedTracks[trackIndex];
        auto plannedIncrease = plannedIncreases[trackIndex];
        if (track.growthLimit != LayoutUnit::max())
            track.growthLimit += plannedIncrease;
        else {
            ASSERT(track.growthLimit == LayoutUnit::max());
            track.growthLimit = track.baseSize + plannedIncrease;
            if (affectedTrackSizingFunction == AffectedTrackSizingFunction::IntrinsicMaximum)
                tracksWhoseGrowthLimitBecameFinite.append(trackIndex);
        }
    };
    for (auto trackIndex : spannedAffectedTracksIndexes)
        updateGrowthLimit(trackIndex);
    for (auto trackIndex : nonAffectedTracksIndexes)
        updateGrowthLimit(trackIndex);
    if (affectedTrackSizingFunction != AffectedTrackSizingFunction::IntrinsicMaximum)
        ASSERT(tracksWhoseGrowthLimitBecameFinite.isEmpty());
    return tracksWhoseGrowthLimitBecameFinite;
}

} // namespace WebCore::Layout
