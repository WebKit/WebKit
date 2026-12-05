/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationUtils.h"

#include "BlockFormattingContext.h"
#include "LayoutBox.h"
#include "LayoutBoxGeometry.h"
#include "LayoutIntegrationFormattingContextLayout.h"
#include "LayoutState.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderObject.h"
#include "RenderObjectInlines.h"

namespace WebCore::Layout {

const Style::ComputedStyle& IntegrationUtils::firstNonAnonymousAncestorStyle(const Box& box)
{
    CheckedPtr renderer = box.rendererForIntegration();
    if (auto* ancestor = renderer ? renderer->firstNonAnonymousAncestor() : nullptr)
        return ancestor->style();
    return box.style();
}

// https://drafts.csswg.org/css-grid-2/#item-margins
// Percent/Calc padding and sizing resolves against the gridAreaInlineSize, not the block size of the grid container.
static LayoutUnit inlineWidthForGridItemWithGridArea(const LayoutState& layoutState, const ElementBox& box, LayoutIntegration::LogicalWidthType logicalWidthType, std::optional<LayoutUnit> gridAreaInlineSize)
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    // RenderGrid sets the grid item renderer's grid area content logical width during
    // item placement which is present until we have resolved the actual grid area
    // inline size.
    renderer->setOverridingContainingBlockContentLogicalWidth(gridAreaInlineSize.value_or(0_lu));
    renderer->invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);

    auto width = layoutState.logicalWidthWithFormattingContextForBox(box, logicalWidthType);

    renderer->clearOverridingContainingBlockContentSize();
    renderer->invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);

    return width;
}

IntegrationUtils::IntegrationUtils(LayoutState& globalLayoutState)
    : m_globalLayoutState(globalLayoutState)
{
}

IntegrationUtils::IntegrationUtils(LayoutState& globalLayoutState, BlockFormattingContext& blockFormattingContext, BlockLayoutResult& blockLayoutResult)
    : m_globalLayoutState(globalLayoutState)
    , m_blockFormattingContext(&blockFormattingContext)
    , m_blockLayoutResult(&blockLayoutResult)
{
}

void IntegrationUtils::layoutWithFormattingContextForBox(const ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight) const
{
    // So does an inline-block it lays out, also at the inline size the inline formatting context gives a ruby annotation box.
    if (m_blockFormattingContext && box.isInlineLevelBox() && !box.isFloatingPositioned() && !overridingBorderBoxLogicalHeight) {
        if (auto geometry = m_blockFormattingContext->layoutInlineBlock(downcast<RenderBox>(*box.rendererForIntegration()), overridingBorderBoxLogicalWidth)) {
            m_globalLayoutState->ensureGeometryForBox(box) = *geometry;
            return;
        }
    }
    // A float whose content the block formatting context lays out once the float is placed (layoutFloatContent) gets its geometry from it.
    if (m_blockFormattingContext && box.isFloatingPositioned()) {
        if (auto geometry = m_blockFormattingContext->geometryForFloatInInlineContent(downcast<RenderBox>(*box.rendererForIntegration()))) {
            m_globalLayoutState->ensureGeometryForBox(box) = *geometry;
            return;
        }
    }
    m_globalLayoutState->layoutWithFormattingContextForBox(box, overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight);
}

std::optional<bool> IntegrationUtils::layoutFloatContent(const ElementBox& floatBox, BoxGeometry& geometry) const
{
    ASSERT(floatBox.isFloatingPositioned());
    if (!m_blockFormattingContext)
        return { };
    return m_blockFormattingContext->layoutContentOfFloatInInlineContent(downcast<RenderBox>(*floatBox.rendererForIntegration()), geometry);
}

std::pair<LayoutUnit, LayoutUnit> IntegrationUtils::borderAndPaddingForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    // The inline grid area is indefinite while sizing columns, so the item's cyclic percentage padding resolves against zero.
    renderer->setOverridingContainingBlockContentLogicalWidth(gridAreaInlineSize.value_or(0_lu));
    auto inlineBorderAndPadding = renderer->borderAndPaddingLogicalWidth();
    auto blockBorderAndPadding = renderer->borderAndPaddingLogicalHeight();
    renderer->clearOverridingContainingBlockContentSize();

    return { inlineBorderAndPadding, blockBorderAndPadding };
}

void IntegrationUtils::layoutGridItem(const ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, LayoutUnit gridAreaInlineSize, std::optional<LayoutUnit> gridAreaBlockSize) const
{
    ASSERT(box.isGridItem());
    LayoutIntegration::layoutGridItemWithFormattingContext(box, overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight, gridAreaInlineSize, gridAreaBlockSize, const_cast<LayoutState&>(m_globalLayoutState.get()));
}

std::optional<LayoutUnit> IntegrationUtils::firstLineBaselineForGridItem(const ElementBox& box) const
{
    ASSERT(box.isGridItem());
    return protect(downcast<RenderBox>(*box.rendererForIntegration()))->firstLineBaseline();
}

std::optional<LayoutUnit> IntegrationUtils::lastLineBaselineForGridItem(const ElementBox& box) const
{
    ASSERT(box.isGridItem());
    return protect(downcast<RenderBox>(*box.rendererForIntegration()))->lastLineBaseline();
}

LayoutUnit IntegrationUtils::maxContentWidth(const ElementBox& box) const
{
    ASSERT(box.isFlexItem());
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MaxContent);
}

LayoutUnit IntegrationUtils::minContentWidth(const ElementBox& box) const
{
    ASSERT(box.isFlexItem());
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MinContent);
}

// Max width for grid items is resolved against the gridAreaInlineSize, not the block size of the grid container.
LayoutUnit IntegrationUtils::maxContentBorderBoxWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    auto contentBoxWidth = inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MaxContent, gridAreaInlineSize);
    return contentBoxWidth + borderAndPaddingForGridItem(box, gridAreaInlineSize).first;
}

// Min width for grid items is resolved against the gridAreaInlineSize, not the block size of the grid container.
LayoutUnit IntegrationUtils::minContentBorderBoxWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    auto contentBoxWidth = inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MinContent, gridAreaInlineSize);
    return contentBoxWidth + borderAndPaddingForGridItem(box, gridAreaInlineSize).first;
}

LayoutUnit IntegrationUtils::minContentHeight(const ElementBox& box) const
{
    ASSERT(box.isFlexItem());
    return m_globalLayoutState->logicalHeightWithFormattingContextForBox(box, LayoutIntegration::LogicalHeightType::MinContent);
}

static LayoutUnit blockSizeForGridItem(const LayoutState& layoutState, const ElementBox& box, LayoutUnit gridAreaInlineSize, LayoutIntegration::LogicalHeightType logicalHeightType)
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    switch (logicalHeightType) {
    case LayoutIntegration::LogicalHeightType::MinContent:
    case LayoutIntegration::LogicalHeightType::MaxContent:
    case LayoutIntegration::LogicalHeightType::MinContentContribution:
    case LayoutIntegration::LogicalHeightType::MaxContentContribution: {
        renderer->setNeedsLayout(MarkingBehavior::OnlyThis);

        LayoutIntegration::layoutGridItemWithFormattingContext(box, { }, { }, gridAreaInlineSize, { }, const_cast<LayoutState&>(layoutState));

        return layoutState.geometryForBox(box).borderBoxHeight();
    }
    }

    ASSERT_NOT_REACHED();
    return { };
}

LayoutUnit IntegrationUtils::minContentHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MinContent);
}

LayoutUnit IntegrationUtils::maxContentHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MaxContent);
}

LayoutUnit IntegrationUtils::minContentContributionHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MinContentContribution);
}

LayoutUnit IntegrationUtils::maxContentContributionHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MaxContentContribution);
}

LayoutUnit IntegrationUtils::minContentLogicalWidthContribution(const ElementBox& box) const
{
    // The block formatting context's, for a replaced element or an orthogonal block container in the inline content it measures.
    if (auto contributions = protect(box.rendererForIntegration())->view().frameView().layoutContext().intrinsicInlineSizeContributions(downcast<RenderBox>(*box.rendererForIntegration())))
        return contributions->first;
    if (box.isGridItem())
        return inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MinContentContribution, { });
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MinContentContribution);
}

LayoutUnit IntegrationUtils::maxContentLogicalWidthContribution(const ElementBox& box) const
{
    if (auto contributions = protect(box.rendererForIntegration())->view().frameView().layoutContext().intrinsicInlineSizeContributions(downcast<RenderBox>(*box.rendererForIntegration())))
        return contributions->second;
    if (box.isGridItem())
        return inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MaxContentContribution, { });
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MaxContentContribution);
}

BlockContentBreak IntegrationUtils::layoutWithFormattingContextForBlockInInline(const ElementBox& block, LayoutPoint blockLineLogicalTopLeft, InlineLayoutState& inlineLayoutState) const
{
    ASSERT(block.isBlockLevelBox());
    // Inline content with block-level boxes in it is in a block formatting context, which lays them out.
    RELEASE_ASSERT(m_blockFormattingContext);
    return LayoutIntegration::layoutWithBlockFormattingContextForBlockInInline(*m_blockFormattingContext, *m_blockLayoutResult, block, blockLineLogicalTopLeft, inlineLayoutState, m_globalLayoutState);
}

std::pair<LayoutRect, LayoutRect> IntegrationUtils::toMarginAndBorderBoxVisualRect(const BoxGeometry& logicalGeometry, const LayoutSize& containerSize, WritingMode writingMode)
{
    auto marginBoxLogicalRect = BoxGeometry::marginBoxRect(logicalGeometry);
    auto containerLogicalWidth = writingMode.isHorizontal() ? containerSize.width() : containerSize.height();
    auto marginBoxLogicalX = writingMode.isInlineFlipped() ? containerLogicalWidth - marginBoxLogicalRect.right() : marginBoxLogicalRect.left();
    auto marginBoxVisualRect = writingMode.isHorizontal()
        ? LayoutRect { marginBoxLogicalX, marginBoxLogicalRect.top(), marginBoxLogicalRect.width(), marginBoxLogicalRect.height() }
        : LayoutRect { marginBoxLogicalRect.top(), marginBoxLogicalX, marginBoxLogicalRect.height(), marginBoxLogicalRect.width() };

    auto marginLeft = LayoutUnit { };
    auto marginTop = LayoutUnit { };
    auto marginWidth = LayoutUnit { };
    auto marginHeight = LayoutUnit { };

    // The visual rect is block-start relative, like a float's block-axis margins (see BoxGeometryUpdater::updateLayoutBoxDimensions()).
    if (writingMode.isHorizontal()) {
        marginLeft = writingMode.isInlineLeftToRight() ? logicalGeometry.marginStart() : logicalGeometry.marginEnd();
        marginTop = logicalGeometry.marginBefore();
        marginWidth = logicalGeometry.marginStart() + logicalGeometry.marginEnd();
        marginHeight = logicalGeometry.marginBefore() + logicalGeometry.marginAfter();
    } else {
        marginLeft = logicalGeometry.marginBefore();
        marginTop = writingMode.isInlineTopToBottom() ? logicalGeometry.marginStart() : logicalGeometry.marginEnd();
        marginWidth = logicalGeometry.marginBefore() + logicalGeometry.marginAfter();
        marginHeight = logicalGeometry.marginStart() + logicalGeometry.marginEnd();
    }

    auto borderBoxVisualRect = marginBoxVisualRect;
    borderBoxVisualRect.expand(-marginWidth, -marginHeight);
    borderBoxVisualRect.move(marginLeft, marginTop);

    return { marginBoxVisualRect, borderBoxVisualRect };
}

}
