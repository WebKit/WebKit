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
#include "ContentAligner.h"

#include "GridLayoutUtils.h"
#include "StyleContentAlignmentData.h"
#include <numeric>
#include <wtf/IndexedRange.h>
#include <wtf/Vector.h>

namespace WebCore {
namespace Layout {

enum class ContentAlignmentEdge : uint8_t {
    Start,
    Center,
    End
};

static ContentAlignmentEdge edgeForContentPosition(const StyleContentAlignmentData& usedContentAlignment)
{
    switch (usedContentAlignment.position()) {
    // https://drafts.csswg.org/css-align-3/#valdef-align-content-normal
    // normal behaves as stretch, and stretch falls back to flow-start once the auto tracks are stretched, which
    // is part of track sizing (https://drafts.csswg.org/css-grid-2/#algo-stretch). So both leave the tracks at the start.
    case ContentPosition::Normal:
    case ContentPosition::Start:
    // https://drafts.csswg.org/css-align-3/#valdef-align-content-flex-start
    case ContentPosition::FlexStart:
        return ContentAlignmentEdge::Start;
    case ContentPosition::Center:
        return ContentAlignmentEdge::Center;
    case ContentPosition::End:
    case ContentPosition::FlexEnd:
        return ContentAlignmentEdge::End;
    case ContentPosition::Left:
    case ContentPosition::Right:
        // The formatting context maps left and right to start and end before the tracks are aligned.
        ASSERT_NOT_REACHED();
        return ContentAlignmentEdge::Start;
    case ContentPosition::Baseline:
    case ContentPosition::LastBaseline:
        ASSERT_NOT_IMPLEMENTED_YET();
        return ContentAlignmentEdge::Start;
    }
    ASSERT_NOT_REACHED();
    return ContentAlignmentEdge::Start;
}

static LayoutUnit computeLeftoverSpace(const TrackSizes& trackSizes, const BitVector& collapsedTracks, LayoutUnit gap, std::optional<LayoutUnit> alignmentContainerSize)
{
    if (!alignmentContainerSize)
        return { };
    auto tracksAndGuttersSize = std::reduce(trackSizes.begin(), trackSizes.end()) + GridLayoutUtils::totalGuttersSize(trackSizes.size(), collapsedTracks, gap);
    return *alignmentContainerSize - tracksAndGuttersSize;
}

static ContentAlignmentEdge usedAlignmentEdge(const StyleContentAlignmentData& usedContentAlignment, LayoutUnit leftoverSpace)
{
    auto edge = edgeForContentPosition(usedContentAlignment);
    auto overflow = usedContentAlignment.overflow();
    switch (usedContentAlignment.distribution()) {
    case ContentDistribution::Default:
    // Like normal, stretch leaves the tracks at the start here (see edgeForContentPosition).
    case ContentDistribution::Stretch:
        break;
    case ContentDistribution::SpaceBetween:
    case ContentDistribution::SpaceAround:
    case ContentDistribution::SpaceEvenly:
        ASSERT_NOT_IMPLEMENTED_YET();
        break;
    }
    // https://drafts.csswg.org/css-align-3/#overflow-values
    // safe: "If the size of the alignment subject overflows the alignment container, the alignment subject is
    // instead aligned as if the alignment mode were start."
    if (leftoverSpace < 0 && overflow == OverflowAlignment::Safe)
        edge = ContentAlignmentEdge::Start;
    return edge;
}

static LayoutUnit firstTrackOffsetForEdge(ContentAlignmentEdge edge, LayoutUnit leftoverSpace)
{
    switch (edge) {
    case ContentAlignmentEdge::Start:
        return { };
    case ContentAlignmentEdge::Center:
        return leftoverSpace / 2;
    case ContentAlignmentEdge::End:
        return leftoverSpace;
    }
    ASSERT_NOT_REACHED();
    return { };
}

// The tracks follow one another from the leading offset, with a gutter after each non-collapsed track but the
// last. A collapsed track starts where the next non-collapsed track starts, and the collapsed tracks after the
// last non-collapsed one start at its end edge.
static Vector<LayoutUnit> computeTrackStarts(const TrackSizes& trackSizes, const BitVector& collapsedTracks, LayoutUnit gap, LayoutUnit leadingOffset, size_t nonCollapsedTracksCount)
{
    Vector<LayoutUnit> starts(ReserveCapacityTag { }, trackSizes.size());
    auto nextTrackStart = leadingOffset;
    size_t nonCollapsedTracksSoFar = 0;
    for (auto [trackIndex, trackSize] : WTF::indexedRange(trackSizes)) {
        starts.append(nextTrackStart);
        nextTrackStart += trackSize;
        bool hasGutterAfterTrack = !collapsedTracks.get(trackIndex) && ++nonCollapsedTracksSoFar < nonCollapsedTracksCount;
        if (hasGutterAfterTrack)
            nextTrackStart += gap;
    }
    return starts;
}

TrackPositions ContentAligner::alignTracks(TrackSizes&& trackSizes, const BitVector& collapsedTracks, LayoutUnit gap, const StyleContentAlignmentData& usedContentAlignment,
    std::optional<LayoutUnit> alignmentContainerSize)
{
    // https://drafts.csswg.org/css-align-3/#distribution-grid
    // The alignment subjects are the grid tracks. A collapsed track is not one: its gutters collapse, including
    // any space distributed into them (https://drafts.csswg.org/css-grid-2/#collapsed-track).
    auto nonCollapsedTracksCount = trackSizes.size() - collapsedTracks.bitCount();

    auto leftoverSpace = computeLeftoverSpace(trackSizes, collapsedTracks, gap, alignmentContainerSize);
    auto leadingOffset = firstTrackOffsetForEdge(usedAlignmentEdge(usedContentAlignment, leftoverSpace), leftoverSpace);
    auto trackStarts = computeTrackStarts(trackSizes, collapsedTracks, gap, leadingOffset, nonCollapsedTracksCount);
    return { WTF::move(trackSizes), WTF::move(trackStarts), leadingOffset, { } };
}

} // namespace Layout
} // namespace WebCore
