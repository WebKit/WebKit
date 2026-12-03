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

#include "GridFormattingContext.h"
#include "GridLayoutUtils.h"
#include "GridTypeAliases.h"

namespace WebCore::Layout {

struct GridAreaSizes;
struct GridLayoutState;
struct UsedTrackPositions;

// The border box position of each grid item within its grid area, and the margins used to align it,
// indexed in the same order as the placed grid items.
struct GridItemAlignmentResult {
    BorderBoxPositions inlineAxisPositions;
    BorderBoxPositions blockAxisPositions;
    Vector<UsedMargins> inlineMargins;
    Vector<UsedMargins> blockMargins;
};

class GridItemAligner {
public:
    NODELETE GridItemAligner(const GridFormattingContext&, const GridLayoutState&);

    // Aligns each sized grid item within its grid area (margins, baseline alignment, then
    // self-alignment).
    GridItemAlignmentResult alignGridItems(const PlacedGridItems&, const UsedInlineSizes&, const UsedBlockSizes&, const GridAreaSizes&, const UsedTrackPositions&) const;

private:
    const GridFormattingContext& formattingContext() const LIFETIME_BOUND { return m_gridFormattingContext; }
    const GridLayoutState& layoutState() const LIFETIME_BOUND { return m_gridLayoutState; }

    const GridFormattingContext& m_gridFormattingContext;
    const GridLayoutState& m_gridLayoutState;
};

} // namespace WebCore::Layout
