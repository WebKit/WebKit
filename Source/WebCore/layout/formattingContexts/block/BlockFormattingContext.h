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

#include "BlockFormattingConstraints.h"
#include "BlockItem.h"
#include "BlockMarginCollapse.h"
#include "LayoutBoxGeometry.h"
#include <wtf/CheckedRef.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

class RenderBlockFlow;
class RenderBox;

namespace Style {
class ComputedStyle;
}

namespace Layout {

struct BlockLayoutResult {
    struct Box {
        CheckedRef<const RenderBox> renderer;
        // From the inline-start and block-start edges of the containing block's border box, in its direction. Margins follow the containing
        // block's direction, border and padding the box's.
        BoxGeometry geometry;
        // Of the content box (css-sizing-3 §2.1), which an auto block size resolves to (CSS 2.2 §10.6.3).
        LayoutUnit maxContentBlockSize;
        // The margins that collapse with each block-axis edge of the box, its own included, which render tree layout reads from a box it does not lay out again.
        AdjoiningMargins collapsedBlockStartMargins;
        AdjoiningMargins collapsedBlockEndMargins;
        bool collapsedBlockStartMarginsAreQuirky { false };
        bool collapsedBlockEndMarginsAreQuirky { false };
    };
    // Post-order: descendants come before their ancestors.
    Vector<Box> boxes;
    LayoutUnit maxContentBlockSize;
};

// A box whose content is being laid out.
struct BoxState {
    CheckedRef<const RenderBlockFlow> box;
    BoxGeometry geometry;
    // From the block-start edge of the root's border box. Unknown while its block-start margin can still collapse with the margins that follow it (CSS 2.2 §8.3.1).
    std::optional<LayoutUnit> borderBoxBlockStart;
    BlockMarginCollapse::CollapsedMargins collapsedMargins;

    LayoutUnit contentBoxBlockStart(const ConstraintsForBlockContent& constraintsForContent) const
    {
        ASSERT(borderBoxBlockStart);
        return *borderBoxBlockStart + constraintsForContent.logicalTop();
    }
};

class BlockFormattingContext {
    WTF_MAKE_TZONE_ALLOCATED(BlockFormattingContext);
public:
    explicit BlockFormattingContext(const RenderBlockFlow& root);

    BlockLayoutResult layout(const ConstraintsForBlockContent&);

private:
    struct ContainingBlock {
        BoxState boxState;
        ConstraintsForBlockContent constraintsForContent;
    };

    void layoutBlockItems(const BlockItemList&, BlockLayoutResult&);
    void handleBlockContainerStart(const RenderBlockFlow&);
    void handleBlockContainerEnd(const RenderBlockFlow&, BlockLayoutResult&);
    enum class MarginsSeparatedAtBlockEnd : bool { No, Yes };
    void placeInContainingBlock(BoxState&&, const ConstraintsForBlockContent& constraintsForContent, MarginsSeparatedAtBlockEnd, BlockLayoutResult&);
    void resolveBorderBoxBlockStarts(BoxState&, const ConstraintsForBlockContent& constraintsForContent);

    BoxState computeBoxState(const RenderBlockFlow&, const ConstraintsForBlockContent&, const Style::ComputedStyle& parentStyle) const;
    ConstraintsForBlockContent computeConstraintsForContent(const BoxState&, const ConstraintsForBlockContent&) const;
    BoxGeometry computeBorderAndPadding(const RenderBox&, LayoutUnit containingBlockInlineSize) const;
    void computeInlineSizeAndMargins(const RenderBox&, const ConstraintsForBlockContent&, const Style::ComputedStyle& parentStyle, BoxGeometry&) const;
    IntrinsicWidthConstraints computeIntrinsicInlineSizes(const RenderBlockFlow&) const;
    void computeBlockSize(const RenderBox&, LayoutUnit maxContentBlockSize, const ConstraintsForBlockContent&, BoxGeometry&) const;

    const RenderBlockFlow& root() const { return m_root; }

    const CheckedRef<const RenderBlockFlow> m_root;
    Vector<ContainingBlock> m_containingBlockChain;
    BlockMarginCollapse m_marginCollapse;
};

}
}
