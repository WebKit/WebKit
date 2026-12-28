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

#include "AdjoiningMargins.h"
#include "LayoutUnit.h"
#include "WritingMode.h"
#include <optional>

namespace WebCore {

class RenderBox;

namespace Layout {

class BoxGeometry;
struct ContainingBlockState;

// https://drafts.csswg.org/css2/#collapsing-margins
class BlockMarginCollapse {
public:
    // "top and bottom margins of a box that does not establish a new block formatting context and that has zero computed 'min-height', zero
    // or 'auto' computed 'height', and no in-flow children" (CSS 2.2 §8.3.1), once its content did not separate them.
    static bool marginsCollapseThrough(const RenderBox&, const BoxGeometry&, std::optional<LayoutUnit> containingBlockContentBoxBlockSize, WritingMode);

    class BlockContainer {
    public:
        // The margins that collapse with its block-start edge, its own included, complete once its content is laid out.
        const AdjoiningMargins& collapsedBlockStartMargins() const LIFETIME_BOUND { return m_collapsedBlockStartMargins; }

    private:
        friend class BlockMarginCollapse;
        AdjoiningMargins m_collapsedBlockStartMargins;
        // "top margin of a box and top margin of its first in-flow child": the containing block was still waiting for its block start when
        // the block container started.
        bool m_blockStartMarginCollapsesWithContainingBlock { false };
    };

    const AdjoiningMargins& adjoiningMargins() const LIFETIME_BOUND { return m_adjoiningMargins; }
    // The last edge that separated margins, where the adjoining margins start.
    LayoutUnit adjoiningMarginsStart() const { return m_adjoiningMarginsStart; }
    LayoutUnit collapsedMarginEnd() const { return m_adjoiningMarginsStart + m_adjoiningMargins.collapsedValue(); }

    void resetAdjoiningMargins(LayoutUnit adjoiningMarginsStart);
    void startBlockContainer(ContainingBlockState& blockContainerState, const ContainingBlockState&);
    void endBlockContainer(const ContainingBlockState& blockContainerState, ContainingBlockState&);
    void addCollapsedThroughBlockEndMargin(const ContainingBlockState& blockContainerState, ContainingBlockState&);
    void addBlockEndMargin(LayoutUnit, bool collapsesWithChildren, LayoutUnit borderBoxBlockEnd);

private:
    AdjoiningMargins m_adjoiningMargins;
    LayoutUnit m_adjoiningMarginsStart;
};

}
}
