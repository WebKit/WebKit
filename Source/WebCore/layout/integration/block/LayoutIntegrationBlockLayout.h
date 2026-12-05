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

#include <WebCore/BlockLayoutState.h>
#include <WebCore/LayoutUnit.h>
#include <wtf/CheckedRef.h>
#include <wtf/Vector.h>

namespace WebCore {

enum class RelayoutChildren : bool;

class LayoutRepainter;
class RenderBlock;
class RenderBlockFlow;
class RenderMultiColumnFlow;
class RenderBox;
class RenderTableCell;
class RenderView;

enum class FixedPositionObjectsOnly : bool;

namespace Layout {
struct BlockLayoutResult;
struct ConstraintsForBlockContent;
}

namespace LayoutIntegration {

class BlockIntegrationUtils;
class ColumnBalancer;
class PaintInvalidation;

class BlockLayout {
public:
    explicit BlockLayout(RenderBlockFlow&, ColumnBalancer* = nullptr);
    ~BlockLayout();

    // The root's inline content that changed, between repaintLogicalTop and repaintLogicalBottom, is invalidated once the root has its
    // overflow (RenderBlockFlow::layoutBlock, repaintInlineContentAfterLayout).
    void layout(RelayoutChildren, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom);
    // The min-content and max-content inline sizes of the root's content (css-sizing-3 §5.1), from the block formatting context that lays it out.
    static std::pair<LayoutUnit, LayoutUnit> computeIntrinsicInlineSizes(const RenderBlockFlow&);
    // Whether a new definite block size of the root changes the layout of its content, like the one flex and grid layout give an item they stretch
    // (css-flexbox-1 §9.4 step 11). The render tree path registers percentage height descendants for that; the block formatting context does not.
    static bool contentDependsOnBlockSize(const RenderBlockFlow&);
    // Like RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged for the percentage height descendants of a flex or grid
    // item or a table cell whose intrinsic inline sizes the block formatting context measures, which it does not register.
    static void invalidateIntrinsicInlineSizesIfPercentageBasisChanged(RenderBlockFlow&);
    // A block container whose layout something outside the block formatting context starts (RenderBlockFlow::layoutBlock), like the frame view,
    // a flex or grid container, a table or the containing block of an out-of-flow box, which it lays out and finishes.
    static void layoutBlockContainer(RenderBlockFlow&, RelayoutChildren);
    // An out-of-flow block container, which the block formatting context places when it lays it out (layoutOutOfFlowBox).
    static bool placesOutOfFlowBox(const RenderBox&);
    // The root of the block formatting context that the block container is in or is the root of, which lays out the out-of-flow boxes whose
    // containing block is the block container.
    static CheckedPtr<RenderBlockFlow> blockFormattingContextRoot(RenderBlock&);
    // Any out-of-flow box of a containing block another formatting context lays out, like a table, a flex or a grid container, which the block
    // formatting context lays out from that layout (RenderBlock::layoutOutOfFlowBoxes) when it needs it.
    static void layoutOutOfFlowBoxOfOtherFormattingContext(RenderBox&, const RenderBlock& containingBlock, RelayoutChildren, FixedPositionObjectsOnly);
    // Like RenderBlock::simplifiedNormalFlowLayout for a block container whose content the block formatting context lays out, which only needs
    // the overflow of its content recomputed (RenderObject::needsSimplifiedNormalFlowLayout).
    static void simplifiedLayoutOfContent(RenderBlockFlow&);
    // Like RenderBlock::simplifiedLayout for a block container whose content the block formatting context lays out, which only needs its overflow
    // recomputed or its out-of-flow boxes laid out. False when it needs more, like a move of the box as an out-of-flow box.
    static bool simplifiedLayout(RenderBlockFlow&);
    // A block container in the content of a root whose auto scrollbars came or went after its flex container's layout, which the layout of the
    // root lays out again. False when the render tree lays it out again on its own (RenderBlock::relayoutRenderBlockForScrollbarChange).
    static bool relayoutForScrollbarChange(RenderBlock&);
    // Whether the block containers in the block formatting context of the content need no more than that either (RenderBlock::canPerformSimplifiedLayout),
    // or one needs the block formatting context to lay it out, like one whose out-of-flow box needs its static position.
    static bool canLayOutContentSimplified(const RenderBlockFlow&);
    // A multi-column flow, from the layout of its multi-column container.
    static void layoutMultiColumnFlowContent(RenderMultiColumnFlow&, RelayoutChildren, ColumnBalancer&);
    // The out-of-flow boxes registered on the root or on a block container inside it, once their containing block has its size
    // (RenderBlockFlow::layoutBlock, RenderBlock::simplifiedLayout); RelayoutChildren::Yes when the render tree path would lay them all out again.
    void layoutOutOfFlowBoxes(const RenderBlock& containingBlock, RelayoutChildren);

private:
    // An item of a flex or grid container, a -webkit-box or a MathML box, which its container sizes, or a box its owner or the formatting
    // context of its parent lays out apart from the normal flow of its parent.
    static void layoutItem(RenderBlockFlow&, RelayoutChildren);
    // A table cell, which its table and row size.
    static void layoutTableCell(RenderTableCell&, RelayoutChildren);
    // The view or an SVG foreignObject, which size themselves.
    static void layoutViewOrForeignObject(RenderBlockFlow&, RelayoutChildren);
    // A form control block container, whose own code sizes it.
    static void layoutFormControl(RenderBlockFlow&, RelayoutChildren);
    // An out-of-flow box whose containing block's own layout lays it out, which the block formatting context sizes and places.
    static void layoutOutOfFlowBox(RenderBlockFlow&, RelayoutChildren);
    // The rendered legend of the root, a fieldset, which the block formatting context lays out and puts in the root's block-start border before
    // the root's content (BlockFormattingContext::layoutRenderedLegend), instead of RenderBlock::layoutExcludedChildren. align-content moves the
    // content in the content box only, not the legend, unlike in the render tree.
    void layoutRenderedLegend(RelayoutChildren);
    static void layoutRootContent(RenderBlockFlow&, RelayoutChildren, const Function<LayoutUnit(LayoutUnit)>* rootBorderBoxBlockSize, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom);
    static bool updateColumnSizes(RenderBlockFlow& container, LayoutUnit columnHeightAvailable);
    static void finishRootLayout(RenderBlockFlow&, LayoutUnit afterPaddingEdge, LayoutUnit previousBlockSize, RelayoutChildren, LayoutRepainter&, LayoutUnit repaintLogicalTop, LayoutUnit repaintLogicalBottom);
    Layout::BlockLayoutResult layoutMultiColumnContainerContent(BlockIntegrationUtils&, const RenderBlockFlow& container, const Layout::ConstraintsForBlockContent&, const Layout::BlockLayoutState& flowBlockLayoutState, const Layout::RootLineGrid&, NOESCAPE const Function<Layout::BlockLayoutResult()>& layoutContent);
    void finishMultiColumnFlowLayout(const RenderMultiColumnFlow&);
    void layoutContent(RelayoutChildren, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom);
    bool updateRenderers(const Layout::BlockLayoutResult&, PaintInvalidation&, RelayoutChildren);
    void layoutOutOfFlowBoxes(const RenderBlock& containingBlock, PaintInvalidation&, RelayoutChildren, RenderBox* onlyOutOfFlowBox = nullptr);
    std::optional<Layout::LineGridInLayoutState> lineGridOfOutOfFlowContainingBlock(const RenderBlock&) const;
    void layOutInlineContentWithAutoScrollbarChangesAgain(BlockIntegrationUtils&, const RenderBox& layoutRoot);

    RenderBlockFlow& rootRenderer() const { return m_rootRenderer; }

    const CheckedRef<RenderBlockFlow> m_rootRenderer;
    // The balancing of the columns of the root when it is a multi-column flow, across the layout passes of its multi-column container.
    ColumnBalancer* m_columnBalancer { nullptr };
    // The balancing of the columns of the root when it is a multi-column container, which the column sets in its content tell where they start.
    ColumnBalancer* m_containerColumnBalancer { nullptr };
    // The border box block size of the root for the one its content gives it, which align-content aligns its content in, when the block
    // formatting context sizes the root (layoutItem), and RenderBox::computeLogicalHeight's otherwise.
    const Function<LayoutUnit(LayoutUnit)>* m_rootBorderBoxBlockSize { nullptr };
    // The multi-column flows of the multi-column containers in the root's content whose layout the commit finishes.
    struct MultiColumnFlowLayout;
    Vector<std::unique_ptr<MultiColumnFlowLayout>> m_multiColumnFlowLayouts;
    // The line grids of the content of the containing blocks the block formatting context laid out, which the out-of-flow boxes in them get.
    Vector<std::pair<CheckedRef<const RenderBox>, Layout::LineGridInLayoutState>> m_outOfFlowContainingBlockLineGrids;
    // The boxes whose auto scrollbars came or went in the last commit, which the block formatting context lays out again.
    Vector<CheckedRef<RenderBlock>> m_boxesWithAutoScrollbarChanges;
};

} // namespace LayoutIntegration
} // namespace WebCore
