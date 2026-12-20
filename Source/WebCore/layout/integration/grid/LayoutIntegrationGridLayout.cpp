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
#include "LayoutIntegrationGridContainerSizes.h"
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

static inline Layout::GridLayoutConstraints constraintsForGridContent(const Layout::ElementBox& gridContainer)
{
    CheckedRef gridContainerRenderer = downcast<RenderGrid>(*gridContainer.rendererForIntegration());

    auto [ inlineAxisContainerSizes, blockAxisContainerSizes ] = gridContainerSizes(gridContainerRenderer, IsComputingIntrinsicSize::No);

    ASSERT(inlineAxisContainerSizes.definiteSize);
    auto inlineAxisConstraint = Layout::AxisConstraint::definite(*inlineAxisContainerSizes.definiteSize, inlineAxisContainerSizes.definiteMinimumSize, inlineAxisContainerSizes.definiteMaximumSize);
    auto blockAxisConstraint = blockAxisContainerSizes.definiteSize
        ? Layout::AxisConstraint::definite(*blockAxisContainerSizes.definiteSize, blockAxisContainerSizes.definiteMinimumSize, blockAxisContainerSizes.definiteMaximumSize)
        : Layout::AxisConstraint::maxContent(blockAxisContainerSizes.definiteMinimumSize, blockAxisContainerSizes.definiteMaximumSize);

    // https://drafts.csswg.org/css-sizing-4/#aspect-ratio-minimum
    // GFC applies the automatic minimum itself and RenderBox applies it again after grid layout, so the
    // predicate must match RenderBox's. An overriding block size is imposed on the grid (e.g. a stretched
    // flex or grid item's) and gets no minimum.
    auto applyAspectRatioAutomaticMinimum = !gridContainerRenderer->overridingBorderBoxLogicalHeight() && gridContainerRenderer->shouldComputeAutomaticMinimumLogicalHeightFromAspectRatio()
        ? Layout::ApplyAspectRatioAutomaticMinimum::Yes
        : Layout::ApplyAspectRatioAutomaticMinimum::No;

    return { inlineAxisConstraint, blockAxisConstraint, applyAspectRatioAutomaticMinimum };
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

std::pair<LayoutUnit, LayoutUnit> GridLayout::computeIntrinsicWidths()
{
    CheckedRef gridContainerRenderer = gridBoxRenderer();
    auto [ inlineAxisContainerSizes, blockAxisContainerSizes ] = gridContainerSizes(gridContainerRenderer, IsComputingIntrinsicSize::Yes);

    auto gridFormattingContext = Layout::GridFormattingContext { gridBox(), protect(layoutState()) };
    auto intrinsicWidths = gridFormattingContext.computeIntrinsicWidths(inlineAxisContainerSizes, blockAxisContainerSizes);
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

// This matches the minimum height logic in RenderGrid::layoutGrid
static void applyEditableGridContainerMinimumLineHeight(RenderGrid& renderGrid)
{
    if (renderGrid.hasLineIfEmpty()) {
        auto minHeightForEmptyLine = renderGrid.borderAndPaddingLogicalHeight()
            + renderGrid.lineHeight()
            + renderGrid.scrollbarLogicalHeight();
        renderGrid.setLogicalHeight(std::max(renderGrid.logicalHeight(), minHeightForEmptyLine));
    }
}

// Grid items whose motion path depends on the grid's geometry defer their transform update until the grid is laid out.
static void updateGridItemTransformsAfterLayout(RenderGrid& renderGrid)
{
    renderGrid.updateInFlowDescendantTransformsAfterLayout();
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
        collapsedColumnTracks, collapsedRowTracks, baselines ] = Layout::GridFormattingContext { gridBox(), protect(layoutState()) }.layout(gridLayoutConstraints);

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
    applyEditableGridContainerMinimumLineHeight(renderGrid);
    updateGridItemTransformsAfterLayout(renderGrid);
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
