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

#include "GridTypeAliases.h"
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

// Whether the item's content logical widths can differ between the grid areas they are queried
// against, so that they cannot be reused across queries within a pass.
static bool contentLogicalWidthsDependOnGridArea(const RenderBox& renderer, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight)
{
    CheckedRef style = renderer.style();
    // Percentage inline padding resolves against the grid area.
    if (style->paddingStart().isPercentOrCalculated() || style->paddingEnd().isPercentOrCalculated())
        return true;
    bool blockSizeCanVary = renderer.hasRelativeLogicalHeight() || renderer.hasStretchedLogicalHeight();
    // An item with an aspect ratio transfers its inline size from its block size.
    if (style->aspectRatio().hasRatio() && blockSizeCanVary)
        return true;
    // A column-flow grid with auto-repeat rows takes its number of columns from its block size.
    if (renderer.isRenderGrid() && style->gridAutoFlow().isColumn() && !style->gridTemplateRows().autoRepeatSizes.isEmpty() && blockSizeCanVary)
        return true;
    // A multi-line column flex container takes its number of lines from its block size.
    if (renderer.isRenderFlexibleBox() && style->isColumnFlexDirection() && style->flexWrap().isMultiline() && blockSizeCanVary)
        return true;
    // The stretched block size is passed in when the item transfers its inline size from it.
    return !!overridingBorderBoxLogicalHeight;
}

// https://drafts.csswg.org/css-grid-2/#item-margins
// Percent/Calc padding and sizing resolves against the gridAreaInlineSize, not the block size of the grid container.
static LayoutUnit inlineWidthForGridItemWithGridArea(const LayoutState& layoutState, const ElementBox& box, LayoutIntegration::LogicalWidthType logicalWidthType, std::optional<LayoutUnit> gridAreaInlineSize,
    std::optional<LayoutUnit> definiteGridAreaBlockSize = { }, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight = { }, std::optional<GridItemContentLogicalWidths>* contentLogicalWidthsCache = nullptr)
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    auto widthsDependOnGridArea = contentLogicalWidthsDependOnGridArea(renderer, overridingBorderBoxLogicalHeight);

    // RenderGrid sets the grid item renderer's grid area content logical width during
    // item placement which is present until we have resolved the actual grid area
    // inline size.
    renderer->setGridAreaContentLogicalWidth(gridAreaInlineSize.value_or(0_lu));
    if (definiteGridAreaBlockSize)
        renderer->setGridAreaContentLogicalHeight(*definiteGridAreaBlockSize);
    if (overridingBorderBoxLogicalHeight)
        renderer->setOverridingBorderBoxLogicalHeight(*overridingBorderBoxLogicalHeight);
    if (widthsDependOnGridArea)
        renderer->invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);

    auto width = [&] {
        // The min-content and max-content sizes share one computeIntrinsicLogicalWidths(), so they
        // are computed together and reused for the rest of the pass when they cannot depend on the
        // grid area.
        auto canReuseContentLogicalWidths = contentLogicalWidthsCache && !widthsDependOnGridArea
            && (logicalWidthType == LayoutIntegration::LogicalWidthType::MinContent || logicalWidthType == LayoutIntegration::LogicalWidthType::MaxContent);
        if (!canReuseContentLogicalWidths)
            return layoutState.logicalWidthWithFormattingContextForBox(box, logicalWidthType);
        if (!*contentLogicalWidthsCache)
            *contentLogicalWidthsCache = LayoutIntegration::formattingContextRootContentLogicalWidths(box);
        return logicalWidthType == LayoutIntegration::LogicalWidthType::MaxContent ? (*contentLogicalWidthsCache)->maxContentWidth : (*contentLogicalWidthsCache)->minContentWidth;
    }();

    if (overridingBorderBoxLogicalHeight)
        renderer->clearOverridingBorderBoxLogicalHeight();
    renderer->clearGridAreaContentSize();
    if (widthsDependOnGridArea)
        renderer->invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);

    return width;
}

IntegrationUtils::IntegrationUtils(const LayoutState& globalLayoutState)
    : m_globalLayoutState(globalLayoutState)
{
}

void IntegrationUtils::layoutWithFormattingContextForBox(const ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight) const
{
    m_globalLayoutState->layoutWithFormattingContextForBox(box, overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight);
}

std::pair<LayoutUnit, LayoutUnit> IntegrationUtils::borderAndPaddingForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize) const
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    // The inline grid area is indefinite while sizing columns, so the item's cyclic percentage padding resolves against zero.
    renderer->setGridAreaContentLogicalWidth(gridAreaInlineSize.value_or(0_lu));
    auto inlineBorderAndPadding = renderer->borderAndPaddingLogicalWidth();
    auto blockBorderAndPadding = renderer->borderAndPaddingLogicalHeight();
    renderer->clearGridAreaContentSize();

    return { inlineBorderAndPadding, blockBorderAndPadding };
}

void IntegrationUtils::layoutGridItem(const ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, LayoutUnit gridAreaInlineSize, std::optional<LayoutUnit> gridAreaBlockSize, const std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    LayoutIntegration::layoutGridItemWithFormattingContext(box, overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight, gridAreaInlineSize, gridAreaBlockSize, measurement, const_cast<LayoutState&>(m_globalLayoutState.get()));
}

enum class RecordBaselines : bool { No, Yes };

static LayoutUnit measureGridItemAtGridAreaInlineSize(const LayoutState& layoutState, const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement, RecordBaselines recordBaselines)
{
    ASSERT(box.isGridItem());
    if (measurement && measurement->gridAreaInlineSize == gridAreaInlineSize && (recordBaselines == RecordBaselines::No || measurement->baselines))
        return measurement->borderBoxHeight;

    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());
    renderer->setNeedsLayout(MarkingBehavior::OnlyThis);

    LayoutIntegration::layoutGridItemWithFormattingContext(box, { }, { }, gridAreaInlineSize, { }, { }, const_cast<LayoutState&>(layoutState));

    auto& geometry = layoutState.geometryForBox(box);
    auto borderBoxWidth = geometry.borderBoxWidth();
    auto borderBoxHeight = geometry.borderBoxHeight();
    std::optional<MeasuredGridItemBaselines> baselines;
    if (recordBaselines == RecordBaselines::Yes)
        baselines = MeasuredGridItemBaselines { renderer->firstLineBaseline(), renderer->lastLineBaseline() };
    measurement = GridItemMeasurement { gridAreaInlineSize, borderBoxWidth, borderBoxHeight, baselines };
    return borderBoxHeight;
}

LayoutUnit IntegrationUtils::layoutGridItemAtGridAreaInlineSize(const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    return measureGridItemAtGridAreaInlineSize(m_globalLayoutState, box, gridAreaInlineSize, measurement, RecordBaselines::Yes);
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
LayoutUnit IntegrationUtils::maxContentBorderBoxWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache) const
{
    ASSERT(box.isGridItem());
    auto contentBoxWidth = inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MaxContent, gridAreaInlineSize, { }, { }, &contentLogicalWidthsCache);
    return contentBoxWidth + borderAndPaddingForGridItem(box, gridAreaInlineSize).first;
}

// Min width for grid items is resolved against the gridAreaInlineSize, not the block size of the grid container.
LayoutUnit IntegrationUtils::minContentBorderBoxWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> gridAreaInlineSize, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache) const
{
    ASSERT(box.isGridItem());
    auto contentBoxWidth = inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MinContent, gridAreaInlineSize, { }, overridingBorderBoxLogicalHeight, &contentLogicalWidthsCache);
    return contentBoxWidth + borderAndPaddingForGridItem(box, gridAreaInlineSize).first;
}

LayoutUnit IntegrationUtils::minContentHeight(const ElementBox& box) const
{
    ASSERT(box.isFlexItem());
    return m_globalLayoutState->logicalHeightWithFormattingContextForBox(box, LayoutIntegration::LogicalHeightType::MinContent);
}

static LayoutUnit blockSizeForGridItem(const LayoutState& layoutState, const ElementBox& box, LayoutUnit gridAreaInlineSize, LayoutIntegration::LogicalHeightType logicalHeightType, std::optional<GridItemMeasurement>& measurement)
{
    ASSERT(box.isGridItem());

    switch (logicalHeightType) {
    case LayoutIntegration::LogicalHeightType::MinContent:
    case LayoutIntegration::LogicalHeightType::MaxContent:
    case LayoutIntegration::LogicalHeightType::MinContentContribution:
    case LayoutIntegration::LogicalHeightType::MaxContentContribution:
        return measureGridItemAtGridAreaInlineSize(layoutState, box, gridAreaInlineSize, measurement, RecordBaselines::No);
    }

    ASSERT_NOT_REACHED();
    return { };
}

LayoutUnit IntegrationUtils::minContentHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MinContent, measurement);
}

LayoutUnit IntegrationUtils::maxContentHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MaxContent, measurement);
}

LayoutUnit IntegrationUtils::minContentContributionHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MinContentContribution, measurement);
}

LayoutUnit IntegrationUtils::maxContentContributionHeightForGridItem(const ElementBox& box, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement) const
{
    ASSERT(box.isGridItem());
    return blockSizeForGridItem(m_globalLayoutState, box, gridAreaInlineSize, LayoutIntegration::LogicalHeightType::MaxContentContribution, measurement);
}

// The inline contributions are measured while sizing the columns, so the grid area inline size is not known yet.
LayoutUnit IntegrationUtils::minContentContributionWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> definiteGridAreaBlockSize, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight) const
{
    ASSERT(box.isGridItem());
    return inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MinContentContribution, { }, definiteGridAreaBlockSize, overridingBorderBoxLogicalHeight);
}

LayoutUnit IntegrationUtils::maxContentContributionWidthForGridItem(const ElementBox& box, std::optional<LayoutUnit> definiteGridAreaBlockSize, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight) const
{
    ASSERT(box.isGridItem());
    return inlineWidthForGridItemWithGridArea(m_globalLayoutState, box, LayoutIntegration::LogicalWidthType::MaxContentContribution, { }, definiteGridAreaBlockSize, overridingBorderBoxLogicalHeight);
}

LayoutUnit IntegrationUtils::minContentLogicalWidthContribution(const ElementBox& box) const
{
    ASSERT(!box.isGridItem());
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MinContentContribution);
}

LayoutUnit IntegrationUtils::maxContentLogicalWidthContribution(const ElementBox& box) const
{
    ASSERT(!box.isGridItem());
    return m_globalLayoutState->logicalWidthWithFormattingContextForBox(box, LayoutIntegration::LogicalWidthType::MaxContentContribution);
}

void IntegrationUtils::layoutWithFormattingContextForBlockInInline(const ElementBox& block, LayoutPoint blockLineLogicalTopLeft, const InlineLayoutState& inlineLayoutState) const
{
    ASSERT(block.isBlockLevelBox());
    m_globalLayoutState->layoutWithFormattingContextForBlockInInline(block, blockLineLogicalTopLeft, inlineLayoutState);
}

Layout::BlockLayoutState::MarginState IntegrationUtils::toMarginState(const RenderBlockFlow::MarginInfo& marginInfo)
{
    return { marginInfo.canCollapseWithChildren(), marginInfo.canCollapseMarginBeforeWithChildren(), marginInfo.canCollapseMarginAfterWithChildren(), marginInfo.quirkContainer(), marginInfo.atBeforeSideOfBlock(), marginInfo.atAfterSideOfBlock(), marginInfo.hasMarginBeforeQuirk(), marginInfo.hasMarginAfterQuirk(), marginInfo.determinedMarginBeforeQuirk(), marginInfo.positiveMargin(), marginInfo.negativeMargin(), marginInfo.marginBeforeWithClearance() };
}

RenderBlockFlow::MarginInfo IntegrationUtils::toMarginInfo(const Layout::BlockLayoutState::MarginState& marginState)
{
    return { marginState.canCollapseWithChildren, marginState.canCollapseMarginBeforeWithChildren, marginState.canCollapseMarginAfterWithChildren, marginState.quirkContainer, marginState.atBeforeSideOfBlock, marginState.atAfterSideOfBlock, marginState.hasMarginBeforeQuirk, marginState.hasMarginAfterQuirk, marginState.determinedMarginBeforeQuirk, marginState.positiveMargin, marginState.negativeMargin, marginState.marginBeforeWithClearance };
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
