/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationGridLayout.h"

#include "FormattingContextBoxIterator.h"
#include "GridFormattingContext.h"
#include "GridItemRect.h"
#include "GridLayoutConstraints.h"
#include "LayoutIntegrationBoxGeometryUpdater.h"
#include "LayoutIntegrationBoxTreeUpdater.h"
#include "LocalFrameViewInlines.h"
#include "PositionedLayoutConstraints.h"
#include "RenderGrid.h"
#include "RenderView.h"
#include "StyleKeyword+Logging.h"
#include "TrackPositions.h"
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

namespace LayoutIntegration {

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(LayoutIntegration_GridLayout);

GridLayout::GridLayout(RenderGrid& renderGrid)
    : m_gridBox(&renderGrid.layoutBox())
    , m_layoutState(renderGrid.view().layoutState())
{
}

GridLayout::~GridLayout()
{
    BoxTreeUpdater::tearDown(protect(gridBoxRenderer()));
    gridBox().setIsGridIntegrationRoot(false);
}

void GridLayout::updateFormattingContextGeometries()
{
    gridBox().setIsGridIntegrationRoot(true);

    clearGridItemGridAreas();

    auto boxGeometryUpdater = BoxGeometryUpdater { protect(layoutState()), gridBox() };

    boxGeometryUpdater.setFormattingContextRootGeometry(CheckedRef { gridBoxRenderer() }->containingBlockLogicalWidthForContent());
    boxGeometryUpdater.setFormattingContextContentGeometry(CheckedRef { layoutState() }->geometryForBox(gridBox()).contentBoxWidth(), { });
}

static std::optional<LayoutUnit> minimumSizeConstraint(const Style::MinimumSize& computedMinimumSize, std::optional<LayoutUnit> percentageResolutionSize, BoxSizing boxSizing, LayoutUnit borderAndPadding, const Style::ZoomFactor& gridContainerZoom)
{
    auto minimumSize = computedMinimumSize.switchOnWithCalcSizeAsKeyword(
        // FIXME: This applies box-sizing to a stretch() rather than taking its margins off. inlineAxisMinMaxSizeConstraints
        // resolves one itself, and GridCoverage keeps out-of-flow grids, whose callers don't, away from GFC.
        [&gridContainerZoom](WTF::IsAnyOf<Style::MinimumSize::Dimension, Style::MinimumSize::StretchDimension> auto const& fixedValue) -> std::optional<LayoutUnit> {
            return Style::evaluate<LayoutUnit>(fixedValue, gridContainerZoom);
        },
        [&percentageResolutionSize](WTF::IsAnyOf<Style::MinimumSize::Percentage, Style::MinimumSize::StretchPercentage> auto const& percentageValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(percentageValue, *percentageResolutionSize);
        },
        [&percentageResolutionSize, &gridContainerZoom](WTF::IsAnyOf<Style::MinimumSize::Calc, Style::MinimumSize::StretchCalc> auto const& calcValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(calcValue, *percentageResolutionSize, gridContainerZoom);
        },
        [](const CSS::Keyword::Auto&) -> std::optional<LayoutUnit> {
            return 0_lu;
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MinimumSize::CalcSize& calcSizeValue) -> std::optional<LayoutUnit> {
            if (calcSizeValue.hasPercentage()) {
                if (!percentageResolutionSize)
                    return { };
                return Style::evaluate<LayoutUnit>(calcSizeValue, *percentageResolutionSize, gridContainerZoom);
            }
            return Style::evaluate<LayoutUnit>(calcSizeValue, 0_lu, gridContainerZoom);
        },
        // https://drafts.csswg.org/css-grid-1/#auto-repeat
        // The intrinsic keywords are not definite sizes, so they give no constraint to the number of auto-repeat tracks.
        // RenderBox applies them to the used size once the content size is known. stretch and -webkit-fill-available
        // are resolved by inlineAxisMinMaxSizeConstraints and blockAxisMinMaxSizeConstraints.
        [](const CSS::Keyword::MinContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MaxContent&) -> std::optional<LayoutUnit> { return { }; },
        [](Style::IsFitContentFunction auto const&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::FitContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Intrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MinIntrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Stretch&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> { return { }; }
    );
    return minimumSize.transform([&](LayoutUnit size) {
        if (boxSizing == BoxSizing::BorderBox)
            size -= borderAndPadding;
        return std::max({ }, size);
    });
}

static std::optional<LayoutUnit> maximumSizeConstraint(const Style::MaximumSize& computedMaximumSize, std::optional<LayoutUnit> percentageResolutionSize, BoxSizing boxSizing, LayoutUnit borderAndPadding, const Style::ZoomFactor& gridContainerZoom)
{
    auto maximumSize = computedMaximumSize.switchOnWithCalcSizeAsKeyword(
        // FIXME: This applies box-sizing to a stretch() rather than taking its margins off. inlineAxisMinMaxSizeConstraints
        // resolves one itself, and GridCoverage keeps out-of-flow grids, whose callers don't, away from GFC.
        [&gridContainerZoom](WTF::IsAnyOf<Style::MaximumSize::Dimension, Style::MaximumSize::StretchDimension> auto const& fixedValue) -> std::optional<LayoutUnit> {
            return Style::evaluate<LayoutUnit>(fixedValue, gridContainerZoom);
        },
        [&percentageResolutionSize](WTF::IsAnyOf<Style::MaximumSize::Percentage, Style::MaximumSize::StretchPercentage> auto const& percentageValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(percentageValue, *percentageResolutionSize);
        },
        [&percentageResolutionSize, &gridContainerZoom](WTF::IsAnyOf<Style::MaximumSize::Calc, Style::MaximumSize::StretchCalc> auto const& calcValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(calcValue, *percentageResolutionSize, gridContainerZoom);
        },
        [](const CSS::Keyword::None&) -> std::optional<LayoutUnit> {
            return { };
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MaximumSize::CalcSize& calcSizeValue) -> std::optional<LayoutUnit> {
            if (calcSizeValue.hasPercentage()) {
                if (!percentageResolutionSize)
                    return { };
                return Style::evaluate<LayoutUnit>(calcSizeValue, *percentageResolutionSize, gridContainerZoom);
            }
            return Style::evaluate<LayoutUnit>(calcSizeValue, 0_lu, gridContainerZoom);
        },
        // https://drafts.csswg.org/css-grid-1/#auto-repeat
        // The intrinsic keywords are not definite sizes, so they give no constraint to the number of auto-repeat tracks.
        // RenderBox applies them to the used size once the content size is known. stretch and -webkit-fill-available
        // are resolved by inlineAxisMinMaxSizeConstraints and blockAxisMinMaxSizeConstraints.
        [](const CSS::Keyword::MinContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MaxContent&) -> std::optional<LayoutUnit> { return { }; },
        [](Style::IsFitContentFunction auto const&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::FitContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Intrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MinIntrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Stretch&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> { return { }; }
    );
    return maximumSize.transform([&](LayoutUnit size) {
        if (boxSizing == BoxSizing::BorderBox)
            size -= borderAndPadding;
        return std::max({ }, size);
    });
}

struct MinMaxSizeConstraints {
    std::optional<LayoutUnit> minimum;
    std::optional<LayoutUnit> maximum;
};

// https://drafts.csswg.org/css-sizing-3/#cyclic-percentage-contribution
static bool containingBlockInlineSizeDependsOnContent(const RenderGrid& gridContainerRenderer)
{
    CheckedRef layoutContext = gridContainerRenderer.view().frameView().layoutContext();
    for (CheckedPtr ancestor = gridContainerRenderer.containingBlock(); ancestor; ancestor = ancestor->containingBlock()) {
        // The walk measures physical widths, so it ends at an ancestor with a different writing mode: an
        // orthogonal grid resolves against the containing block's block size (inlineAxisContainingBlockSize),
        // which layout computes from content, so no cycle goes through it.
        if (ancestor->isHorizontalWritingMode() != gridContainerRenderer.isHorizontalWritingMode())
            return false;
        auto& ancestorWidth = ancestor->style().logicalWidth();
        if (ancestorWidth.isFixed())
            return false;
        if (!ancestorWidth.isSpecified() && layoutContext->isComputingIntrinsicLogicalWidthFor(*ancestor))
            return true;
    }
    return false;
}

static std::optional<LayoutUnit> inlineAxisContainingBlockSize(const RenderGrid& gridContainerRenderer)
{
    if (gridContainerRenderer.isHorizontalWritingMode() != protect(gridContainerRenderer.containingBlock())->isHorizontalWritingMode()) {
        // The inline axis is the containing block's block axis.
        return gridContainerRenderer.perpendicularContainingBlockLogicalHeight();
    }
    if (gridContainerRenderer.isGridItem()) {
        // containingBlockLogicalWidthForContent() returns 0 for a grid area that is not resolved yet.
        if (auto gridAreaWidth = gridContainerRenderer.gridAreaContentLogicalWidth(); gridAreaWidth && !*gridAreaWidth)
            return { };
    }
    return gridContainerRenderer.containingBlockLogicalWidthForContent();
}

static bool resolvesAgainstContainingBlock(const auto& size)
{
    return size.isStretch() || size.isPercentOrCalculated() || size.isCalcSize();
}

static MinMaxSizeConstraints outOfFlowInlineAxisMinMaxForIntrinsicSizing(const RenderGrid& gridContainerRenderer)
{
    ASSERT(gridContainerRenderer.isOutOfFlowPositioned());
    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    auto& minWidthStyle = gridContainerStyle->logicalMinWidth();
    auto& maxWidthStyle = gridContainerStyle->logicalMaxWidth();

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "Because an absolutely positioned box does not affect the size of its containing block, its
    // available space is always definite."
    // "Percentages, however, are resolved against the absolute-position containing block size."
    std::optional<PositionedLayoutConstraints> inlineConstraints;
    std::optional<LayoutUnit> containingSize;
    if (resolvesAgainstContainingBlock(minWidthStyle) || resolvesAgainstContainingBlock(maxWidthStyle)) {
        inlineConstraints.emplace(gridContainerRenderer, LogicalBoxAxis::Inline);
        containingSize = inlineConstraints->containingSize();
        if (minWidthStyle.isStretch() || maxWidthStyle.isStretch())
            inlineConstraints->computeInsets();
    }

    auto boxSizing = gridContainerStyle->boxSizing();
    auto borderAndPaddingWidth = gridContainerRenderer.borderAndPaddingLogicalWidth();
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto resolvedConstraintForComputedSize = [&](auto& size) -> std::optional<LayoutUnit> {
        if (size.isStretch()) {
            ASSERT(!size.isCalcSize());
            return inlineConstraints->availableContentSpace();
        }
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, containingSize.value_or(0_lu), boxSizing, borderAndPaddingWidth, gridContainerZoom);
        else
            return maximumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingWidth, gridContainerZoom);
    };
    return { resolvedConstraintForComputedSize(minWidthStyle), resolvedConstraintForComputedSize(maxWidthStyle) };
}

static MinMaxSizeConstraints inlineAxisMinMaxSizeConstraints(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes && gridContainerRenderer.isOutOfFlowPositioned())
        return outOfFlowInlineAxisMinMaxForIntrinsicSizing(gridContainerRenderer);

    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto boxSizing = gridContainerStyle->boxSizing();

    auto& minWidthStyle = gridContainerStyle->minWidth();
    auto& maxWidthStyle = gridContainerStyle->maxWidth();

    // Only a percentage, calc(), stretch or calc-size() resolves against the containing block, so only those can be cyclic.
    auto containingBlockSize = [&] -> std::optional<LayoutUnit> {
        if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes && (resolvesAgainstContainingBlock(minWidthStyle) || resolvesAgainstContainingBlock(maxWidthStyle)) && containingBlockInlineSizeDependsOnContent(gridContainerRenderer))
            return { };
        return inlineAxisContainingBlockSize(gridContainerRenderer);
    }();
    auto borderAndPaddingWidth = gridContainerRenderer.borderAndPaddingLogicalWidth();

    auto stretchedContentBoxWidth = [&](auto& size) -> LayoutUnit {
        return std::max(0_lu, gridContainerRenderer.computeSizingKeywordLogicalWidthUsing(size, *containingBlockSize, borderAndPaddingWidth) - borderAndPaddingWidth);
    };
    // https://drafts.csswg.org/css-sizing-4/#funcdef-width-stretch
    auto stretchFunctionContentBoxWidth = [&](auto& size, LayoutUnit argumentResolutionSize) -> LayoutUnit {
        auto argument = Style::evaluate<LayoutUnit>(size, argumentResolutionSize, gridContainerZoom);
        auto marginResolutionSize = containingBlockSize ? gridContainerRenderer.containingBlockLogicalWidthForBoxSizing(size) : 0_lu;
        return gridContainerRenderer.adjustContentBoxLogicalWidthForBoxSizing(size, argument, marginResolutionSize);
    };
    // Without a known size a percentage in a minimum size resolves against zero, and one in a maximum size is no constraint.
    auto constraint = [&](auto& size, std::optional<LayoutUnit> percentageResolutionSize) -> std::optional<LayoutUnit> {
        if (size.isStretch()) {
            if (!containingBlockSize)
                return { };
            return stretchedContentBoxWidth(size);
        }
        if (size.isStretchFunction()) {
            if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MaximumSize>) {
                if (!percentageResolutionSize && size.isPercentOrCalculated())
                    return { };
            }
            // Resolved against 0 when the containing block's size is not known.
            return stretchFunctionContentBoxWidth(size, percentageResolutionSize.value_or(0_lu));
        }
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, percentageResolutionSize.value_or(0_lu), boxSizing, borderAndPaddingWidth, gridContainerZoom);
        else
            return maximumSizeConstraint(size, percentageResolutionSize, boxSizing, borderAndPaddingWidth, gridContainerZoom);
    };
    return { constraint(minWidthStyle, containingBlockSize), constraint(maxWidthStyle, containingBlockSize) };
}

static MinMaxSizeConstraints blockAxisMinMaxSizeConstraints(const RenderGrid& gridContainerRenderer)
{
    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    return {
        gridContainerRenderer.computeContentLogicalHeight(gridContainerStyle->minHeight(), { }),
        gridContainerRenderer.computeContentLogicalHeight(gridContainerStyle->maxHeight(), { })
    };
}

struct BlockAxisConstraintsForContent {
    std::optional<LayoutUnit> availableBlockSpace;
    std::optional<LayoutUnit> minimumContentBoxSizeConstraint;
    std::optional<LayoutUnit> maximumContentBoxSizeConstraint;
};

static BlockAxisConstraintsForContent outOfFlowBlockAxisConstraintsForContent(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    ASSERT(gridContainerRenderer.isOutOfFlowPositioned());
    CheckedRef gridContainerStyle = gridContainerRenderer.style();

    PositionedLayoutConstraints blockConstraints(gridContainerRenderer, LogicalBoxAxis::Block);
    blockConstraints.computeInsets();

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "Percentages, however, are resolved against the absolute-position containing block size."
    auto containingSize = blockConstraints.containingSize();

    auto boxSizing = gridContainerStyle->boxSizing();
    auto borderAndPaddingHeight = gridContainerRenderer.borderAndPaddingLogicalHeight();
    auto fillAvailableContentBoxSize = [&] -> LayoutUnit {
        auto gridContainerAvailableLogicalHeight = protect(gridContainerRenderer.containingBlock())->availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding) - borderAndPaddingHeight;
        if (boxSizing == BoxSizing::BorderBox)
            gridContainerAvailableLogicalHeight -= borderAndPaddingHeight;
        return std::max(0_lu, gridContainerAvailableLogicalHeight);
    };

    auto isStretchKeyword = [](auto& size) {
        return size.isStretch() && !size.isFillAvailable();
    };
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto resolvedConstraintForComputedSize = [&](auto& size) -> std::optional<LayoutUnit> {
        if (isStretchKeyword(size))
            return std::optional<LayoutUnit> { blockConstraints.availableContentSpace() };
        if (size.isFillAvailable())
            return std::optional<LayoutUnit> { fillAvailableContentBoxSize() };
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom);
        else
            return maximumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom);
    };
    auto minimum = resolvedConstraintForComputedSize(gridContainerStyle->logicalMinHeight());
    auto maximum = resolvedConstraintForComputedSize(gridContainerStyle->logicalMaxHeight());

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "its width and height are resolved against this definite available space, as its preferred
    // size capped by its maximum size (if any), floored by its minimum size."
    auto clamped = [&](LayoutUnit preferredSize) {
        auto usedSize = maximum ? std::min(preferredSize, *maximum) : preferredSize;
        return minimum ? std::max(usedSize, *minimum) : usedSize;
    };

    auto& height = gridContainerStyle->logicalHeight();
    auto availableBlockSpace = [&] -> std::optional<LayoutUnit> {
        if (height.isFillAvailable())
            return clamped(fillAvailableContentBoxSize());
        if (isStretchKeyword(height))
            return clamped(blockConstraints.availableContentSpace());
        if (gridContainerRenderer.shouldComputeLogicalHeightFromAspectRatio()) {
            // The block size from the ratio depends on the inline size, which intrinsic sizing is computing.
            if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes)
                return { };
            // https://drafts.csswg.org/css-position-3/#abspos-auto-size
            // "if the box has an aspect-ratio, then an automatic size in the ratio-dependent axis
            // is instead resolved as a max-content size".
            auto inlineSize = gridContainerRenderer.logicalWidth();
            auto aspectRatioValue = gridContainerStyle->logicalAspectRatio();
            LayoutUnit borderBoxBlockSize;
            if (gridContainerStyle->boxSizingForAspectRatio() == BoxSizing::BorderBox && gridContainerStyle->aspectRatio().isRatio() && !gridContainerRenderer.isRenderReplaced())
                borderBoxBlockSize = std::max(gridContainerRenderer.verticalBorderAndPaddingExtent(), LayoutUnit { inlineSize / aspectRatioValue });
            else
                borderBoxBlockSize = LayoutUnit { (inlineSize - gridContainerRenderer.horizontalBorderAndPaddingExtent()) / aspectRatioValue } + gridContainerRenderer.verticalBorderAndPaddingExtent();
            return clamped(std::max(0_lu, borderBoxBlockSize - borderAndPaddingHeight));
        }
        if (height.isAuto()) {
            // https://drafts.csswg.org/css-position-3/#abspos-auto-size
            // "If its self-alignment property in the relevant axis is stretch and neither of its
            // inset properties in that axis are auto, or if it is normal and the box is
            // non-replaced, […] and has no auto inset in the relevant axis, its automatic size is
            // its stretch-fit size. Otherwise its automatic size is its fit-content size."
            // The stretch-fit size is resolved solely against definite sizes and so is definite
            // for the grid's content, while the fit-content size is indefinite. This is the same
            // predicate RenderBox uses to choose between the two, so the size GFC sizes the content
            // against cannot disagree with the container's used block size. GFC does not read
            // logicalHeight(), which is reset to zero before grid layout.
            if (blockConstraints.insetFitsContent() || !blockConstraints.alignmentAppliesStretch(ItemPosition::Stretch))
                return { };
            return clamped(blockConstraints.availableContentSpace());
        }
        // The intrinsic sizing keywords are not definite sizes.
        if (height.isIntrinsic())
            return { };
        if (auto size = minimumSizeConstraint(height.asMinimumSize(), containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom))
            return clamped(*size);
        return { };
    }();

    return { availableBlockSpace, minimum, maximum };
}

static BlockAxisConstraintsForContent blockAxisConstraintsForContent(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    if (gridContainerRenderer.isOutOfFlowPositioned())
        return outOfFlowBlockAxisConstraintsForContent(gridContainerRenderer, isComputingIntrinsicSize);
    auto [ minimum, maximum ] = blockAxisMinMaxSizeConstraints(gridContainerRenderer);
    return { gridContainerRenderer.availableLogicalHeightForContentBox(), minimum, maximum };
}

static inline Layout::GridLayoutConstraints constraintsForGridContent(const Layout::ElementBox& gridContainer)
{
    CheckedRef gridContainerRenderer = downcast<RenderGrid>(*gridContainer.rendererForIntegration());

    auto availableInlineSpace = [&]() -> LayoutUnit {
        if (auto overridingWidth = gridContainerRenderer->overridingBorderBoxLogicalWidth())
            return gridContainerRenderer->contentBoxLogicalWidth(*overridingWidth);
        return gridContainerRenderer->contentBoxLogicalWidth();
    }();
    auto [ minWidth, maxWidth ] = inlineAxisMinMaxSizeConstraints(gridContainerRenderer, IsComputingIntrinsicSize::No);
    auto inlineAxisConstraint = Layout::AxisConstraint::definite(availableInlineSpace, minWidth, maxWidth);

    auto blockConstraintsForContent = blockAxisConstraintsForContent(gridContainerRenderer, IsComputingIntrinsicSize::No);
    auto blockAxisConstraint = blockConstraintsForContent.availableBlockSpace
        ? Layout::AxisConstraint::definite(*blockConstraintsForContent.availableBlockSpace, blockConstraintsForContent.minimumContentBoxSizeConstraint, blockConstraintsForContent.maximumContentBoxSizeConstraint)
        : Layout::AxisConstraint::maxContent(blockConstraintsForContent.minimumContentBoxSizeConstraint, blockConstraintsForContent.maximumContentBoxSizeConstraint);

    return { inlineAxisConstraint, blockAxisConstraint };
}

GridLayout::GridItemBorderBoxRects GridLayout::gridItemBorderBoxRects() const
{
    GridItemBorderBoxRects gridItemBorderBoxRects;
    for (CheckedRef layoutBox : formattingContextBoxes(gridBox()))
        gridItemBorderBoxRects.append(CheckedRef { downcast<RenderBox>(*layoutBox->rendererForIntegration()) }->borderBoxRectInContainer());
    return gridItemBorderBoxRects;
}

void GridLayout::updateGridItemRenderers(const GridItemBorderBoxRects& previousGridItemRects)
{
    CheckedRef renderGrid = gridBoxRenderer();
    CheckedRef layoutState = this->layoutState();
    auto& gridBoxGeometry = layoutState->geometryForBox(gridBox());
    auto contentBoxOffset = LayoutPoint(gridBoxGeometry.contentBoxLeft(), gridBoxGeometry.contentBoxTop());

    size_t gridItemIndex = 0;
    for (CheckedRef layoutBox : formattingContextBoxes(gridBox())) {
        CheckedRef renderer = downcast<RenderBox>(*layoutBox->rendererForIntegration());
        auto& gridItemGeometry = layoutState->geometryForBox(layoutBox);
        auto borderBoxRect = Layout::BoxGeometry::borderBoxRect(gridItemGeometry);

        renderer->setLocation(contentBoxOffset + borderBoxRect.topLeft());
        renderer->setBorderBoxWidth(borderBoxRect.width());
        renderer->setBorderBoxHeight(borderBoxRect.height());

        renderer->setMarginBefore(gridItemGeometry.marginBefore());
        renderer->setMarginAfter(gridItemGeometry.marginAfter());
        renderer->setMarginStart(gridItemGeometry.marginStart());
        renderer->setMarginEnd(gridItemGeometry.marginEnd());

        if (!renderGrid->selfNeedsLayout() && renderer->checkForRepaintDuringLayout())
            renderer->repaintDuringLayoutIfMoved(previousGridItemRects[gridItemIndex]);
        ++gridItemIndex;
    }
    ASSERT(gridItemIndex == previousGridItemRects.size());
}

void GridLayout::updateFormattingContextRootRendererBeforeLayout()
{
    gridBoxRenderer().currentGrid().setNeedsItemsPlacement(true);
}

void GridLayout::clearGridItemGridAreas()
{
    for (CheckedRef layoutBox : formattingContextBoxes(gridBox()))
        CheckedRef { downcast<RenderBox>(*layoutBox->rendererForIntegration()) }->clearGridAreaContentSize();
}

// Some code (e.g. relative positioning) needs the grid areas after layout is done.
void GridLayout::updateGridItemGridAreas(const Layout::UsedTrackPositions& usedTrackPositions, const Layout::GridItemRects& gridItemRects)
{
    for (auto& gridItemRect : gridItemRects) {
        auto& lineNumbersForGridArea = gridItemRect.lineNumbersForGridArea;
        CheckedRef renderer = downcast<RenderBox>(*gridItemRect.layoutBox->rendererForIntegration());
        renderer->setGridAreaContentLogicalWidth(usedTrackPositions.columns.gridAreaSize(lineNumbersForGridArea.columnStartLine, lineNumbersForGridArea.columnEndLine));
        renderer->setGridAreaContentLogicalHeight(usedTrackPositions.rows.gridAreaSize(lineNumbersForGridArea.rowStartLine, lineNumbersForGridArea.rowEndLine));
    }
}

void GridLayout::updateOverridingSizesForStretchedGridItems(const Layout::GridItemRects& gridItemRects)
{
    for (auto& gridItemRect : gridItemRects) {
        CheckedRef renderer = downcast<RenderBox>(*gridItemRect.layoutBox->rendererForIntegration());
        ASSERT(!renderer->writingMode().isOrthogonal(gridBoxRenderer().writingMode()));
        if (renderer->hasStretchedLogicalWidth())
            renderer->setOverridingBorderBoxLogicalWidth(gridItemRect.borderBoxRect.width());
        if (renderer->hasStretchedLogicalHeight())
            renderer->setOverridingBorderBoxLogicalHeight(gridItemRect.borderBoxRect.height());
    }
}

void GridLayout::updateFormattingContextRootRenderer(LayoutUnit usedBlockContentSize, const Layout::GridItemRects& gridItemRects, size_t autoRepeatColumnsCount, size_t autoRepeatRowsCount, size_t leadingImplicitColumnsCount, size_t leadingImplicitRowsCount, const BitVector& collapsedColumnTracks, const BitVector& collapsedRowTracks)
{
    CheckedRef renderGrid = gridBoxRenderer();
    auto& currentGrid = renderGrid->currentGrid();

    // Render tree clients which consult the grid area of a grid item outside of layout (e.g.
    // RenderGrid::isExtrinsicallySized) would otherwise read from an empty map.
    for (auto& gridItemRect : gridItemRects) {
        auto& lineNumbersForGridArea = gridItemRect.lineNumbersForGridArea;
        auto gridArea = GridArea {
            GridSpan::translatedDefiniteGridSpan(static_cast<unsigned>(lineNumbersForGridArea.rowStartLine), static_cast<unsigned>(lineNumbersForGridArea.rowEndLine)),
            GridSpan::translatedDefiniteGridSpan(static_cast<unsigned>(lineNumbersForGridArea.columnStartLine), static_cast<unsigned>(lineNumbersForGridArea.columnEndLine))
        };
        currentGrid.setGridItemArea(downcast<RenderBox>(*protect(gridItemRect.layoutBox->rendererForIntegration())), gridArea);
    }
    currentGrid.setNeedsItemsPlacement(false);

    // Out-of-flow boxes are placed by RenderGrid, which resolves their grid lines against the explicit
    // grid it computes from style plus these auto-repeated track counts, offset by the explicit grid start.
    currentGrid.setAutoRepeatTracks(autoRepeatRowsCount, autoRepeatColumnsCount);
    currentGrid.setExplicitGridStart(leadingImplicitRowsCount, leadingImplicitColumnsCount);

    auto emptyTrackIndexes = [](const BitVector& collapsedTracks) -> std::unique_ptr<OrderedTrackIndexSet> {
        if (collapsedTracks.isEmpty())
            return { };
        auto trackIndexes = makeUnique<OrderedTrackIndexSet>();
        for (auto trackIndex : collapsedTracks)
            trackIndexes->add(trackIndex);
        return trackIndexes;
    };
    currentGrid.setAutoRepeatEmptyColumns(emptyTrackIndexes(collapsedColumnTracks));
    currentGrid.setAutoRepeatEmptyRows(emptyTrackIndexes(collapsedRowTracks));

    OrderIteratorPopulator orderIteratorPopulator(currentGrid.orderIterator());

    renderGrid->setBorderBoxHeight(usedBlockContentSize + renderGrid->borderAndPaddingLogicalHeight());

    for (CheckedRef layoutBox : formattingContextBoxes(gridBox()))
        orderIteratorPopulator.collectChild(CheckedRef { downcast<RenderBox>(*layoutBox->rendererForIntegration()) });
}

// updateFormattingContextRootRenderer may mutate bits of RenderGrid to properly reflect
// the state and result of layout since certain clients may query this information
// (see RenderGrid::paintChildren). Undo this state if we are falling back to legacy
// so that we run a full layout.
void GridLayout::invalidateFormattingContextRootRenderer(RenderGrid& renderGrid)
{
    renderGrid.currentGrid().setNeedsItemsPlacement(true);
}

static Layout::LogicalGridItems constructLogicalGridItems(const Layout::ElementBox& gridBox)
{
    Vector<CheckedRef<const Layout::ElementBox>> gridItems;
    for (CheckedRef gridItem : Layout::childrenOfType<Layout::ElementBox>(gridBox)) {
        if (gridItem->isOutOfFlowPositioned())
            continue;

        gridItems.append(gridItem);
    }

    std::ranges::stable_sort(gridItems, { }, [](auto& gridItem) {
        return gridItem->style().order().value;
    });

    CheckedRef gridContainerStyle = gridBox.style();
    auto gridContainerWritingMode = gridContainerStyle->writingMode();
    return gridItems.map([&](auto& gridItem) {
        CheckedRef gridItemStyle = gridItem->style();
        return Layout::LogicalGridItem {
            .layoutBox = gridItem,
            .inlineAxisSizes = { gridItemStyle->logicalWidth(gridContainerWritingMode), gridItemStyle->logicalMinWidth(gridContainerWritingMode), gridItemStyle->logicalMaxWidth(gridContainerWritingMode), gridItemStyle->marginStart(gridContainerWritingMode), gridItemStyle->marginEnd(gridContainerWritingMode) },
            .blockAxisSizes = { gridItemStyle->logicalHeight(gridContainerWritingMode), gridItemStyle->logicalMinHeight(gridContainerWritingMode), gridItemStyle->logicalMaxHeight(gridContainerWritingMode), gridItemStyle->marginBefore(gridContainerWritingMode), gridItemStyle->marginAfter(gridContainerWritingMode) },
            .inlineAxisAlignment = gridItemStyle->justifySelf().resolve(gridContainerStyle.ptr()),
            .blockAxisAlignment = gridItemStyle->alignSelf().resolve(gridContainerStyle.ptr()),
            .writingMode = gridItemStyle->writingMode(),
            .boxSizing = gridItemStyle->boxSizing(),
            .usedZoom = gridItemStyle->usedZoomForLength()
        };
    });
}

std::pair<LayoutUnit, LayoutUnit> GridLayout::computeIntrinsicWidths()
{
    CheckedRef gridContainerRenderer = gridBoxRenderer();
    auto [ minWidth, maxWidth ] = inlineAxisMinMaxSizeConstraints(gridContainerRenderer, IsComputingIntrinsicSize::Yes);
    auto inlineAxisAutoRepeatConstraint = Layout::AutoRepeatConstraint { { }, minWidth, maxWidth };

    auto blockConstraintsForContent = blockAxisConstraintsForContent(gridContainerRenderer, IsComputingIntrinsicSize::Yes);
    auto blockAxisAutoRepeatConstraint = Layout::AutoRepeatConstraint { blockConstraintsForContent.availableBlockSpace, blockConstraintsForContent.minimumContentBoxSizeConstraint, blockConstraintsForContent.maximumContentBoxSizeConstraint };

    auto gridFormattingContext = Layout::GridFormattingContext { gridBox(), protect(layoutState()) };
    auto intrinsicWidths = gridFormattingContext.computeIntrinsicWidths(constructLogicalGridItems(gridBox()), inlineAxisAutoRepeatConstraint, blockAxisAutoRepeatConstraint);
    return { intrinsicWidths.minimum, intrinsicWidths.maximum };
}

// The grid formatting context returns the grid container's baselines relative to its content box, while
// RenderBox::firstLineBaseline() and lastLineBaseline() are relative to the border box.
static std::optional<LayoutUnit> contentBoxToBorderBoxBlockOffset(std::optional<LayoutUnit> contentBoxBlockOffset, const Layout::BoxGeometry& gridBoxGeometry)
{
    return contentBoxBlockOffset.transform([&](LayoutUnit blockOffset) {
        return blockOffset + gridBoxGeometry.contentBoxTop();
    });
}

void GridLayout::updateGridContent(const Layout::GridContainerBaselines& baselines)
{
    auto& gridBoxGeometry = layoutState().geometryForBox(gridBox());
    m_gridContent = {
        contentBoxToBorderBoxBlockOffset(baselines.first, gridBoxGeometry),
        contentBoxToBorderBoxBlockOffset(baselines.last, gridBoxGeometry)
    };
#if ASSERT_ENABLED
    m_hasUpdatedGridContent = true;
#endif
}

void GridLayout::layout()
{
#if ASSERT_ENABLED
    m_hasUpdatedGridContent = false;
#endif
    updateFormattingContextRootRendererBeforeLayout();

    auto gridLayoutConstraints = constraintsForGridContent(gridBox());

    auto previousGridItemRects = gridItemBorderBoxRects();

    auto [ usedTrackPositions, gridItemRects, usedBlockContentSize,
        autoRepeatColumnsCount, autoRepeatRowsCount,
        leadingImplicitColumnsCount, leadingImplicitRowsCount,
        collapsedColumnTracks, collapsedRowTracks, baselines ] = Layout::GridFormattingContext { gridBox(), protect(layoutState()) }.layout(constructLogicalGridItems(gridBox()), gridLayoutConstraints);

    updateGridContent(baselines);
    updateGridItemRenderers(previousGridItemRects);
    updateGridItemGridAreas(usedTrackPositions, gridItemRects);
    updateOverridingSizesForStretchedGridItems(gridItemRects);
    updateFormattingContextRootRenderer(usedBlockContentSize, gridItemRects, autoRepeatColumnsCount, autoRepeatRowsCount, leadingImplicitColumnsCount, leadingImplicitRowsCount, collapsedColumnTracks, collapsedRowTracks);

    CheckedRef renderGrid = gridBoxRenderer();
    // We call updateLogicalHeight before running out of flow layout because the grid's final block size
    // can differ from the one GFC sized the grid's content against (e.g. a horizontal display: -webkit-box
    // parent stretches the grid), and out-of-flow descendants must be laid out against the final size.
    renderGrid->updateLogicalHeight();
    ASSERT(!renderGrid->isOutOfFlowPositioned() || usedBlockContentSize + renderGrid->borderAndPaddingLogicalHeight() == renderGrid->logicalHeight());
    layoutOutOfFlowBoxes(usedTrackPositions);
    updateOverflow(renderGrid);

    // https://drafts.csswg.org/css-grid-2/#resolved-track-list
    renderGrid->setResolvedTrackSizes(WTF::move(usedTrackPositions.columns).takeSizes(), WTF::move(usedTrackPositions.rows).takeSizes());

    BoxTreeUpdater::tearDown(protect(renderGrid));
    gridBox().setIsGridIntegrationRoot(false);

    ASSERT(m_hasUpdatedGridContent);
}

void GridLayout::updateOverflow(RenderGrid& renderGrid)
{
    ASSERT(renderGrid.style().isOverflowVisible());
    renderGrid.clearOverflow();

    CheckedRef layoutState = this->layoutState();
    auto& gridBoxGeometry = layoutState->geometryForBox(gridBox());
    auto contentBoxOffset = LayoutSize { gridBoxGeometry.contentBoxLeft(), gridBoxGeometry.contentBoxTop() };

    // https://drafts.csswg.org/css-overflow-3/#scrollable
    auto gridItemsLayoutOverflowRect = LayoutRect { };
    auto gridItemsVisualOverflowRect = LayoutRect { };
    for (CheckedRef layoutBox : formattingContextBoxes(gridBox())) {
        LayoutRect gridItemBorderBoxRect = Layout::BoxGeometry::borderBoxRect(layoutState->geometryForBox(layoutBox));
        gridItemBorderBoxRect.move(contentBoxOffset);
        gridItemsVisualOverflowRect.unite(gridItemBorderBoxRect);

        CheckedRef gridItemRenderer = downcast<RenderBox>(*layoutBox->rendererForIntegration());

        // A grid item's content is laid out outside of this formatting context, so the overflow that
        // its own subtree generates is only available from the renderer. The returned rect already
        // includes the grid item's border box.
        auto gridItemLayoutOverflowRect = gridItemRenderer->layoutOverflowRectForPropagation(renderGrid.writingMode());
        gridItemLayoutOverflowRect.move(gridItemRenderer->locationOffset());
        gridItemsLayoutOverflowRect.unite(gridItemLayoutOverflowRect);

        if (gridItemRenderer->hasVisualOverflow()) {
            auto gridItemVisualOverflowRect = gridItemRenderer->visualOverflowRectForPropagation(renderGrid.writingMode());
            gridItemVisualOverflowRect.move(gridItemRenderer->locationOffset());
            gridItemsVisualOverflowRect.unite(gridItemVisualOverflowRect);
        }
    }

    renderGrid.addLayoutOverflow(gridItemsLayoutOverflowRect);

    // Out-of-flow boxes whose containing block is the grid container are laid out by
    // layoutOutOfFlowBoxes, also outside of this formatting context.
    auto outOfFlowBoxesLayoutOverflowRect = LayoutRect { };
    if (auto* outOfFlowDescendants = renderGrid.outOfFlowBoxes()) {
        for (CheckedRef outOfFlowBox : *outOfFlowDescendants) {
            // Fixed positioned boxes do not scroll with the content, so they never contribute to the
            // scrollable overflow area.
            if (outOfFlowBox->isFixedPositioned())
                continue;
            auto outOfFlowBoxLayoutOverflowRect = outOfFlowBox->layoutOverflowRectForPropagation(renderGrid.writingMode());
            outOfFlowBoxLayoutOverflowRect.move(outOfFlowBox->locationOffset());
            outOfFlowBoxesLayoutOverflowRect.unite(outOfFlowBoxLayoutOverflowRect);
        }
    }
    renderGrid.addLayoutOverflow(outOfFlowBoxesLayoutOverflowRect);

    if (!renderGrid.borderBoxRect().contains(gridItemsVisualOverflowRect))
        renderGrid.addVisualOverflow(gridItemsVisualOverflowRect);
}

void GridLayout::layoutOutOfFlowBoxes(const Layout::UsedTrackPositions& usedTrackPositions)
{
    CheckedRef renderGrid = gridBoxRenderer();
    auto* outOfFlowDescendants = renderGrid->outOfFlowBoxes();
    if (!outOfFlowDescendants)
        return;

    // Populate grid positions so that gridAreaRangeForOutOfFlow (called from
    // PositionedLayoutConstraints::captureGridArea during positioned layout)
    // can resolve grid lines to their positions in the grid.
    populateGridPositionsForOutOfFlowLayout(usedTrackPositions);

    // FIXME: Determine whether we should conditionally use RelayoutChildren::No
    // based on whether the grid container size changed, matching the legacy path's
    // logic (which uses RelayoutChildren::Yes only when size changed).
    renderGrid->layoutOutOfFlowBoxes(RelayoutChildren::Yes);
}

void GridLayout::populateGridPositionsForOutOfFlowLayout(const Layout::UsedTrackPositions& usedTrackPositions)
{
    CheckedRef renderGrid = gridBoxRenderer();

    // Ensure numTracks() returns the correct value for each direction.
    renderGrid->currentGrid().ensureGridSize(usedTrackPositions.rows.sizes().size(), usedTrackPositions.columns.sizes().size());

    // RenderGrid's line positions are relative to the border box.
    auto populate = [&](Style::GridTrackSizingDirection direction) {
        bool isColumns = direction == Style::GridTrackSizingDirection::Columns;
        auto& trackPositions = isColumns ? usedTrackPositions.columns : usedTrackPositions.rows;
        auto borderAndPadding = isColumns ? renderGrid->borderAndPaddingStart() : renderGrid->borderAndPaddingBefore();
        auto numberOfLines = trackPositions.sizes().size() + 1;

        auto& positions = renderGrid->positions(direction);
        positions.resize(numberOfLines);
        for (size_t gridLine = 0; gridLine < numberOfLines; ++gridLine)
            positions[gridLine] = borderAndPadding + trackPositions.gridLinePosition(gridLine);
    };

    populate(Style::GridTrackSizingDirection::Columns);
    populate(Style::GridTrackSizingDirection::Rows);
}

TextStream& operator<<(TextStream& stream, const GridLayout& layout)
{
    stream << "GridLayout@" << &layout;
    stream << " gridBox=" << &layout.gridBox();
    size_t index = 0;
    for (CheckedRef box : Layout::formattingContextBoxes(layout.gridBox())) {
        stream << "\n  [" << index++ << "] box=" << box.ptr();
        stream << " anonymous=" << (box->isAnonymous() ? "yes" : "no");
        stream << " establishesContext=" << (box->establishesFormattingContext() ? "yes" : "no");
        stream << " display=" << box->style().display();
        if (CheckedPtr renderer = box->rendererForIntegration())
            stream << " renderer=" << renderer->renderName() << '@' << renderer.get();
        else
            stream << " renderer=<null>";
    }
    return stream;
}

} // namespace LayoutIntegration

} // namespace WebCore
