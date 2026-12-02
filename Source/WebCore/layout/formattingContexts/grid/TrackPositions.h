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
#include "LayoutUnit.h"
#include <wtf/Vector.h>

namespace WebCore {
namespace Layout {

class TrackPositions {
public:
    TrackPositions(TrackSizes&& sizes, Vector<LayoutUnit>&& trackStarts, LayoutUnit leadingOffset, LayoutUnit distributedSpacePerGutter)
        : m_sizes(WTF::move(sizes))
        , m_trackStarts(WTF::move(trackStarts))
        , m_leadingOffset(leadingOffset)
        , m_distributedSpacePerGutter(distributedSpacePerGutter)
    {
        ASSERT(m_sizes.size() == m_trackStarts.size());
    }

    const TrackSizes& sizes() const LIFETIME_BOUND { return m_sizes; }
    TrackSizes takeSizes() && { return WTF::move(m_sizes); }

    LayoutUnit trackStart(size_t trackIndex) const { return m_trackStarts[trackIndex]; }
    LayoutUnit trackEnd(size_t trackIndex) const { return trackStart(trackIndex) + m_sizes[trackIndex]; }

    // The start edge of the track that begins at gridLine. The last line is the end edge of the last track.
    // The lines inside a run of collapsed tracks coincide.
    LayoutUnit gridLinePosition(size_t gridLine) const
    {
        if (gridLine < m_trackStarts.size())
            return trackStart(gridLine);
        ASSERT(gridLine == m_trackStarts.size());
        return m_trackStarts.isEmpty() ? m_leadingOffset : trackEnd(gridLine - 1);
    }

    LayoutUnit gridAreaSize(size_t startLine, size_t endLine) const
    {
        ASSERT(endLine > startLine);
        return trackEnd(endLine - 1) - trackStart(startLine);
    }

    // Only used by RenderGrid, for its offsetBetweenTracks(). The track starts already include these offsets.
    LayoutUnit leadingOffset() const { return m_leadingOffset; }
    LayoutUnit distributedSpacePerGutter() const { return m_distributedSpacePerGutter; }

private:
    TrackSizes m_sizes;
    Vector<LayoutUnit> m_trackStarts;
    LayoutUnit m_leadingOffset;
    LayoutUnit m_distributedSpacePerGutter;
};

struct UsedTrackPositions {
    TrackPositions columns;
    TrackPositions rows;
};

} // namespace Layout
} // namespace WebCore
