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
#include "BlockFormattingContext.h"

#include "BlockFormattingUtils.h"
#include "BlockItemsBuilder.h"
#include "BlockQuirks.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectDocument.h"
#include "RenderObjectInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "UsedStyle.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {
namespace Layout {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BlockFormattingContext);

BlockFormattingContext::BlockFormattingContext(const RenderBlockFlow& root)
    : m_root(root)
    , m_marginCollapse(root)
{
}

BlockLayoutResult BlockFormattingContext::layout(const ConstraintsForBlockContent& constraints)
{
    ASSERT(m_containingBlockChain.isEmpty());
    auto result = BlockLayoutResult { };
    m_containingBlockChain.append({
        .boxState = {
            .box = root(),
            .geometry = { },
            .borderBoxBlockStart = 0_lu,
            .collapsedMargins = { }
        },
        .constraintsForContent = constraints
    });
    // "Margins of elements that establish new block formatting contexts [...] do not collapse with their in-flow children." (CSS 2.2 §8.3.1)
    m_marginCollapse.resetAdjoiningMargins(m_containingBlockChain.last().boxState.contentBoxBlockStart(constraints));
    // FIXME: Keep the block items across layouts and invalidate them on tree and formatting context participation changes.
    layoutBlockItems(BlockItemsBuilder { root() }.build(), result);

    ASSERT(m_containingBlockChain.size() == 1);
    // "If it has block-level children, the height is the distance between the top margin-edge of the topmost block-level child box and the
    // bottom margin-edge of the bottommost block-level child box." (CSS 2.2 §10.6.7) Negative margins may pull that above the content box top.
    result.maxContentBlockSize = std::max(0_lu, m_marginCollapse.rootContentBoxBlockEnd(root()) - m_containingBlockChain.last().boxState.contentBoxBlockStart(constraints));
    return result;
}

void BlockFormattingContext::layoutBlockItems(const BlockItemList& blockItems, BlockLayoutResult& result)
{
    for (auto& blockItem : borrow(blockItems)) {
        CheckedRef box = blockItem.box();
        switch (blockItem.type()) {
        case BlockItem::Type::BlockContainerStart:
            handleBlockContainerStart(downcast<RenderBlockFlow>(box));
            break;
        case BlockItem::Type::BlockContainerEnd:
            handleBlockContainerEnd(downcast<RenderBlockFlow>(box), result);
            break;
        }
    }
}

void BlockFormattingContext::handleBlockContainerStart(const RenderBlockFlow& box)
{
    // Appending may move the chain, so the parent is borrowed only while the box is set up.
    m_containingBlockChain.append([&] {
        Borrow containingBlockChain = m_containingBlockChain;
        auto& parent = containingBlockChain->last();
        ASSERT(box.parent() == parent.boxState.box.ptr());
        CheckedRef parentStyle = parent.boxState.box->style();
        auto boxState = computeBoxState(box, parent.constraintsForContent, parentStyle);
        auto constraintsForContent = computeConstraintsForContent(boxState, parent.constraintsForContent);
        m_marginCollapse.startBlockContainer(boxState, parent.boxState);
        if (boxState.geometry.borderAndPaddingBefore())
            resolveBorderBoxBlockStarts(boxState, constraintsForContent);
        return ContainingBlock { .boxState = WTF::move(boxState), .constraintsForContent = WTF::move(constraintsForContent) };
    }());
}

BoxState BlockFormattingContext::computeBoxState(const RenderBlockFlow& box, const ConstraintsForBlockContent& constraints, const Style::ComputedStyle& parentStyle) const
{
    auto horizontalConstraints = constraints.horizontal();
    auto geometry = computeBorderAndPadding(box, horizontalConstraints.logicalWidth);
    computeInlineSizeAndMargins(box, constraints, parentStyle, geometry);
    geometry.setLeft(horizontalConstraints.logicalLeft + geometry.marginStart() + BlockFormattingUtils::justifySelfOffset(box, geometry, horizontalConstraints.logicalWidth, parentStyle));
    return {
        .box = box,
        .geometry = geometry,
        .borderBoxBlockStart = { },
        .collapsedMargins = { }
    };
}

ConstraintsForBlockContent BlockFormattingContext::computeConstraintsForContent(const BoxState& boxState, const ConstraintsForBlockContent& constraints) const
{
    auto& geometry = boxState.geometry;
    CheckedRef box = boxState.box;
    auto writingMode = root().writingMode();
    auto contentBoxBlockSize = BlockFormattingUtils::definiteContentBoxBlockSize(box, geometry, constraints, writingMode);
    auto contentBoxBlockSizeForPercentages = contentBoxBlockSize;
    // Quirks mode: "If element has a computed value of the height property that is not auto, then return element." (Quirks Mode Standard §3.5), so the percentage block sizes of its children look past an auto block size, also one that a preferred aspect ratio gives.
    if (box->documentState().inQuirksMode() && box->style().logicalHeight(writingMode).isAuto())
        contentBoxBlockSizeForPercentages = BlockQuirks::contentBoxBlockSizeForPercentages(box, geometry, constraints, writingMode);
    // The body that fills the root element has a definite block size, the one its children's percentages resolve against.
    if (box->stretchesToViewport())
        contentBoxBlockSize = contentBoxBlockSizeForPercentages;
    auto fillAvailableBlockSize = BlockFormattingUtils::fillAvailableBlockSizeForContent(box, geometry, contentBoxBlockSize, constraints, writingMode);
    auto stretchFitZeroMargins = ConstraintsForBlockContent::StretchFitZeroMargins { .blockStart = !geometry.borderAndPaddingBefore(), .blockEnd = !geometry.borderAndPaddingAfter() };
    return { { { geometry.borderAndPaddingStart(), geometry.contentBoxWidth() }, geometry.borderAndPaddingBefore() }, contentBoxBlockSize, contentBoxBlockSizeForPercentages, fillAvailableBlockSize, stretchFitZeroMargins };
}

void BlockFormattingContext::handleBlockContainerEnd(const RenderBlockFlow& box, BlockLayoutResult& result)
{
    auto [boxState, constraintsForContent] = m_containingBlockChain.takeLast();
    ASSERT_UNUSED(box, boxState.box.ptr() == &box);
    Borrow containingBlockChain = m_containingBlockChain;
    auto& parent = containingBlockChain->last();
    ASSERT(boxState.box->parent() == parent.boxState.box.ptr());
    m_marginCollapse.endBlockContainer(boxState, parent.boxState);
    // Nothing in its content separated its block-start margin from its block-end margin. Unless its own block size, block-end border or padding
    // does, the margins collapse through it.
    auto marginsSeparatedAtBlockEnd = !boxState.borderBoxBlockStart && !BlockMarginCollapse::marginsCollapseThrough(boxState, parent.constraintsForContent, root().writingMode()) ? MarginsSeparatedAtBlockEnd::Yes : MarginsSeparatedAtBlockEnd::No;
    if (marginsSeparatedAtBlockEnd == MarginsSeparatedAtBlockEnd::Yes)
        resolveBorderBoxBlockStarts(boxState, constraintsForContent);
    placeInContainingBlock(WTF::move(boxState), constraintsForContent, marginsSeparatedAtBlockEnd, result);
}

void BlockFormattingContext::placeInContainingBlock(BoxState&& boxState, const ConstraintsForBlockContent& constraintsForContent, MarginsSeparatedAtBlockEnd marginsSeparatedAtBlockEnd, BlockLayoutResult& result)
{
    CheckedRef box = boxState.box;
    Borrow containingBlockChain = m_containingBlockChain;
    auto& parent = containingBlockChain->last();
    ASSERT(parent.boxState.borderBoxBlockStart || !boxState.borderBoxBlockStart);
    auto& geometry = boxState.geometry;
    auto& collapsedBlockStartMargins = boxState.collapsedMargins.collapsedBlockStartMargins();

    if (!boxState.borderBoxBlockStart) {
        computeBlockSize(box, { }, parent.constraintsForContent, geometry);
        ASSERT(!geometry.borderBoxHeight());
        // "If the element's margins are collapsed with its parent's top margin, the top border edge of the box is defined to be the same as
        // the parent's. Otherwise, [...] The position of the element's top border edge is the same as it would have been if the element had
        // a non-zero bottom border." (CSS 2.2 §8.3.1)
        if (parent.boxState.borderBoxBlockStart)
            geometry.setTop(m_marginCollapse.collapsedMarginEndForCollapsedThroughBox() - *parent.boxState.borderBoxBlockStart);
        else
            geometry.setTop({ });
        m_marginCollapse.addCollapsedThroughBlockEndMargin(boxState, parent.boxState);
        auto collapsedBlockEndMargins = AdjoiningMargins { };
        collapsedBlockEndMargins.add(geometry.marginAfter());
        result.boxes.append({
            .renderer = box,
            .geometry = WTF::move(geometry),
            .maxContentBlockSize = { },
            .collapsedBlockStartMargins = collapsedBlockStartMargins,
            .collapsedBlockEndMargins = collapsedBlockEndMargins,
            .collapsedBlockStartMarginsAreQuirky = boxState.collapsedMargins.collapsedBlockStartMarginsAreQuirky(),
            .collapsedBlockEndMarginsAreQuirky = boxState.collapsedMargins.blockEndMarginIsQuirky()
        });
        return;
    }

    CheckedRef style = box->style();
    auto writingMode = root().writingMode();
    // "For the purpose of margin collapsing, if the block axis is the ratio-dependent axis, it is not considered to have a computed block-size of auto." (css-sizing-4 §4.2.1)
    // Without children, or with children whose margins all collapsed into its block-start margin, the block-end margin has none to collapse with and keeps its own quirk.
    auto blockEndMarginCollapsesWithChildren = box->firstChild() && marginsSeparatedAtBlockEnd == MarginsSeparatedAtBlockEnd::No && !geometry.borderAndPaddingAfter() && BlockFormattingUtils::blockSizeBehavesAsAuto(style->logicalHeight(writingMode), parent.constraintsForContent)
        && !BlockFormattingUtils::isBlockAxisRatioDependent(box, parent.constraintsForContent, writingMode);
    // "the bottom edge of the bottom (possibly collapsed) margin of its last in-flow child, if the child's bottom margin does not collapse
    // with the element's bottom margin", "the bottom border edge of the last in-flow child whose top margin doesn't collapse with the
    // element's bottom margin" (CSS 2.2 §10.6.3). Negative margins may pull that above the content box top.
    auto leavesOutBlockEndMargin = blockEndMarginCollapsesWithChildren || m_marginCollapse.leavesOutLastChildBlockEndMargin(box);
    auto contentBoxBlockEnd = leavesOutBlockEndMargin ? m_marginCollapse.adjoiningMarginsStart() : m_marginCollapse.collapsedMarginEnd();
    auto maxContentBlockSize = std::max(0_lu, contentBoxBlockEnd - boxState.contentBoxBlockStart(constraintsForContent));
    if (auto emptyContentBlockSize = BlockFormattingUtils::emptyContentBlockSize(box))
        maxContentBlockSize = *emptyContentBlockSize;
    // With size containment, "The intrinsic sizes of the size containment box are determined as if the element had no content" (css-contain-2 §3.1), so it is sized from its explicit intrinsic inner block size (css-sizing-4 §5.2), while its content still gives its scrollable overflow.
    auto contentBlockSizeForSizing = box->shouldApplySizeContainment() ? box->explicitIntrinsicInnerLogicalHeight().value_or(0_lu) : maxContentBlockSize;
    computeBlockSize(box, contentBlockSizeForSizing, parent.constraintsForContent, geometry);
    // "The bottom margin of an in-flow block box with a 'height' of 'auto' and a 'min-height' of zero collapses with its last in-flow block-level child's bottom margin" (CSS 2.2 §8.3.1). Any min-height or max-height that changes the block size separates them as well.
    auto minimumOrMaximumBlockSizeSeparatesMargins = geometry.borderBoxHeight() != BlockFormattingUtils::borderBoxBlockSize(box, geometry, contentBlockSizeForSizing, parent.constraintsForContent, writingMode, BlockFormattingUtils::ApplyMinimumAndMaximumBlockSizes::No);
    // Quirks mode: unlike min-height, filling the parent does not separate them. The body fills it within its min and max block sizes.
    if (box->stretchesToViewport()) {
        auto filledContentBoxBlockSize = BlockQuirks::bodyFillingContentBoxBlockSize(geometry, collapsedBlockStartMargins, blockEndMarginCollapsesWithChildren ? m_marginCollapse.adjoiningMargins() : AdjoiningMargins { }, parent.constraintsForContent);
        geometry.setContentBoxHeight(BlockFormattingUtils::borderBoxBlockSize(box, geometry, filledContentBoxBlockSize, parent.constraintsForContent, writingMode) - geometry.verticalBorderAndPadding());
    }
    auto blockEndMarginsAreQuirky = m_marginCollapse.addBlockEndMargin(boxState, blockEndMarginCollapsesWithChildren && !minimumOrMaximumBlockSizeSeparatesMargins);
    geometry.setTop(*boxState.borderBoxBlockStart - *parent.boxState.borderBoxBlockStart);
    result.boxes.append({
        .renderer = box,
        .geometry = WTF::move(geometry),
        .maxContentBlockSize = maxContentBlockSize,
        .collapsedBlockStartMargins = collapsedBlockStartMargins,
        .collapsedBlockEndMargins = m_marginCollapse.adjoiningMargins(),
        .collapsedBlockStartMarginsAreQuirky = boxState.collapsedMargins.collapsedBlockStartMarginsAreQuirky(),
        .collapsedBlockEndMarginsAreQuirky = blockEndMarginsAreQuirky
    });
}

// "no line boxes, no clearance, no padding and no border separate them" (CSS 2.2 §8.3.1): the box separates the adjoining margins from the ones that follow, so they collapse into one margin. It ends at the top border edge of the box and of the boxes still waiting for theirs, whose margins were part of it. The margins that follow start at its content box top.
void BlockFormattingContext::resolveBorderBoxBlockStarts(BoxState& boxState, const ConstraintsForBlockContent& constraintsForContent)
{
    ASSERT(!boxState.borderBoxBlockStart);
    auto borderBoxBlockStart = m_marginCollapse.separateMargins(boxState);
    boxState.borderBoxBlockStart = borderBoxBlockStart;
    Borrow containingBlockChain = m_containingBlockChain;
    for (auto index = containingBlockChain->size(); index--;) {
        auto& ancestorBoxState = containingBlockChain[index].boxState;
        if (ancestorBoxState.borderBoxBlockStart)
            break;
        ancestorBoxState.borderBoxBlockStart = borderBoxBlockStart;
    }
    m_marginCollapse.resetAdjoiningMargins(boxState.contentBoxBlockStart(constraintsForContent));
}

BoxGeometry BlockFormattingContext::computeBorderAndPadding(const RenderBox& box, LayoutUnit containingBlockInlineSize) const
{
    auto writingMode = box.writingMode();
    auto geometry = BoxGeometry { };
    auto usedStyle = UsedStyle { box };
    auto borderWidths = usedStyle.borderWidths();
    geometry.setBorder({
        { borderWidths.start(writingMode), borderWidths.end(writingMode) },
        { borderWidths.before(writingMode), borderWidths.after(writingMode) }
    });
    // Percentages refer to the inline size of the containing block, on every side (CSS 2.2 §8.4).
    geometry.setPadding({
        { usedStyle.paddingStart(containingBlockInlineSize), usedStyle.paddingEnd(containingBlockInlineSize) },
        { usedStyle.paddingBefore(containingBlockInlineSize), usedStyle.paddingAfter(containingBlockInlineSize) }
    });
    return geometry;
}

void BlockFormattingContext::computeInlineSizeAndMargins(const RenderBox& box, const ConstraintsForBlockContent& constraints, const Style::ComputedStyle& parentStyle, BoxGeometry& geometry) const
{
    auto writingMode = root().writingMode();
    auto containingBlockInlineSize = constraints.horizontal().logicalWidth;
    auto usedStyle = UsedStyle { box };
    // Percentages "refer to width of containing block" (CSS 2.2 §8.3). "If 'margin-top', or 'margin-bottom' are auto, their used value is 0."
    // (CSS 2.2 §10.6.3)
    geometry.setVerticalMargin({ usedStyle.marginBefore(writingMode, containingBlockInlineSize).valueOrZero(), usedStyle.marginAfter(writingMode, containingBlockInlineSize).valueOrZero() });
    auto intrinsicInlineSizes = std::optional<IntrinsicWidthConstraints> { };
    auto hasAspectRatioAutomaticMinimumInlineSize = BlockFormattingUtils::isInlineAxisRatioDependent(box, constraints, writingMode) && box.style().logicalMinWidth(writingMode).isAuto();
    if (BlockFormattingUtils::inlineSizeUsesIntrinsicSizing(box, parentStyle) || hasAspectRatioAutomaticMinimumInlineSize)
        intrinsicInlineSizes = computeIntrinsicInlineSizes(downcast<RenderBlockFlow>(box));
    auto [borderBoxInlineSize, marginStart, marginEnd] = BlockFormattingUtils::inlineSizeAndMargins(box, geometry, constraints, parentStyle, intrinsicInlineSizes);
    geometry.setContentBoxWidth(borderBoxInlineSize - geometry.horizontalBorderAndPadding());
    // Unlike border and padding, the inline-start and inline-end margins follow the direction of the containing block.
    geometry.setHorizontalMargin({ marginStart, marginEnd });
}

// With inline-size containment, "the inline-axis intrinsic sizes of the principal box are determined as if the element had no content" (css-contain-2 §3.2), but for the explicit intrinsic inner size contain-intrinsic-inline-size gives (css-sizing-4 §5.2).
static std::optional<IntrinsicWidthConstraints> explicitIntrinsicInnerInlineSizes(const RenderBox& box)
{
    if (!box.shouldApplySizeOrInlineSizeContainment())
        return { };
    auto inlineSize = box.explicitIntrinsicInnerLogicalWidth().value_or(0_lu);
    return IntrinsicWidthConstraints { inlineSize, inlineSize };
}

// The min-content and max-content inline sizes of a block container (css-sizing-3 §5.1): the largest of the outer min-content and max-content contributions of its children (§5.2), from the block items of its content.
IntrinsicWidthConstraints BlockFormattingContext::computeIntrinsicInlineSizes(const RenderBlockFlow& box) const
{
    if (auto sizes = explicitIntrinsicInnerInlineSizes(box))
        return *sizes;
    auto writingMode = root().writingMode();
    // The intrinsic inline sizes of the block containers whose end the walk has not reached yet.
    auto intrinsicInlineSizes = Vector<IntrinsicWidthConstraints> { { } };
    auto blockItems = BlockItemsBuilder { box }.build();
    for (auto& blockItem : borrow(blockItems)) {
        CheckedRef descendant = blockItem.box();
        switch (blockItem.type()) {
        case BlockItem::Type::BlockContainerStart:
            intrinsicInlineSizes.constructAndAppend();
            break;
        case BlockItem::Type::BlockContainerEnd: {
            auto descendantIntrinsicInlineSizes = intrinsicInlineSizes.takeLast();
            if (auto sizes = explicitIntrinsicInnerInlineSizes(descendant))
                descendantIntrinsicInlineSizes = *sizes;
            // Its percentage padding is cyclic, resolved against zero (css-sizing-3 §5.2.1).
            auto contributions = BlockFormattingUtils::intrinsicInlineSizeContributions(descendant, descendantIntrinsicInlineSizes, computeBorderAndPadding(descendant, 0_lu), writingMode);
            auto containingBlockIntrinsicInlineSizes = intrinsicInlineSizes.takeLast();
            intrinsicInlineSizes.append({ std::max(containingBlockIntrinsicInlineSizes.minimum, contributions.minimum), std::max(containingBlockIntrinsicInlineSizes.maximum, contributions.maximum) });
            break;
        }
        }
    }
    ASSERT(intrinsicInlineSizes.size() == 1);
    return intrinsicInlineSizes.takeLast();
}

void BlockFormattingContext::computeBlockSize(const RenderBox& box, LayoutUnit maxContentBlockSize, const ConstraintsForBlockContent& constraints, BoxGeometry& geometry) const
{
    auto blockSize = BlockFormattingUtils::borderBoxBlockSize(box, geometry, maxContentBlockSize, constraints, root().writingMode());
    geometry.setContentBoxHeight(blockSize - geometry.verticalBorderAndPadding());
}

}
}
