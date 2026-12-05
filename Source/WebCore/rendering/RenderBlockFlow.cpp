/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2016 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "RenderBlockFlow.h"

#include "AXObjectCache.h"
#include "BlockFormattingUtils.h"
#include "BlockIntegrationUtils.h"
#include "BlockStepSizing.h"
#include "DocumentView.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "FontCascadeInlines.h"
#include "FrameSelection.h"
#include "HTMLInputElement.h"
#include "HTMLTextAreaElement.h"
#include "HitTestLocation.h"
#include "InlineContentCache.h"
#include "InlineContentConstrainer.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorLineBoxInlines.h"
#include "InlineIteratorLogicalOrderTraversal.h"
#include "InlineIteratorTextBox.h"
#include "InlineWalker.h"
#include "LayoutIntegrationBlockLayout.h"
#include "LayoutIntegrationLineLayout.h"
#include "LayoutIntegrationUtils.h"
#include "LayoutRepainter.h"
#include "LineClampUpdater.h"
#include "LineSelection.h"
#include "LocalFrame.h"
#include "Logging.h"
#include "LogicalSelectionOffsetCachesInlines.h"
#include "PlacedFloats.h"
#include "PositionedLayoutConstraints.h"
#include "RenderAncestorIterator.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderCounter.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "FlexFormattingUtils.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderIterator.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLayoutState.h"
#include "RenderLineBreak.h"
#include "RenderListItem.h"
#include "RenderMarquee.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderObjectInlines.h"
#include "RenderTableCellInlines.h"
#include "RenderText.h"
#include "RenderTreeBuilder.h"
#include "RenderView.h"
#include "Settings.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleSelfAlignmentData.h"
#include "TextAutoSizing.h"
#include "TextBoxTrimmer.h"
#include "TextUtil.h"
#include "VisiblePosition.h"
#include <ranges>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderBlockFlow);
WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderBlockFlowRareData);

static_assert(sizeof(MarginValues) == sizeof(LayoutUnit[4]), "MarginValues should stay small");

RenderBlockFlowRareData::RenderBlockFlowRareData(const RenderBlockFlow& block)
    : m_margins(positiveMarginBeforeDefault(block), negativeMarginBeforeDefault(block), positiveMarginAfterDefault(block), negativeMarginAfterDefault(block))
    , m_hasPercentageBasisForDescendants(false)
{
}

RenderBlockFlowRareData::~RenderBlockFlowRareData() = default;

Layout::InlineContentCache& RenderBlockFlow::ensureInlineContentCache()
{
    if (!m_inlineContentCache)
        m_inlineContentCache = makeUnique<Layout::InlineContentCache>();
    return *m_inlineContentCache;
}

void RenderBlockFlow::resetInlineContentCache()
{
    m_inlineContentCache = nullptr;
}

RenderBlockFlow::RenderBlockFlow(Type type, Element& element, UniqueRef<Style::ComputedStyle>&& style, OptionSet<BlockFlowFlag> flags)
    : RenderBlock(type, element, WTF::move(style), { }, flags)
    , m_widthForTextAutosizing(-1)
    , m_lineCountForTextAutosizing(NOT_SET)
{
    ASSERT(isRenderBlockFlow());
    setChildrenInline(true);
}

RenderBlockFlow::RenderBlockFlow(Type type, Document& document, UniqueRef<Style::ComputedStyle>&& style, OptionSet<BlockFlowFlag> flags)
    : RenderBlock(type, document, WTF::move(style), { }, flags)
    , m_widthForTextAutosizing(-1)
    , m_lineCountForTextAutosizing(NOT_SET)
{
    ASSERT(isRenderBlockFlow());
    setChildrenInline(true);
}

// Do not add any code in below destructor. Add it to willBeDestroyed() instead.
RenderBlockFlow::~RenderBlockFlow() = default;

void RenderBlockFlow::willBeDestroyed()
{
    RenderBlock::willBeDestroyed();
}

RenderMultiColumnFlow* RenderBlockFlow::multiColumnFlowSlowCase() const
{
    return rareBlockFlowData()->m_multiColumnFlow.get();
}

void RenderBlockFlow::adjustIntrinsicLogicalWidthsForColumns(LayoutUnit& minLogicalWidth, LayoutUnit& maxLogicalWidth) const
{
    if (!style().columnCount().isAuto() || !style().columnWidth().isAuto()) {
        // The min/max intrinsic widths calculated really tell how much space elements need when
        // laid out inside the columns. In order to eventually end up with the desired column width,
        // we need to convert them to values pertaining to the multicol container.
        int columnCount = style().columnCount().tryValue().value_or(1).value;
        LayoutUnit columnWidth;
        LayoutUnit colGap = columnGap();
        LayoutUnit gapExtra = (columnCount - 1) * colGap;
        if (auto columnWidthLength = style().columnWidth().tryLength()) {
            columnWidth = Style::evaluate<LayoutUnit>(*columnWidthLength, style().usedZoomForLength());
            minLogicalWidth = std::min(minLogicalWidth, columnWidth);
        } else
            minLogicalWidth = minLogicalWidth * columnCount + gapExtra;
        // FIXME: If column-count is auto here, we should resolve it to calculate the maximum
        // intrinsic width, instead of pretending that it's 1. The only way to do that is by
        // performing a layout pass, but this is not an appropriate time or place for layout. The
        // good news is that if height is unconstrained and there are no explicit breaks, the
        // resolved column-count really should be 1.
        maxLogicalWidth = std::max(maxLogicalWidth, columnWidth) * columnCount + gapExtra;
    }
}

std::pair<LayoutUnit, LayoutUnit> RenderBlockFlow::computeIntrinsicLogicalWidthContributions()
{
    if (CheckedPtr lineLayout = inlineLayout())
        lineLayout->resetIntrinsicWidthConstraints();
    return RenderBlock::computeIntrinsicLogicalWidthContributions();
}

std::pair<LayoutUnit, LayoutUnit> RenderBlockFlow::computeIntrinsicLogicalWidths() const
{
    auto minLogicalWidth = LayoutUnit { };
    auto maxLogicalWidth = LayoutUnit { };

    bool needAdjustIntrinsicLogicalWidthsForColumns = true;
    if (shouldApplySizeOrInlineSizeContainment()) {
        if (auto width = explicitIntrinsicInnerLogicalWidth()) {
            minLogicalWidth = width.value();
            maxLogicalWidth = width.value();
            needAdjustIntrinsicLogicalWidthsForColumns = false;
        }
    } else
        std::tie(minLogicalWidth, maxLogicalWidth) = LayoutIntegration::BlockLayout::computeIntrinsicInlineSizes(*this);

    maxLogicalWidth = std::max(minLogicalWidth, maxLogicalWidth);

    if (needAdjustIntrinsicLogicalWidthsForColumns)
        adjustIntrinsicLogicalWidthsForColumns(minLogicalWidth, maxLogicalWidth);

    auto resetMinimumWidthForMarqueeIfApplicable = [&] {
        if (style().textWrapMode() != TextWrapMode::NoWrap || !layer())
            return;
        auto* scrollableArea = layer()->scrollableArea();
        if (!scrollableArea || !scrollableArea->marquee() || !scrollableArea->marquee()->isHorizontal())
            return;
        // A horizontal marquee has no minimum width.
        minLogicalWidth = { };
    };
    resetMinimumWidthForMarqueeIfApplicable();

    if (auto* cell = dynamicDowncast<RenderTableCell>(*this)) {
        auto [tableCellWidth, usedZoom] = cell->styleOrColLogicalWidth();
        if (auto fixedTableCellWidth = tableCellWidth.tryFixed(); fixedTableCellWidth && fixedTableCellWidth->isPositive())
            maxLogicalWidth = std::max(minLogicalWidth, adjustContentBoxLogicalWidthForBoxSizing(tableCellWidth, LayoutUnit { fixedTableCellWidth->resolveZoom(style().usedZoomForLength()) }, 0_lu));
    }

    auto scrollbarWidth = intrinsicScrollbarLogicalWidthIncludingGutter();
    return { minLogicalWidth + scrollbarWidth, maxLogicalWidth + scrollbarWidth };
}

LayoutUnit RenderBlockFlow::columnGap() const
{
    if (style().columnGap().isNormal())
        return LayoutUnit(style().fontDescription().usedSize()); // "1em" is recommended as the normal gap setting. Matches <p> margins.
    return Style::evaluate<LayoutUnit>(style().columnGap(), contentBoxLogicalWidth(), style().usedZoomForLength());
}

bool RenderBlockFlow::willCreateColumns() const
{
    // The following types are not supposed to create multicol context.
    if (isRenderFileUploadControl() || isRenderTextControl() || isRenderListBox())
        return false;
    if (isRenderSVGBlock())
        return false;
    if (style().display() == Style::DisplayType::BlockRuby || style().display() == Style::DisplayType::RubyText)
        return false;
#if ENABLE(MATHML)
    if (isRenderMathMLBlock())
        return false;
#endif // ENABLE(MATHML)

    if (!firstChild())
        return false;

    if (style().pseudoElementType())
        return false;

    // If overflow-y is set to paged-x or paged-y on the body or html element, we'll handle the paginating in the RenderView instead.
    if ((style().overflowY() == Overflow::PagedX || style().overflowY() == Overflow::PagedY) && !(isDocumentElementRenderer() || isBody()))
        return true;

    if (!style().specifiesColumns())
        return false;

    // column-axis with opposite writing direction initiates MultiColumnFlow.
    if (!style().hasInlineColumnAxis())
        return true;

    // Non-auto column-width always initiates MultiColumnFlow.
    if (!style().columnWidth().isAuto())
        return true;
    // Non-auto column-count always initiates MultiColumnFlow (except in iBooks, see bug 314330).
#if PLATFORM(COCOA)
    if (!style().columnCount().isAuto() && (!WTF::CocoaApplication::isAppleBooks() || style().columnCount().tryValue().value() > 1))
#else
    if (!style().columnCount().isAuto())
#endif
        return true;

    ASSERT_NOT_REACHED();
    return false;
}

void RenderBlockFlow::setChildrenInline(bool value)
{
    if (childrenInline() && !value) {
        setLineLayoutPath(UndeterminedPath);
        m_lineLayout = nullptr;
    }

    RenderBlock::setChildrenInline(value);
}

void RenderBlockFlow::layoutBlock(RelayoutChildren relayoutChildren, LayoutUnit)
{
    ASSERT(needsLayout());
    LayoutIntegration::BlockLayout::layoutBlockContainer(*this, relayoutChildren);
}

void RenderBlockFlow::repaintInlineContentAfterLayout(LayoutUnit repaintLogicalTop, LayoutUnit repaintLogicalBottom)
{
    if (repaintLogicalTop == repaintLogicalBottom || (usedStyle().visibility() != UsedVisibility::Visible && !enclosingLayer()->hasVisibleContent()))
        return;

    // FIXME: We could tighten up the left and right invalidation points if the inline content layout filled them in based off the particular lines
    // it had to lay out. We wouldn't need the hasNonVisibleOverflow() hack in that case either.
    LayoutUnit repaintLogicalLeft = logicalLeftVisualOverflow();
    LayoutUnit repaintLogicalRight = logicalRightVisualOverflow();
    if (hasNonVisibleOverflow()) {
        // If we have clipped overflow, we should use layout overflow as well, since visual overflow from lines didn't propagate to our block's overflow.
        // Note the old code did this as well but even for overflow:visible. The addition of hasNonVisibleOverflow() at least tightens up the hack a bit.
        // The inline content layout should compute the entire repaint rect.
        repaintLogicalLeft = std::min(repaintLogicalLeft, logicalLeftLayoutOverflow());
        repaintLogicalRight = std::max(repaintLogicalRight, logicalRightLayoutOverflow());
    }

    LayoutRect repaintRect;
    if (isHorizontalWritingMode())
        repaintRect = LayoutRect(repaintLogicalLeft, repaintLogicalTop, repaintLogicalRight - repaintLogicalLeft, repaintLogicalBottom - repaintLogicalTop);
    else
        repaintRect = LayoutRect(repaintLogicalTop, repaintLogicalLeft, repaintLogicalBottom - repaintLogicalTop, repaintLogicalRight - repaintLogicalLeft);

    if (hasNonVisibleOverflow()) {
        // Adjust repaint rect for scroll offset
        repaintRect.moveBy(-scrollPosition());

        // Don't allow this rect to spill out of our overflow box.
        repaintRect.intersect(LayoutRect(LayoutPoint(), borderBoxSize()));
    }

    // Make sure the rect is still non-empty after intersecting for overflow above
    if (!repaintRect.isEmpty()) {
        repaintRectangle(repaintRect); // We need to do a partial repaint of our content.
        if (hasReflection())
            repaintRectangle(reflectedRect(repaintRect));
    }
}

static bool formattingContextRootIntrinsicLogicalWidthsDependOnOwnHeight(const RenderBlock& formattingContextRoot)
{
    ASSERT(formattingContextRoot.createsNewFormattingContext());

    if (auto* grid = dynamicDowncast<RenderGrid>(formattingContextRoot))
        return grid->intrinsicLogicalWidthsDependOnLogicalHeight();
    if (auto* flexBox = dynamicDowncast<RenderFlexibleBox>(formattingContextRoot)) {
        if (flexBox->intrinsicLogicalWidthsDependOnLogicalHeight())
            return true;
        // Otherwise, the dependency comes from the cross-size override of a stretched aspect-ratio item, which
        // is only applied to a flex item when hasDefiniteCrossSizeForFlexItem(item) is true, which per
        // https://drafts.csswg.org/css-flexbox/#definite-sizes section 9.8.1 requires a single-line
        // flex container:
        //   "If a single-line flex container has a definite cross size, the automatic preferred outer
        //    cross size of any stretched flex items is the flex container's inner cross size (clamped
        //    to the flex item's min and max cross size) and is considered definite."
        // In multi-line containers each line's cross size is driven by its own items, so the
        // container's preferred widths cannot depend on its own height through this mechanism.
        if (FlexFormattingUtils::isMultiline(*flexBox))
            return false;
        if (FlexFormattingUtils::hasStretchedFlexItemWithAspectRatio(*flexBox))
            return true;
    }
    return false;
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendant(RenderBox& descendant)
{
    // Let's not dirty the height percentage descendant when it has an absolutely positioned containing block ancestor. We should be able to dirty such boxes through the regular invalidation logic.
    for (CheckedPtr ancestor = descendant.containingBlock(); ancestor && ancestor != this; ancestor = ancestor->containingBlock()) {
        if (ancestor->isOutOfFlowPositioned())
            return;
    }

    // When the descendant is itself a formatting context root whose preferred widths depend on its own
    // height (e.g. a flex container with a stretched aspect-ratio item that takes a cross-size override
    // from the container), our height change can leave its cached preferred widths stale.
    if (CheckedPtr formattingContextRoot = dynamicDowncast<RenderBlock>(descendant); formattingContextRoot && formattingContextRoot->createsNewFormattingContext()
        && formattingContextRootIntrinsicLogicalWidthsDependOnOwnHeight(*formattingContextRoot))
        descendant.invalidateContentLogicalWidths();

    for (CheckedPtr<RenderElement> renderer = &descendant; renderer && renderer != this && !renderer->normalChildNeedsLayout(); renderer = renderer->container()) {
        renderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer)) {
            // If the width of an image is affected by the height of a child (e.g., an image with an aspect ratio),
            // then we have to dirty preferred widths, since even enclosing blocks can become dirty as a result.
            // (A horizontal flexbox that contains an inline image wrapped in an anonymous block for example.)
            if (renderBox->hasIntrinsicAspectRatio() || renderBox->style().aspectRatio().hasRatio())
                renderBox->invalidateContentLogicalWidths();
            // Also propagate into nested percent-height descendants: a block whose percent-height
            // children themselves have percent-height replaced elements with aspect ratios (e.g.
            // #target -> div[height:100%] -> canvas[height:100%]) needs its own descendants dirtied
            // so that the preferred widths cascade correctly up the tree.
            if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*renderBox))
                blockFlow->dirtyForLayoutFromPercentageHeightDescendants();
        }
    }
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendants()
{
    auto* descendants = percentHeightDescendants();
    if (!descendants)
        return;

    for (CheckedRef descendant : *descendants)
        dirtyForLayoutFromPercentageHeightDescendant(descendant);
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged()
{
    // Without descendants the basis is not needed, and computing it walks up the containing blocks.
    dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged(percentHeightDescendants() ? availableLogicalHeightForPercentageComputation() : std::nullopt);
}

bool RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged(std::optional<LayoutUnit> percentageBasis)
{
    auto* descendants = percentHeightDescendants();
    if (!descendants) {
        // Descendants registered later resolve against the basis at that time, so forget the recorded one.
        if (hasRareBlockFlowData())
            rareBlockFlowData()->m_hasPercentageBasisForDescendants = false;
        return false;
    }

    // Skip the descendants that resolve against this block's percentage basis when it is unchanged since they were last
    // dirtied. Keep dirtying the ones that may depend on something else: those of table cells and of the RenderView (which
    // also holds stretch and -webkit-fill-available boxes that resolve against other blocks), those across a writing-mode
    // change, out-of-flow tables, and in quirks mode those that skipped a non-anonymous containing block.
    auto& rareData = ensureRareBlockFlowData();
    bool percentageBasisIsUnchanged = !isRenderTableCell() && !isRenderView() && rareData.m_hasPercentageBasisForDescendants && rareData.m_percentageBasisForDescendants == percentageBasis;
    rareData.m_percentageBasisForDescendants = percentageBasis;
    rareData.m_hasPercentageBasisForDescendants = true;
    bool inQuirksMode = document().inQuirksMode();

    auto resolvesOnlyAgainstPercentageBasis = [&](const RenderBox& descendant) {
        // See RenderBox::computePercentageLogicalHeightGeneric().
        if (descendant.isRenderTable() && descendant.isOutOfFlowPositioned())
            return false;
        bool isHorizontal = descendant.isHorizontalWritingMode();
        for (CheckedPtr containingBlock = descendant.containingBlock(); containingBlock; containingBlock = containingBlock->containingBlock()) {
            if (containingBlock->isHorizontalWritingMode() != isHorizontal)
                return false;
            if (containingBlock == this)
                return true;
            if (inQuirksMode && !containingBlock->isAnonymous())
                return false;
        }
        return false;
    };

    auto didDirtyDescendant = false;
    for (CheckedRef descendant : *descendants) {
        if (percentageBasisIsUnchanged && resolvesOnlyAgainstPercentageBasis(descendant))
            continue;
        dirtyForLayoutFromPercentageHeightDescendant(descendant);
        didDirtyDescendant = true;
    }
    return didDirtyDescendant;
}

bool RenderBlockFlow::establishesLineClampContainer() const
{
    // "If the box is a multicol container, the behavior is the same as continue: auto."
    // https://drafts.csswg.org/css-overflow-4/#continue
    return LineClampUpdater::shouldDiscardOverflow(*this) && !multiColumnFlow();
}

static inline bool isSkippedContentRootOrSkippedContent(const RenderBlockFlow& blockFlow)
{
    return isSkippedContentRoot(blockFlow) || blockFlow.isSkippedContent();
}

void RenderBlockFlow::simplifiedNormalFlowLayout()
{
    // The block formatting context lays out the content, which only has its overflow recomputed here.
    LayoutIntegration::BlockLayout::simplifiedLayoutOfContent(*this);
}

void RenderBlockFlow::computeAndSetLineLayoutPath()
{
    if (lineLayoutPath() != UndeterminedPath)
        return;
    setLineLayoutPath(InlinePath);
}

LayoutIntegration::LineLayout& RenderBlockFlow::ensureInlineLayout()
{
    if (!inlineLayout())
        m_lineLayout = makeUnique<LayoutIntegration::LineLayout>(*this);
    return *inlineLayout();
}

void RenderBlockFlow::determineLogicalLeftPositionForChild(RenderBox& child, ApplyLayoutDeltaMode applyDelta)
{
    LayoutUnit startPosition = borderAndPaddingStart();
    auto verticalScrollbarWidthClampedToContentBox = std::min<LayoutUnit>(verticalScrollbarWidth(), std::max(0_lu, logicalWidth() - borderAndPaddingLogicalWidth()));
    if ((shouldPlaceVerticalScrollbarOnLeft() || style().scrollbarGutter().isStableBothEdges()) && isHorizontalWritingMode())
        startPosition += (writingMode().isLogicalLeftInlineStart() ? 1 : -1) * verticalScrollbarWidthClampedToContentBox;
    if (style().scrollbarGutter().isStableBothEdges() && !isHorizontalWritingMode())
        startPosition += (writingMode().isLogicalLeftInlineStart() ? 1 : -1) * horizontalScrollbarHeight();
    LayoutUnit totalAvailableLogicalWidth = borderAndPaddingLogicalWidth() + contentBoxLogicalWidth();

    LayoutUnit childMarginStart = marginStartForChild(child);
    LayoutUnit newPosition = startPosition + childMarginStart;

    if (style().textAlign() == Style::TextAlign::WebKitCenter || child.style().marginStart(writingMode()).isAuto())
        newPosition = std::max(newPosition, childMarginStart);

    // justify-self self-alignment shifts a block-level box within its containing
    // block's free inline space. Unlike auto margins and the legacy -webkit-* text-
    // align values (which are folded into the used margins), this is a separate
    // inline offset, so the used margins keep their specified values.
    // https://drafts.csswg.org/css-align-3/#justify-block
    auto inlineOffsetForJustifySelf = [&]() -> LayoutUnit {
        if (child.isAnonymous() || child.isFloatingOrOutOfFlowPositioned() || child.isInline())
            return { };
        if (child.style().marginStart(writingMode()).isAuto() || child.style().marginEnd(writingMode()).isAuto())
            return { };
        auto justifySelf = child.style().justifySelf().resolve(&style());
        if (justifySelf.isNormalStretchOrLegacy())
            return { };
        auto extraSpace = contentBoxLogicalWidth() - logicalWidthForChild(child) - marginStartForChild(child) - marginEndForChild(child);
        if (justifySelf.overflow() == OverflowAlignment::Safe)
            extraSpace = std::max(0_lu, extraSpace);
        return StyleSelfAlignmentData::adjustmentFromStartEdge(extraSpace, justifySelf.position(), LogicalBoxAxis::Inline, writingMode(), child.writingMode());
    };
    newPosition += inlineOffsetForJustifySelf();

    setLogicalLeftForChild(child, writingMode().isLogicalLeftInlineStart() ? newPosition : totalAvailableLogicalWidth - newPosition - logicalWidthForChild(child), applyDelta);
}

bool RenderBlockFlow::childrenPreventSelfCollapsing() const
{
    if (!childrenInline())
        return RenderBlock::childrenPreventSelfCollapsing();

    if (inlineLayout())
        return !inlineLayout()->isSelfCollapsingContent();

    // Containers with no children.
    return false;
}

void RenderBlockFlow::setMaxMarginBeforeValues(LayoutUnit pos, LayoutUnit neg)
{
    if (!hasRareBlockFlowData()) {
        if (pos == RenderBlockFlowRareData::positiveMarginBeforeDefault(*this) && neg == RenderBlockFlowRareData::negativeMarginBeforeDefault(*this))
            return;
        materializeRareBlockFlowData();
    }

    rareBlockFlowData()->m_margins.setPositiveMarginBefore(pos);
    rareBlockFlowData()->m_margins.setNegativeMarginBefore(neg);
}

void RenderBlockFlow::setMaxMarginAfterValues(LayoutUnit pos, LayoutUnit neg)
{
    if (!hasRareBlockFlowData()) {
        if (pos == RenderBlockFlowRareData::positiveMarginAfterDefault(*this) && neg == RenderBlockFlowRareData::negativeMarginAfterDefault(*this))
            return;
        materializeRareBlockFlowData();
    }

    rareBlockFlowData()->m_margins.setPositiveMarginAfter(pos);
    rareBlockFlowData()->m_margins.setNegativeMarginAfter(neg);
}

bool RenderBlockFlow::isChildEligibleForMarginTrim(Style::MarginTrimSide marginTrimSide, const RenderBox& child) const
{
    ASSERT(style().marginTrim().contains(marginTrimSide));
    if (!child.style().display().isBlockType())
        return false;
    // https://drafts.csswg.org/css-box-4/#margin-trim-block
    // 3.3.1. Trimming Block Container Content
    // For block containers specifically, margin-trim discards:
    switch (marginTrimSide) {
    case Style::MarginTrimSide::BlockStart:
        // The block-start margin of a block-level first child, when trimming at the block-start edge.
        return firstInFlowChildBox() == &child;
    case Style::MarginTrimSide::BlockEnd:
        // The block-end margin of a block-level last child, when trimming at the block-end edge.
        return lastInFlowChildBox() == &child;
    }
    ASSERT_NOT_REACHED();
    return false;
}

LayoutUnit RenderBlockFlow::pageLogicalTopForOffset(LayoutUnit offset) const
{
    // Unsplittable objects clear out the pageLogicalHeight in the layout state as a way of signaling that no
    // pagination should occur. Therefore we have to check this first and bail if the value has been set to 0.
    auto* layoutState = view().frameView().layoutContext().layoutState();
    LayoutUnit pageLogicalHeight = layoutState->pageLogicalHeight();
    if (!pageLogicalHeight)
        return 0;

    LayoutUnit firstPageLogicalTop = isHorizontalWritingMode() ? layoutState->pageOffset().height() : layoutState->pageOffset().width();
    LayoutUnit blockLogicalTop = isHorizontalWritingMode() ? layoutState->layoutOffset().height() : layoutState->layoutOffset().width();

    LayoutUnit cumulativeOffset = offset + blockLogicalTop;
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return firstPageLogicalTop + fragmentedFlow->pageLogicalTopForOffset(cumulativeOffset - firstPageLogicalTop);

    return cumulativeOffset - roundToInt(cumulativeOffset - firstPageLogicalTop) % roundToInt(pageLogicalHeight);
}

LayoutUnit RenderBlockFlow::pageLogicalHeightForOffset(LayoutUnit offset) const
{
    // Unsplittable objects clear out the pageLogicalHeight in the layout state as a way of signaling that no
    // pagination should occur. Therefore we have to check this first and bail if the value has been set to 0.
    LayoutUnit pageLogicalHeight = view().frameView().layoutContext().layoutState()->pageLogicalHeight();
    if (!pageLogicalHeight)
        return 0;
    
    // Now check for a flow thread.
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return fragmentedFlow->pageLogicalHeightForOffset(offset + offsetFromLogicalTopOfFirstPage());
    return pageLogicalHeight;
}

LayoutUnit RenderBlockFlow::pageRemainingLogicalHeightForOffset(LayoutUnit offset, PageBoundaryRule pageBoundaryRule) const
{
    offset += offsetFromLogicalTopOfFirstPage();

    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return fragmentedFlow->pageRemainingLogicalHeightForOffset(offset, pageBoundaryRule);

    LayoutUnit pageLogicalHeight = view().frameView().layoutContext().layoutState()->pageLogicalHeight();
    LayoutUnit remainingHeight = pageLogicalHeight - intMod(offset, pageLogicalHeight);
    if (pageBoundaryRule == IncludePageBoundary) {
        // If includeBoundaryPoint is true the line exactly on the top edge of a
        // column will act as being part of the previous column.
        remainingHeight = intMod(remainingHeight, pageLogicalHeight);
    }
    return remainingHeight;
}

void RenderBlockFlow::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RenderBlock::styleDidChange(diff, oldStyle);

    if (diff == Style::DifferenceResult::Layout && selfNeedsLayout() && childrenInline()) {
        for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance())
            protect(walker.current())->invalidateContentLogicalWidths();
    }

    if (multiColumnFlow())
        updateStylesForColumnChildren(oldStyle);
}

void RenderBlockFlow::updateStylesForColumnChildren(const Style::ComputedStyle* oldStyle)
{
    auto columnsNeedLayout = oldStyle && (oldStyle->columnCount() != style().columnCount() || oldStyle->columnWidth() != style().columnWidth());
    // The block formatting context trims the margins at the edges of the flow's content with the container's margin-trim (css-box-4 §3.3).
    auto flowNeedsLayout = oldStyle && oldStyle->marginTrim() != style().marginTrim();
    for (CheckedPtr child = firstChildBox(); child && (child->isRenderFragmentedFlow() || child->isRenderMultiColumnSet()); child = child->nextSiblingBox()) {
        child->setStyle(Style::ComputedStyle::createAnonymousStyleWithDisplay(protect(style()), Style::DisplayType::BlockFlow));
        if (columnsNeedLayout)
            child->setNeedsLayoutAndInvalidateContentLogicalWidths();
        else if (flowNeedsLayout && child->isRenderFragmentedFlow())
            child->setNeedsLayout();
    }
}

void RenderBlockFlow::styleWillChange(Style::Difference diff, const Style::ComputedStyle& newStyle)
{
    // FIXME: It is highly unlikely that a style mutation has effect on both the formatting context the box lives in
    // and the one it establishes but calling only one would require to come up with a list of properties that only affects one or the other.
    if (hasInitializedStyle() && diff >= Style::DifferenceResult::Repaint) {
        if (CheckedPtr inlineLayout = this->inlineLayout())
            inlineLayout->rootStyleWillChange(*this, newStyle);
    }

    RenderBlock::styleWillChange(diff, newStyle);
}

void RenderBlockFlow::computeInFlowOverflow(LayoutRect contentArea, OptionSet<ComputeOverflowOptions> options)
{
    RenderBlock::computeInFlowOverflow(contentArea, options);

    // The block formatting context leaves a float to its containing block, which paints it and takes it in its overflow (css-overflow-3 §3.3),
    // and so its ancestors do too.
    for (auto& renderer : floatsPlacedByBlockFormattingContext()) {
        addOverflowFromFloatBox(renderer, renderer->locationOffset());
        // Painting and hit testing reach the floats of this block through its ink overflow, also a float with a layer of its own, which can
        // stop painting itself without this block being laid out again.
        if (renderer->hasSelfPaintingLayer() && !enclosingFragmentedFlow() && !paintContainmentApplies() && !hasPotentiallyScrollableOverflow()) {
            auto inkOverflowRect = renderer->visualOverflowRectForPropagation(writingMode());
            inkOverflowRect.move(renderer->locationOffset());
            addVisualOverflow(inkOverflowRect);
        }
    }
}

Vector<CheckedRef<RenderBox>> RenderBlockFlow::floatsPlacedByBlockFormattingContext() const
{
    auto floats = Vector<CheckedRef<RenderBox>> { };
    if (!childrenInline()) {
        for (CheckedPtr child = firstChildBox(); child; child = child->nextSiblingBox()) {
            if (child->isFloating())
                floats.append(*child);
        }
        return floats;
    }
    if (!m_lineLayout || !m_lineLayout->hasFloatsInContent())
        return floats;
    // In tree order, which the placed floats are not in once a negative margin puts a float past another one (PlacedFloats::add).
    for (CheckedPtr descendant = firstChild(); descendant;) {
        if (descendant->isFloating())
            floats.append(downcast<RenderBox>(*descendant));
        descendant = descendant->isInlineBox() ? descendant->nextInPreOrder(this) : descendant->nextInPreOrderAfterChildren(this);
    }
    return floats;
}

LayoutUnit RenderBlockFlow::lowestFloatLogicalBottomIncludingFloatsPlacedByBlockFormattingContext() const
{
    auto lowestFloatBottom = LayoutUnit { };
    for (auto& floatBox : floatsPlacedByBlockFormattingContext())
        lowestFloatBottom = std::max(lowestFloatBottom, logicalTopForChild(floatBox) + logicalHeightForChild(floatBox) + marginAfterForChild(floatBox));
    for (CheckedRef child : childrenOfType<RenderBlockFlow>(*this)) {
        if (!child->isFloatingOrOutOfFlowPositioned() && !child->createsNewFormattingContext())
            lowestFloatBottom = std::max(lowestFloatBottom, logicalTopForChild(child) + child->lowestFloatLogicalBottomIncludingFloatsPlacedByBlockFormattingContext());
    }
    return lowestFloatBottom;
}

LayoutUnit RenderBlockFlow::logicalLeftFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const
{
    return lineOffsetFromFloatsPlacedByBlockFormattingContext(true, logicalTop, fixedOffset, logicalHeight);
}

LayoutUnit RenderBlockFlow::logicalRightFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const
{
    return lineOffsetFromFloatsPlacedByBlockFormattingContext(false, logicalTop, fixedOffset, logicalHeight);
}

static const RenderBlockFlow& formattingContextRootOf(const RenderBlockFlow& blockContainer)
{
    if (blockContainer.createsNewFormattingContext())
        return blockContainer;
    CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(blockContainer.containingBlock());
    return containingBlock ? formattingContextRootOf(*containingBlock) : blockContainer;
}

bool RenderBlockFlow::hasFloatsPlacedByBlockFormattingContextInFormattingContext() const
{
    return view().frameView().layoutContext().hasFloatsPlacedByBlockFormattingContext(formattingContextRootOf(*this));
}

// The line-left or line-right edge of the space the floats the block formatting context placed in its formatting context leave beside a line of
// the block, in the logical coordinates of the block, which shares the writing mode of the formatting context.
LayoutUnit RenderBlockFlow::lineOffsetFromFloatsPlacedByBlockFormattingContext(bool isLineLeft, LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const
{
    if (!hasFloatsPlacedByBlockFormattingContextInFormattingContext())
        return fixedOffset;
    CheckedRef root = formattingContextRootOf(*this);
    auto logicalLocationInRoot = [&](const RenderBox& box) {
        auto location = LayoutPoint { };
        for (CheckedPtr<const RenderBox> current = &box; current && current != root.ptr();) {
            CheckedPtr containingBlock = current->containingBlock();
            if (!containingBlock)
                break;
            location.move(containingBlock->logicalLeftForChild(*current), containingBlock->logicalTopForChild(*current));
            current = WTF::move(containingBlock);
        }
        return location;
    };
    auto blockLocation = logicalLocationInRoot(*this);
    auto offset = fixedOffset;
    // The block containers of the formatting context, and the inline boxes in their content, but not what establishes a formatting context
    // of its own, floats included.
    for (CheckedPtr<const RenderObject> descendant = root.ptr(); descendant;) {
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(*descendant);
        auto isInFormattingContext = descendant == root.ptr() || (blockContainer && !blockContainer->createsNewFormattingContext() && !blockContainer->isFloatingOrOutOfFlowPositioned());
        if (!isInFormattingContext && !descendant->isInlineBox()) {
            descendant = descendant->nextInPreOrderAfterChildren(root.ptr());
            continue;
        }
        if (blockContainer) {
            auto containerLocation = logicalLocationInRoot(*blockContainer);
            auto writingMode = blockContainer->writingMode();
            for (auto& floatBox : blockContainer->floatsPlacedByBlockFormattingContext()) {
                if (floatBox->isLegacyRenderSVGRoot() || floatBox->usedStyle().floating() == UsedFloat::None)
                    continue;
                auto marginBoxLogicalTop = containerLocation.y() + blockContainer->logicalTopForChild(floatBox) - blockContainer->marginBeforeForChild(floatBox) - blockLocation.y();
                auto marginBoxLogicalBottom = marginBoxLogicalTop + blockContainer->marginBeforeForChild(floatBox) + blockContainer->logicalHeightForChild(floatBox) + blockContainer->marginAfterForChild(floatBox);
                auto intersectsLine = logicalHeight ? marginBoxLogicalTop < logicalTop + logicalHeight && marginBoxLogicalBottom > logicalTop : marginBoxLogicalTop <= logicalTop && marginBoxLogicalBottom > logicalTop;
                if (!intersectsLine || (floatBox->usedStyle().floating() == UsedFloat::Left) != isLineLeft)
                    continue;
                auto marginBoxLogicalLeft = containerLocation.x() + blockContainer->logicalLeftForChild(floatBox) - floatBox->marginLogicalLeft(writingMode) - blockLocation.x();
                auto marginBoxLogicalRight = marginBoxLogicalLeft + floatBox->marginLogicalLeft(writingMode) + blockContainer->logicalWidthForChild(floatBox) + floatBox->marginLogicalRight(writingMode);
                offset = isLineLeft ? std::max(offset, marginBoxLogicalRight) : std::min(offset, marginBoxLogicalLeft);
            }
        }
        descendant = descendant->nextInPreOrder(root.ptr());
    }
    return offset;
}

void RenderBlockFlow::markAllDescendantsWithFloatsForLayout(RenderBox* floatToRemove, bool inLayout)
{
    if (!everHadLayout())
        return;

    MarkingBehavior markParents = inLayout ? MarkingBehavior::OnlyThis : MarkingBehavior::ContainingBlockChain;
    setChildNeedsLayout(markParents);

    if (floatToRemove) {
        if (isSkippedContentRootOrSkippedContent(*this))
            clearNeedsLayout(HadSkippedLayout::Yes);
    } else if (childrenInline())
        return;

    // Iterate over our block children and mark them as needed.
    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        CheckedPtr block = dynamicDowncast<RenderBlock>(walker.current());
        if (!block)
            continue;

        if (!floatToRemove && block->isFloatingOrOutOfFlowPositioned())
            continue;
        CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*block);
        if (!blockFlow) {
            if (block->shrinkToAvoidFloats() && block->everHadLayout())
                block->setChildNeedsLayout(markParents);
            continue;
        }
        if (isSkippedContentRootOrSkippedContent(*blockFlow) || blockFlow->shrinkToAvoidFloats())
            blockFlow->markAllDescendantsWithFloatsForLayout(floatToRemove, inLayout);
    }
}

void RenderBlockFlow::markSiblingsWithFloatsForLayout(RenderBox& floatToRemove)
{
    ASSERT(floatToRemove.isFloating());
    for (CheckedPtr nextSibling = this->nextSibling(); nextSibling; nextSibling = nextSibling->nextSibling()) {
        if (CheckedPtr nextSiblingBlockFlow = dynamicDowncast<RenderBlockFlow>(*nextSibling); nextSiblingBlockFlow && isSkippedContentRootOrSkippedContent(*nextSiblingBlockFlow))
            nextSiblingBlockFlow->markAllDescendantsWithFloatsForLayout(&floatToRemove);
    }
}

void RenderBlockFlow::addOverflowFromInlineChildren()
{
    if (inlineLayout())
        inlineLayout()->collectOverflow();
}

void RenderBlockFlow::addOverflowFromInFlowChildren(OptionSet<ComputeOverflowOptions> options)
{
    if (childrenInline()) {
        addOverflowFromInlineChildren();

        // If this block is flowed inside a flow thread, make sure its overflow is propagated to the containing fragments.
        if (m_overflow) {
            if (CheckedPtr flow = enclosingFragmentedFlow())
                flow->addFragmentsVisualOverflow(*this, m_overflow->visualOverflowRect());
        }
    } else
        RenderBlock::addOverflowFromInFlowChildren(options);
}

static float lineHeightForEmptyContent(auto& style)
{
    auto& fontMetrics = style.metricsOfPrimaryFont();
    auto ascent = fontMetrics.ascent();
    auto fontHeight = fontMetrics.height();
    return ascent + (style.usedLineHeight() - fontHeight) / 2.f;
}

std::optional<LayoutUnit> RenderBlockFlow::firstLineBaseline() const
{
    if (isWritingModeRoot() && !isGridItem() && !isFlexItem())
        return { };

    if (shouldApplyLayoutContainment())
        return { };

    if (!childrenInline())
        return RenderBlock::firstLineBaseline();

    if (auto* lineLayout = this->inlineLayout())
        return lineLayout->firstLineBaseline();

    if (hasLineIfEmpty())
        return LayoutUnit { borderAndPaddingBefore() + lineHeightForEmptyContent(firstLineStyle()) };

    return { };
}

std::optional<LayoutUnit> RenderBlockFlow::lastLineBaseline() const
{
    if (isWritingModeRoot() && !isGridItem() && !isFlexItem())
        return { };

    if (shouldApplyLayoutContainment())
        return { };

    if (!childrenInline())
        return RenderBlock::lastLineBaseline();

    if (auto* lineLayout = this->inlineLayout())
        return lineLayout->lastLineBaseline();

    if (hasLineIfEmpty())
        return LayoutUnit { borderAndPaddingBefore() + lineHeightForEmptyContent(style()) };

    return { };
}

LayoutUnit RenderBlockFlow::adjustEnclosingTopForPrecedingBlock(LayoutUnit top) const
{
    if (selectionState() != RenderObject::HighlightState::Inside && selectionState() != RenderObject::HighlightState::End)
        return top;

    if (isSelectionRoot())
        return top;

    LayoutSize offsetToBlockBefore;

    auto blockBeforeWithinSelectionRoot = [&] -> CheckedPtr<const RenderBlockFlow> {
        CheckedPtr<const RenderElement> object = this;
        CheckedPtr<const RenderObject> sibling;
        do {
            sibling = object->previousInFlowSibling();
            while (sibling) {
                CheckedPtr siblingBlock = dynamicDowncast<RenderBlock>(*sibling);
                if (siblingBlock && !siblingBlock->isSelectionRoot())
                    break;
                sibling = sibling->previousInFlowSibling();
            }

            CheckedRef objectBlock = downcast<RenderBlock>(*object);
            offsetToBlockBefore -= LayoutSize(objectBlock->logicalLeft(), objectBlock->logicalTop());
            object = object->parent();
        } while (!sibling && is<RenderBlock>(object) && !downcast<RenderBlock>(*object).isSelectionRoot());

        if (!sibling)
            return nullptr;

        CheckedPtr beforeBlock = downcast<RenderBlock>(sibling);

        offsetToBlockBefore += LayoutSize(beforeBlock->logicalLeft(), beforeBlock->logicalTop());

        CheckedPtr child = beforeBlock->lastChild();
        while (auto* childBlock = dynamicDowncast<RenderBlock>(child)) {
            beforeBlock = childBlock;
            offsetToBlockBefore += LayoutSize(beforeBlock->logicalLeft(), beforeBlock->logicalTop());
            child = beforeBlock->lastChild();
        }
        return dynamicDowncast<RenderBlockFlow>(beforeBlock);
    };

    CheckedPtr blockBefore = blockBeforeWithinSelectionRoot();
    if (!blockBefore)
        return top;

    // Do not adjust blocks sharing the same line.
    if (!offsetToBlockBefore.height())
        return top;

    if (auto lastLineBox = InlineIterator::lastLineBoxFor(*blockBefore)) {
        auto lastLineSelectionState = LineSelection::selectionState(*lastLineBox);
        if (lastLineSelectionState != RenderObject::HighlightState::Inside && lastLineSelectionState != RenderObject::HighlightState::Start)
            return top;

        auto lastLineSelectionBottom = LineSelection::logicalBottom(*lastLineBox) + offsetToBlockBefore.height();
        top = std::max(top, LayoutUnit { lastLineSelectionBottom });
    }
    return top;
}

GapRects RenderBlockFlow::inlineSelectionGaps(RenderBlock& rootBlock, const LayoutPoint& rootBlockPhysicalPosition, const LayoutSize& offsetFromRootBlock,
    LayoutUnit& lastLogicalTop, LayoutUnit& lastLogicalLeft, LayoutUnit& lastLogicalRight, const LogicalSelectionOffsetCaches& cache, const PaintInfo* paintInfo)
{
    ASSERT(!isSkippedContent());

    auto updateLastLogicalValues = [&](auto logicalTop, auto logicalLeft, auto logicalRight) {
        lastLogicalTop = logicalTop;
        lastLogicalLeft = logicalLeft;
        lastLogicalRight = logicalRight;
    };

    bool containsStart = selectionState() == HighlightState::Start || selectionState() == HighlightState::Both;
    if (isSkippedContentRoot(*this)) {
        if (containsStart)
            updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + logicalHeight(), logicalLeftOffsetForContent(), logicalRightOffsetForContent());
        return { };
    }

    // A line carrying nothing but a block level box still has gaps to fill: that box's own, and the ones beside it.
    auto hasInlineContent = inlineLayout() && inlineLayout()->hasContentfulInlineOrBlockLine();
    if (!hasInlineContent) {
        // Update our lastLogicalTop to be the bottom of the block. <hr>s or empty blocks with height can trip this case.
        if (containsStart)
            updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + logicalHeight(), logicalLeftSelectionOffset(rootBlock, logicalHeight(), cache), logicalRightSelectionOffset(rootBlock, logicalHeight(), cache));
        return { };
    }

    auto hasSelectedChildren = [&](const InlineIterator::LineBoxIterator& lineBox) {
        return LineSelection::selectionState(*lineBox) != RenderObject::HighlightState::None;
    };

    auto lineSelectionGap = [&](const InlineIterator::LineBoxIterator& lineBox, LayoutUnit selTop, LayoutUnit selHeight) -> GapRects {
        auto lineState = LineSelection::selectionState(*lineBox);

        bool leftGap, rightGap;
        getSelectionGapInfo(lineState, leftGap, rightGap);

        GapRects result;

        auto firstSelectedBox = [&] -> InlineIterator::LeafBoxIterator {
            for (auto& box : lineBox->leafBoxes()) {
                if (box.selectionState() != RenderObject::HighlightState::None)
                    return box;
            }
            return { };
        }();

        auto lastSelectedBox = [&] -> InlineIterator::LeafBoxIterator {
            for (auto& box : lineBox->leafBoxes() | std::views::reverse) {
                if (box.selectionState() != RenderObject::HighlightState::None)
                    return box;
            }
            return { };
        }();

        // The selected text's own background meets these gaps at the box edges, so take them the same way TextBoxPainter does.
        auto boxLogicalRect = [](const InlineIterator::LeafBoxIterator& box) {
            return LineSelection::logicalRectForPainting(box->logicalRectIgnoringInlineDirection());
        };

        if (leftGap) {
            result.uniteLeft(logicalLeftSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, protect(firstSelectedBox->renderer().parent()).get(), boxLogicalRect(firstSelectedBox).x(),
                selTop, selHeight, cache, paintInfo));
        }
        if (rightGap) {
            result.uniteRight(logicalRightSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, protect(lastSelectedBox->renderer().parent()).get(), boxLogicalRect(lastSelectedBox).maxX(),
                selTop, selHeight, cache, paintInfo));
        }

        // When dealing with bidi text, a non-contiguous selection region is possible.
        // e.g. The logical text aaaAAAbbb (capitals denote RTL text and non-capitals LTR) is layed out
        // visually as 3 text runs |aaa|bbb|AAA| if we select 4 characters from the start of the text the
        // selection will look like (underline denotes selection):
        // |aaa|bbb|AAA|
        //  ___       _
        // We can see that the |bbb| run is not part of the selection while the runs around it are.
        if (firstSelectedBox && firstSelectedBox != lastSelectedBox) {
            // Now fill in any gaps on the line that occurred between two selected elements.
            auto lastLogicalLeft = boxLogicalRect(firstSelectedBox).maxX();
            bool isPreviousBoxSelected = firstSelectedBox->selectionState() != RenderObject::HighlightState::None;
            for (auto box = firstSelectedBox; box; box.traverseLineRightwardOnLine()) {
                if (box->selectionState() != RenderObject::HighlightState::None) {
                    auto selectedBoxLogicalRect = boxLogicalRect(box);
                    LayoutRect logicalRect { lastLogicalLeft, selTop, selectedBoxLogicalRect.x() - lastLogicalLeft, selHeight };
                    logicalRect.move(isHorizontalWritingMode() ? offsetFromRootBlock : LayoutSize(offsetFromRootBlock.height(), offsetFromRootBlock.width()));
                    LayoutRect gapRect = rootBlock.logicalRectToPhysicalRect(rootBlockPhysicalPosition, logicalRect);
                    if (isPreviousBoxSelected && gapRect.width() > 0 && gapRect.height() > 0) {
                        if (paintInfo && box->renderer().parent()->usedStyle().visibility() == UsedVisibility::Visible)
                            paintInfo->context().fillRect(snapRectToDevicePixels(gapRect, document().deviceScaleFactor()), protect(box->renderer().parent())->selectionBackgroundColor());
                        // VisibleSelection may be non-contiguous, see comment above.
                        result.uniteCenter(gapRect);
                    }
                    lastLogicalLeft = selectedBoxLogicalRect.maxX();
                }
                if (box == lastSelectedBox)
                    break;
                isPreviousBoxSelected = box->selectionState() != RenderObject::HighlightState::None;
            }
        }

        return result;
    };

    auto childCache = LogicalSelectionOffsetCaches { *this, cache };

    InlineIterator::LineBoxIterator lastSelectedLineBox;
    auto lineBox = InlineIterator::firstLineBoxFor(*this);
    for (; lineBox && !hasSelectedChildren(lineBox); lineBox.traverseNext()) { }

    GapRects result;

    // Now paint the gaps for the lines.
    for (; lineBox && hasSelectedChildren(lineBox); lineBox.traverseNext()) {
        auto lineSelectionRect = LineSelection::logicalRectForPainting({ FloatPoint { lineBox->contentLogicalLeft(), LineSelection::logicalTopAdjustedForPrecedingBlock(*lineBox) },
            FloatPoint { lineBox->contentLogicalRight(), LineSelection::logicalBottom(*lineBox) } });
        auto selectionTop = lineSelectionRect.y();
        auto selectionHeight = lineSelectionRect.height();

        auto lineState = LineSelection::selectionState(*lineBox);

        CheckedPtr blockContainerWithOwnGaps = [&] -> CheckedPtr<RenderBlock> {
            // A block level box on a line that lays out content of its own fills its own gaps, so ask it for them
            // instead of filling gaps around it, the way blockSelectionGaps chooses between the two per block child.
            auto blockLevelBox = lineBox->blockLevelBox();
            if (!blockLevelBox || blockLevelBox->selectionState() == RenderObject::HighlightState::None)
                return { };
            CheckedPtr blockContainer = dynamicDowncast<RenderBlock>(const_cast<RenderObject&>(blockLevelBox->renderer()));
            if (!blockContainer || blockContainer->shouldPaintSelectionGaps() || blockContainer->canBeSelectionLeaf())
                return { };
            return blockContainer;
        }();

        // Fill the gap above this line the way the block path fills the gap above a block level child, from the
        // bottom of the content before it. The first selected line has no content of ours above it, so it keeps
        // deferring to whoever laid out what precedes us.
        auto fillGapAboveLine = [&] {
            if (blockContainerWithOwnGaps)
                return false;
            if (lastSelectedLineBox)
                return lineState == RenderObject::HighlightState::End || lineState == RenderObject::HighlightState::Inside;
            return !containsStart && selectionState() != HighlightState::Start && selectionState() != HighlightState::Both;
        };
        if (fillGapAboveLine())
            result.uniteCenter(blockSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, lastLogicalTop, lastLogicalLeft, lastLogicalRight, selectionTop, cache, paintInfo));

        auto logicalRect = lineSelectionRect;
        logicalRect.move(isHorizontalWritingMode() ? offsetFromRootBlock : offsetFromRootBlock.transposedSize());
        LayoutRect physicalRect = rootBlock.logicalRectToPhysicalRect(rootBlockPhysicalPosition, logicalRect);
        if (blockContainerWithOwnGaps) {
            result.unite(blockContainerWithOwnGaps->selectionGaps(rootBlock, rootBlockPhysicalPosition,
                LayoutSize(offsetFromRootBlock.width() + blockContainerWithOwnGaps->x(), offsetFromRootBlock.height() + blockContainerWithOwnGaps->y()),
                lastLogicalTop, lastLogicalLeft, lastLogicalRight, childCache, paintInfo));
        } else if (!paintInfo || (isHorizontalWritingMode() && physicalRect.y() < paintInfo->rect.maxY() && physicalRect.maxY() > paintInfo->rect.y())
            || (!isHorizontalWritingMode() && physicalRect.x() < paintInfo->rect.maxX() && physicalRect.maxX() > paintInfo->rect.x()))
            result.unite(lineSelectionGap(lineBox, selectionTop, selectionHeight));

        // Fill the bottom of this line forward so the next line's gap starts from it. The block path does the same
        // per block level child; updating only after the loop leaves every line but the first with a stale value.
        auto lineSelectionBottom = LayoutUnit { LineSelection::logicalBottom(*lineBox) };
        updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + lineSelectionBottom,
            logicalLeftSelectionOffset(rootBlock, lineSelectionBottom, cache), logicalRightSelectionOffset(rootBlock, lineSelectionBottom, cache));

        lastSelectedLineBox = lineBox;
    }

    if (containsStart && !lastSelectedLineBox) {
        // VisibleSelection must start just after our last line.
        lastSelectedLineBox = InlineIterator::lastLineBoxFor(*this);
    }

    if (lastSelectedLineBox && selectionState() != HighlightState::End && selectionState() != HighlightState::Both) {
        // Update our lastY to be the bottom of the last selected line.
        auto lastLineSelectionBottom = LayoutUnit { LineSelection::logicalBottom(*lastSelectedLineBox) };
        updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + lastLineSelectionBottom, logicalLeftSelectionOffset(rootBlock, lastLineSelectionBottom, cache), logicalRightSelectionOffset(rootBlock, lastLineSelectionBottom, cache));
    }
    return result;
}

void RenderBlockFlow::setMultiColumnFlow(RenderMultiColumnFlow& fragmentedFlow)
{
    ASSERT(!hasRareBlockFlowData() || !rareBlockFlowData()->m_multiColumnFlow);
    ensureRareBlockFlowData().m_multiColumnFlow = fragmentedFlow;
}

void RenderBlockFlow::clearMultiColumnFlow()
{
    ASSERT(hasRareBlockFlowData());
    ASSERT(rareBlockFlowData()->m_multiColumnFlow);
    rareBlockFlowData()->m_multiColumnFlow = { };
}

int RenderBlockFlow::lineCount() const
{
    if (!childrenInline()) {
        ASSERT_NOT_REACHED();
        return 0;
    }
    if (inlineLayout())
        return inlineLayout()->lineCount();

    return 0;
}

bool RenderBlockFlow::containsNonZeroBidiLevel() const
{
    for (auto& lineBox : InlineIterator::lineBoxesFor(*this)) {
        for (auto& box : lineBox.leafBoxes()) {
            if (box.bidiLevel())
                return true;
        }
    }
    return false;
}

static Position positionForRun(const RenderBlockFlow& flow, InlineIterator::BoxIterator box, bool start)
{
    if (!box)
        return Position();

    if (!box->renderer().nonPseudoNode())
        return makeDeprecatedLegacyPosition(flow.nonPseudoElement(), start ? flow.caretMinOffset() : flow.caretMaxOffset());

    if (!box->isText()) {
        CheckedRef renderer = box->renderer();
        return makeDeprecatedLegacyPosition(renderer->nonPseudoNode(), start ? renderer->caretMinOffset() : renderer->caretMaxOffset());
    }

    auto textBox = InlineIterator::TextBoxIterator { box };
    return makeDeprecatedLegacyPosition(textBox->renderer().nonPseudoNode(), start ? textBox->start() : textBox->end());
}

RenderText* RenderBlockFlow::findClosestTextAtAbsolutePoint(const FloatPoint& point)
{
    // A light, non-recursive version of RenderBlock::positionForCoordinates that looks at
    // whether a point lies within the gaps between its root line boxes, to be called against
    // a node returned from elementAtPoint. We make the assumption that either the node or one
    // of its immediate children contains the root line boxes in question.
    // See <rdar://problem/6824650> for context.
    
    RenderBlock* block = this;
    
    FloatPoint localPoint = block->absoluteToLocal(point);
    
    if (!block->childrenInline()) {
        // Look among our immediate children for an alternate box that contains the point.
        for (RenderBox* child = block->firstChildBox(); child; child = child->nextSiblingBox()) {
            if (!child->borderBoxHeight() || child->usedStyle().visibility() != UsedVisibility::Visible || child->isFloatingOrOutOfFlowPositioned())
                continue;
            float top = child->y();
            
            RenderBox* nextChild = child->nextSiblingBox();
            while (nextChild && nextChild->isFloatingOrOutOfFlowPositioned())
                nextChild = nextChild->nextSiblingBox();
            if (!nextChild) {
                if (localPoint.y() >= top) {
                    block = downcast<RenderBlock>(child);
                    break;
                }
                continue;
            }
            
            float bottom = nextChild->y();
            
            if (localPoint.y() >= top && localPoint.y() < bottom) {
                if (auto* childAsBlock = dynamicDowncast<RenderBlock>(*child)) {
                    block = childAsBlock;
                    break;
                }
            }
        }
        
        if (!block->childrenInline())
            return nullptr;
        
        localPoint = block->absoluteToLocal(point);
    }
    
    CheckedRef blockFlow = downcast<RenderBlockFlow>(*block);
    
    // Only check the gaps between the root line boxes. We deliberately ignore overflow because
    // experience has shown that hit tests on an exploded text node can fail when within the
    // overflow fragment.
    auto previousRootInlineBoxBottom = std::optional<float> { };
    for (auto& box : InlineIterator::rootInlineBoxesFor(blockFlow)) {
        if (previousRootInlineBoxBottom) {
            if (localPoint.y() < *previousRootInlineBoxBottom)
                return nullptr;

            if (localPoint.y() > *previousRootInlineBoxBottom && localPoint.y() < box.logicalTop()) {
                if (auto closestBox = closestBoxForHorizontalPosition(box.lineBox(), localPoint.x())) {
                    if (auto* textRenderer = dynamicDowncast<RenderText>(closestBox->renderer())) {
                        return const_cast<RenderText*>(textRenderer);
                    }
                }
            }
        }
        previousRootInlineBoxBottom = box.logicalBottom();
    }
    return nullptr;
}

PositionWithAffinity RenderBlockFlow::positionForPointWithInlineChildren(const LayoutPoint& pointInLogicalContents, HitTestSource source)
{
    ASSERT(childrenInline());

    auto firstLineBox = InlineIterator::firstLineBoxFor(*this);

    if (!firstLineBox)
        return createPositionWithAffinity(0, Affinity::Downstream);

    bool linesAreFlipped = writingMode().isLineInverted();
    // Hit testing includes a box's physical top and left edges, which are its block-end edges in vertical-rl and horizontal-bt.
    bool boxesIncludeBlockEndEdge = writingMode().isBlockFlipped();

    // look for the closest line box in the root box which is at the passed-in y coordinate
    InlineIterator::LeafBoxIterator closestBox;
    InlineIterator::LineBoxIterator firstLineBoxWithChildren;
    InlineIterator::LineBoxIterator lastLineBoxWithChildren;
    for (auto lineBox = firstLineBox; lineBox; lineBox.traverseNext()) {
        if (!lineBox->lineLeftmostLeafBox())
            continue;
        if (!firstLineBoxWithChildren)
            firstLineBoxWithChildren = lineBox;

        if (!linesAreFlipped && lineBox->isFirstAfterPageBreak()
            && (pointInLogicalContents.y() < lineBox->logicalTop() || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == lineBox->logicalTop())))
            break;

        lastLineBoxWithChildren = lineBox;

        // check if this root line box is located at this y coordinate
        auto lineBottom = lineBox->contentLogicalBottomAdjustedForFollowingLineBox();
        if (pointInLogicalContents.y() < lineBottom || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == lineBottom)) {
            if (linesAreFlipped) {
                auto nextLineBoxWithChildren = lineBox->next();
                while (nextLineBoxWithChildren && !nextLineBoxWithChildren->lineLeftmostLeafBox())
                    nextLineBoxWithChildren.traverseNext();

                if (nextLineBoxWithChildren && nextLineBoxWithChildren->isFirstAfterPageBreak()
                    && (pointInLogicalContents.y() > nextLineBoxWithChildren->logicalTop() || (!boxesIncludeBlockEndEdge && pointInLogicalContents.y() == nextLineBoxWithChildren->logicalTop())))
                    continue;
            }
            closestBox = closestBoxForHorizontalPosition(*lineBox, pointInLogicalContents.x());
            if (closestBox)
                break;
        }
    }

    bool moveCaretToBoundary = protect(frame())->editor().behavior().shouldMoveCaretToHorizontalBoundaryWhenPastTopOrBottom();

    if (!moveCaretToBoundary && !closestBox && lastLineBoxWithChildren) {
        // y coordinate is below last root line box, pretend we hit it
        closestBox = closestBoxForHorizontalPosition(*lastLineBoxWithChildren, pointInLogicalContents.x());
    }

    if (closestBox) {
        if (moveCaretToBoundary) {
            auto firstLineWithChildrenTop = LayoutUnit { std::min(previousLineBoxContentBottomOrBorderAndPadding(*firstLineBoxWithChildren), firstLineBoxWithChildren->contentLogicalTop()) };
            if (pointInLogicalContents.y() < firstLineWithChildrenTop
                || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == firstLineWithChildrenTop)) {
                auto box = firstLineBoxWithChildren->lineLeftmostLeafBox();
                if (box->isLineBreak()) {
                    if (auto next = box->nextLineRightwardOnLineIgnoringLineBreak())
                        box = next;
                }
                // y coordinate is above first root line box, so return the start of the first
                return positionForRun(*this, box, true);
            }
        }

        // pass the box a top position that is inside it
        auto point = LayoutPoint { pointInLogicalContents.x(), contentStartInBlockDirection(closestBox->lineBox()) };
        if (!isHorizontalWritingMode())
            point = point.transposedPoint();
        if (closestBox->renderer().isBlockLevelReplacedOrAtomicInline()) {
            return positionForPointRespectingEditingBoundaries(*this, protect(const_cast<RenderBox&>(downcast<RenderBox>(closestBox->renderer()))), point, source);
        }
        return protect(const_cast<RenderObject&>(closestBox->renderer()))->positionForPoint(point, source, nullptr);
    }

    if (lastLineBoxWithChildren) {
        // We hit this case for Mac behavior when the Y coordinate is below the last box.
        if (auto blockBox = lastLineBoxWithChildren->blockLevelBox()) {
            CheckedRef childBlockRenderer = const_cast<RenderBox&>(downcast<RenderBox>(blockBox->renderer()));
            return positionForPointRespectingEditingBoundaries(*this, childBlockRenderer, pointInLogicalContents, source);
        }
        ASSERT(moveCaretToBoundary);
        InlineIterator::LineLogicalOrderCache orderCache;
        if (auto logicallyLastBox = InlineIterator::lastLeafOnLineInLogicalOrderWithNode(lastLineBoxWithChildren, orderCache))
            return positionForRun(*this, logicallyLastBox, false);
    }

    // Can't reach this. We have a root line box, but it has no kids.
    // FIXME: This should ASSERT_NOT_REACHED(), but clicking on placeholder text
    // seems to hit this code path.
    return createPositionWithAffinity(0, Affinity::Downstream);
}

Position RenderBlockFlow::positionForPoint(const LayoutPoint& point, HitTestSource source)
{
    return positionForPoint(point, source, nullptr).position();
}

PositionWithAffinity RenderBlockFlow::positionForPoint(const LayoutPoint& point, HitTestSource source, const RenderFragmentContainer*)
{
    return RenderBlock::positionForPoint(point, source, nullptr);
}

bool RenderBlockFlow::hasContentfulInlineOrBlockLine() const
{
    return inlineLayout() && inlineLayout()->hasContentfulInlineOrBlockLine();
}

bool RenderBlockFlow::hasContentfulInlineLine() const
{
    return inlineLayout() && inlineLayout()->hasContentfulInlineLine();
}

bool RenderBlockFlow::hasBlocksInInlineLayout() const
{
    auto* inlineLayout = this->inlineLayout();
    return inlineLayout && inlineLayout->hasBlocks();
}

void RenderBlockFlow::destroyLineLayout()
{
    setLineLayoutPath(UndeterminedPath);
    m_lineLayout = nullptr;
}

void RenderBlockFlow::invalidateLineLayout(InvalidationReason invalidationReason)
{
    if (lineLayoutPath() == UndeterminedPath)
        return;

    auto issueNeedsLayoutIfApplicable = [&] {
        if (selfNeedsLayout() || normalChildNeedsLayout())
            return;
        // FIXME: We should just kick off a subtree layout here (if needed at all) see webkit.org/b/172947.
        setNeedsLayout();
    };

    if (inlineLayout() && !m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow)
        m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow = inlineContentTopAndBottomIncludingInkOverflow();

    switch (invalidationReason) {
    case InvalidationReason::InternalMove:
        if (AXObjectCache* cache = document().existingAXObjectCache())
            cache->deferRecomputeIsIgnored(protect(element()).get());
        break;
    case InvalidationReason::ContentChange: {
        // Since we eagerly remove the display content here, repaints issued between this invalidation (triggered by style change/content mutation) and the subsequent layout would produce empty rects.
        repaint();
        for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
            auto& renderer = *walker.current();
            if (!renderer.everHadLayout())
                continue;
            if (!renderer.isInFlow() && inlineLayout()->contains(downcast<RenderElement>(renderer)))
                renderer.repaint();
            renderer.invalidateContentLogicalWidths();
        }
        issueNeedsLayoutIfApplicable();
        break;
    }
    case InvalidationReason::InsertionOrRemoval:
        // Since we eagerly remove the display content below, issue a repaint now to cover the previously painted inline content area.
        // FIXME: Alternatively we should be able to "detach" the display content but keep it around for subsequent repaints.
        repaint();
        setLineLayoutPath(UndeterminedPath);
        issueNeedsLayoutIfApplicable();
        break;
    default:
        break;
    }

    m_lineLayout = nullptr;
}

NODELETE static bool hasSimpleStaticPositionForInlineLevelOutOfFlowChildrenByStyle(const Style::ComputedStyle& rootStyle)
{
    if (rootStyle.textAlign() != Style::TextAlign::Start)
        return false;
    if (!rootStyle.textIndent().amount.isKnownZero())
        return false;
    return true;
}

NODELETE static void setFullRepaintOnParentInlineBoxLayerIfNeeded(const RenderText& renderer)
{
    // Repaints (on self) are normally issued either during layout using LayoutRepainter inside ::layout() functions (#1)
    // or after layout, while recursing the layer tree (#2).
    // Additionally, repaint at the block level (#3) takes care of regular in-flow content.
    // However in case of text content, we don't have (#1), (#2) is primarily a geometry diff type of repaint meaning
    // no repaint happens unless content size changes (or full repaint bit is set on the layer)
    // and (#3) only works when the block container and the text content share the same layer.
    // Here we mark the parent inline box's layer dirty to trigger repaint at (#2).
    if (!renderer.needsLayout())
        return;
    auto* parent = renderer.parent();
    if (!parent) {
        ASSERT_NOT_REACHED();
        return;
    }
    if (!parent->isInline() || !parent->hasLayer())
        return;
    downcast<RenderLayerModelObject>(*parent).layer()->setRepaintStatus(RepaintStatus::NeedsFullRepaint);
}

std::pair<float, float> RenderBlockFlow::inlineContentTopAndBottomIncludingInkOverflow() const
{
    if (m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow)
        return *m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow;

    if (!inlineLayout())
        return { };

    auto firstLineBox = InlineIterator::firstLineBoxFor(*this);
    auto lastLineBox = InlineIterator::lastLineBoxFor(*this);
    if (!firstLineBox)
        return { };

    auto logicalTop = std::min(firstLineBox->logicalTop(), firstLineBox->contentLogicalTop());
    auto logicalBottom = std::max(lastLineBox->logicalBottom(), lastLineBox->contentLogicalBottom());

    if (!inlineLayout()->hasInkOverflow())
        return { logicalTop, logicalBottom };

    for (auto lineBox = firstLineBox; lineBox; lineBox.traverseNext()) {
        logicalTop = std::min(logicalTop, lineBox->inkOverflowLogicalTop());
        logicalBottom = std::max(logicalBottom, lineBox->inkOverflowLogicalBottom());
    }
    return { logicalTop, logicalBottom };
}

RenderBlockFlow::InlineContentStatus RenderBlockFlow::markInlineContentDirtyForLayout(RelayoutChildren relayoutChildren)
{
    auto contentNeedsNormalChildLayoutOnly = std::optional<bool> { };
    auto hasInFlowBlockLevelElement = false;
    auto hasDirtyInFlowBlockLevelElement = false;
    auto hasSimpleOutOfFlowContentOnly = !hasLineIfEmpty();
    auto hasSimpleStaticPositionForInlineLevelOutOfFlowContentByStyle = hasSimpleStaticPositionForInlineLevelOutOfFlowChildrenByStyle(style());

    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        auto& renderer = *walker.current();
        auto* box = dynamicDowncast<RenderBox>(renderer);
        auto isInFlowBlockLevelElement = box && box->isBlockLevelBox() && box->isInFlow();
        hasInFlowBlockLevelElement |= isInFlowBlockLevelElement;
        hasDirtyInFlowBlockLevelElement |= (isInFlowBlockLevelElement && box->needsLayout());
        auto childNeedsLayout = !renderer.isExcludedFromNormalLayout() && (relayoutChildren == RelayoutChildren::Yes || (box && box->hasRelativeDimensions() && !box->isBlockLevelBox()));
        auto childNeedsIntrinsicWidthComputation = !renderer.isExcludedFromNormalLayout() && relayoutChildren == RelayoutChildren::Yes && box && box->shouldInvalidateContentWidths();

        if (childNeedsLayout)
            renderer.setNeedsLayout(MarkingBehavior::OnlyThis);
        if (childNeedsIntrinsicWidthComputation)
            renderer.invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);
        // Inline layout decides again what line-clamp hides after the clamp point (see InlineFormattingContext::resetBoxGeometriesForDiscardedContent).
        if (CheckedPtr element = dynamicDowncast<RenderElement>(renderer); element && element->isForceHiddenByLineClamp())
            LineClampUpdater::setIsForcedHidden(*element, false);

        if (renderer.isOutOfFlowPositioned()) {
            renderer.containingBlock()->addOutOfFlowBox(*box);
            // FIXME: This is only needed because of the synchronous layout call in setStaticPositionsForSimpleOutOfFlowContent
            // which itself appears to be a workaround for a bad subtree layout shown by
            // fast/block/positioning/static_out_of_flow_inside_layout_boundary.html
            auto& style = downcast<RenderElement>(renderer).style();
            auto hasParentRelativeHeightOrTop = [&] {
                if (style.logicalHeight().isPercentOrCalculated() || style.logicalTop().isPercentOrCalculated())
                    return true;
                return !style.logicalBottom().isAuto();
            }();
            if (hasParentRelativeHeightOrTop)
                hasSimpleOutOfFlowContentOnly = false;

            if (hasSimpleOutOfFlowContentOnly && style.originalDisplay().isInlineType())
                hasSimpleOutOfFlowContentOnly = hasSimpleStaticPositionForInlineLevelOutOfFlowContentByStyle;
        } else
            hasSimpleOutOfFlowContentOnly = false;

        if (!renderer.needsLayout() && !renderer.hasInvalidContentLogicalWidths())
            continue;

        if (auto* renderText = dynamicDowncast<RenderText>(renderer))
            setFullRepaintOnParentInlineBoxLayerIfNeeded(*renderText);

        if (auto* inlineLevelBox = dynamicDowncast<RenderBox>(renderer)) {
            // FIXME: Move this to where the actual content change happens and call it on the parent IFC.
            auto shouldTriggerFullLayout = inlineLevelBox->isInline() && (inlineLevelBox->needsSimplifiedNormalFlowLayout() || inlineLevelBox->normalChildNeedsLayout() || inlineLevelBox->outOfFlowChildNeedsLayout()) && inlineLayout();
            if (shouldTriggerFullLayout) {
                inlineLayout()->boxContentWillChange(*inlineLevelBox);
                contentNeedsNormalChildLayoutOnly = false;
            }
        }

        // Non inline box inline level elements (e.g. <img>) report self-needs-layout on style change, and RenderText also reports self-needs-layout on content change.
        // Inline boxes report normal-child-needs-layout when their children need (any) layout.
        if (renderer.needsLayout())
            contentNeedsNormalChildLayoutOnly = contentNeedsNormalChildLayoutOnly.value_or(true) && renderer.needsNormalChildOrSimplifiedLayoutOnly();

        if (isAnyOf<RenderLineBreak, RenderText>(renderer) || renderer.isInlineBox())
            renderer.clearNeedsLayout();

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
        if (CheckedPtr cache = document().existingAXObjectCache())
            cache->onTextRunsChanged(renderer);
#endif
    }
    return { hasSimpleOutOfFlowContentOnly, hasDirtyInFlowBlockLevelElement, hasInFlowBlockLevelElement ? contentNeedsNormalChildLayoutOnly : std::nullopt };
}

void RenderBlockFlow::updateRepaintTopAndBottomAfterLayout(RelayoutChildren relayoutChildren, std::optional<LayoutRect> partialRepaintRect, std::pair<float, float> oldContentTopAndBottomIncludingInkOverflow, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    auto isFullLayout = selfNeedsLayout() || relayoutChildren == RelayoutChildren::Yes;
    if (isFullLayout) {
        if (!selfNeedsLayout()) {
            // In order to really trigger full repaint, the block container has to have the self layout flag set.
            // Without having it set, repaint after layout logic (see RenderElement::repaintAfterLayoutIfNeeded) only issues repaint on the diff of
            // before/after repaint bounds. It results in incorrect repaint when the inline content changes (new text) and expands the same time.
            // (it only affects shrink-to-fit type of containers).
            // FIXME: We have the exact damaged rect here, should be able to issue repaint on both inline and block directions.
            setNeedsLayout(MarkingBehavior::OnlyThis);
        }
        // Let's trigger full repaint instead for now (matching legacy line layout).
        // FIXME: We should revisit this behavior and run repaints strictly on visual overflow.
        repaintLogicalTop = { };
        repaintLogicalBottom = { };
        return;
    }

    if (partialRepaintRect) {
        repaintLogicalTop = partialRepaintRect->y();
        repaintLogicalBottom = partialRepaintRect->maxY();
        return;
    }

    auto contentTopAndBottomIncludingInkOverflow = inlineContentTopAndBottomIncludingInkOverflow();
    auto damageTopIncludingInkOverflow = std::min(oldContentTopAndBottomIncludingInkOverflow.first, contentTopAndBottomIncludingInkOverflow.first);
    auto damageBottomIncludingInkOverflow = std::max(oldContentTopAndBottomIncludingInkOverflow.second, contentTopAndBottomIncludingInkOverflow.second);

    repaintLogicalTop = std::min(LayoutUnit::fromFloatFloor(damageTopIncludingInkOverflow), borderAndPaddingBefore());
    repaintLogicalBottom = std::max(LayoutUnit::fromFloatCeil(damageBottomIncludingInkOverflow), logicalHeight());
}

#if ENABLE(TREE_DEBUGGING)
void RenderBlockFlow::outputLineTree(WTF::TextStream& stream, int depth) const
{
    if (auto* inlineLayout = this->inlineLayout())
        inlineLayout->outputLineTree(stream, depth);
}
#endif

RenderBlockFlowRareData& RenderBlockFlow::ensureRareBlockFlowData()
{
    if (hasRareBlockFlowData())
        return *m_rareBlockFlowData;
    materializeRareBlockFlowData();
    return *m_rareBlockFlowData;
}

void RenderBlockFlow::materializeRareBlockFlowData()
{
    ASSERT(!hasRareBlockFlowData());
    lazyInitialize(m_rareBlockFlowData, makeUnique<RenderBlockFlowRareData>(*this));
}

static inline bool isVisibleRenderText(const RenderObject& renderer)
{
    auto* renderText = dynamicDowncast<RenderText>(renderer);
    if (!renderText)
        return false;

    return !renderText->linesBoundingBox().isEmpty() && !renderText->text().containsOnly<isASCIIWhitespace>();
}

NODELETE static inline bool resizeTextPermitted(const RenderObject& renderer)
{
    // We disallow resizing for text input fields and textarea to address <rdar://problem/5792987> and <rdar://problem/8021123>
    for (auto* ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
        // Get the first non-shadow HTMLElement and see if it's an input.
        if (auto* element = dynamicDowncast<HTMLElement>(ancestor->element()); element && !element->isInShadowTree())
            return !is<HTMLInputElement>(*element) && !is<HTMLTextAreaElement>(*element);
    }
    return true;
}

NODELETE static bool isNonBlocksOrNonFixedHeightListItems(const RenderObject& renderer)
{
    if (!renderer.isRenderBlock())
        return true;
    if (auto* renderListItem = dynamicDowncast<RenderListItem>(renderer))
        return !renderListItem->style().height().isFixed();
    return false;
}

// For now, we auto size single lines of text the same as multiple lines.
// We've been experimenting with low values for single lines of text.
static inline float oneLineTextMultiplier(RenderObject& renderer, float size)
{
    const float coefficient = renderer.settings().oneLineTextMultiplierCoefficient();
    return std::max((1.0f / log10f(size) * coefficient), 1.0f);
}

static inline float textMultiplier(RenderObject& renderer, float size)
{
    const float coefficient = renderer.settings().multiLineTextMultiplierCoefficient();
    return std::max((1.0f / log10f(size) * coefficient), 1.0f);
}

void RenderBlockFlow::adjustFontSizes(float size, float visibleWidth)
{
    LOG(TextAutosizing, "RenderBlockFlow %p adjustFontSizes, size=%f visibleWidth=%f, borderBoxWidth()=%f. Bailing: %d", this, size, visibleWidth, borderBoxWidth().toFloat(), visibleWidth >= borderBoxWidth());

    // Don't do any work if the block is smaller than the visible area.
    if (visibleWidth >= borderBoxWidth())
        return;

    unsigned lineCount = m_lineCountForTextAutosizing;
    if (lineCount == NOT_SET) {
        if (usedStyle().visibility() != UsedVisibility::Visible)
            lineCount = NO_LINE;
        else {
            auto lineCountIgnoringBlockLevelBoxes = [](const RenderBlockFlow& blockContainer) -> size_t {
                if (auto* inlineLayout = blockContainer.inlineLayout())
                    return inlineLayout->lineCountIgnoringBlockLevelBoxes();
                return blockContainer.lineCount();
            };

            size_t lineCountInBlock = 0;
            if (childrenInline())
                lineCountInBlock = lineCountIgnoringBlockLevelBoxes(*this);
            else {
                for (auto& listItem : childrenOfType<RenderListItem>(*this)) {
                    if (!listItem.childrenInline() || listItem.usedStyle().visibility() != UsedVisibility::Visible)
                        continue;
                    lineCountInBlock += lineCountIgnoringBlockLevelBoxes(listItem);
                    if (lineCountInBlock > 1)
                        break;
                }
            }
            lineCount = !lineCountInBlock ? NO_LINE : lineCountInBlock == 1 ? ONE_LINE : MULTI_LINE;
        }
    }

    ASSERT(lineCount != NOT_SET);
    if (lineCount == NO_LINE)
        return;
    
    float actualWidth = m_widthForTextAutosizing != -1 ? static_cast<float>(m_widthForTextAutosizing) : static_cast<float>(borderBoxWidth());
    float scale = visibleWidth / actualWidth;
    float minFontSize = roundf(size / scale);

    for (CheckedPtr descendant = RenderObjectTraversal::firstChild(*this); descendant; ) {
        if (!isNonBlocksOrNonFixedHeightListItems(*descendant)) {
            descendant = RenderObjectTraversal::nextSkippingChildren(*descendant, this);
            continue;
        }
        if (!isVisibleRenderText(*descendant) || !resizeTextPermitted(*descendant)) {
            descendant = RenderObjectTraversal::next(*descendant, this);
            continue;
        }

        CheckedRef text = downcast<RenderText>(*descendant);
        CheckedRef oldStyle = text->style();
        auto& fontDescription = oldStyle->fontDescription();
        float computedSize = fontDescription.computedSize();
        float scaledSize = roundf(computedSize * scale);
        if (scaledSize > 0 && scaledSize < minFontSize) {
            // Record the width of the block and the line count the first time we resize text and use it from then on for text resizing.
            // This makes text resizing consistent even if the block's width or line count changes (which can be caused by text resizing itself 5159915).
            if (m_lineCountForTextAutosizing == NOT_SET)
                m_lineCountForTextAutosizing = lineCount;
            if (m_widthForTextAutosizing == -1)
                m_widthForTextAutosizing = actualWidth;

            float lineTextMultiplier = lineCount == ONE_LINE ? oneLineTextMultiplier(text.get(), computedSize) : textMultiplier(text.get(), computedSize);
            float candidateNewSize = roundf(std::min(minFontSize, computedSize * lineTextMultiplier));

            if (candidateNewSize > computedSize && candidateNewSize != fontDescription.usedSize() && text->textNode() && oldStyle->textSizeAdjust().isAuto())
                protect(document())->textAutoSizing().addTextNode(*protect(text->textNode()), candidateNewSize);
        }

        descendant = RenderObjectTraversal::nextSkippingChildren(text.get(), this);
    }
}

void RenderBlockFlow::layoutExcludedChildren(RelayoutChildren relayoutChildren)
{
    RenderBlock::layoutExcludedChildren(relayoutChildren);

    CheckedPtr fragmentedFlow = multiColumnFlow();
    if (!fragmentedFlow)
        return;

    fragmentedFlow->setIsExcludedFromNormalLayout(true);

    setLogicalTopForChild(*fragmentedFlow, borderAndPaddingBefore());

    if (relayoutChildren == RelayoutChildren::Yes)
        fragmentedFlow->setChildNeedsLayout(MarkingBehavior::OnlyThis);

    if (fragmentedFlow->needsLayout()) {
        for (CheckedPtr columnSet = fragmentedFlow->firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet())
            columnSet->prepareForLayout(true);

        fragmentedFlow->invalidateFragments(MarkingBehavior::OnlyThis);
        fragmentedFlow->layout();
    }
    determineLogicalLeftPositionForChild(*fragmentedFlow);
}

void RenderBlockFlow::checkForPaginationLogicalHeightChange(RelayoutChildren& relayoutChildren, LayoutUnit& pageLogicalHeight, bool& pageLogicalHeightChanged)
{
    // If we don't use columns or flow threads, then bail.
    if (!isRenderFragmentedFlow() && !multiColumnFlow())
        return;
    
    // We don't actually update any of the variables. We just subclassed to adjust our column height.
    if (CheckedPtr fragmentedFlow = multiColumnFlow()) {
        LayoutUnit newColumnHeight;
        if (hasDefiniteLogicalHeight() || view().frameView().pagination().mode != Pagination::Mode::Unpaginated) {
            auto computedValues = computeLogicalHeight(0_lu, logicalTop());
            newColumnHeight = std::max<LayoutUnit>(computedValues.extent - borderAndPaddingLogicalHeight() - scrollbarLogicalHeight(), 0);
            if (fragmentedFlow->columnHeightAvailable() != newColumnHeight)
                relayoutChildren = RelayoutChildren::Yes;
        }
        fragmentedFlow->setColumnHeightAvailable(newColumnHeight);
    } else if (CheckedPtr fragmentedFlow = dynamicDowncast<RenderFragmentedFlow>(*this)) {
        // FIXME: This is a hack to always make sure we have a page logical height, if said height
        // is known. The page logical height thing in RenderLayoutState is meaningless for flow
        // thread-based pagination (page height isn't necessarily uniform throughout the flow
        // thread), but as long as it is used universally as a means to determine whether page
        // height is known or not, we need this. Page height is unknown when column balancing is
        // enabled and flow thread height is still unknown (i.e. during the first layout pass). When
        // it's unknown, we need to prevent the pagination code from assuming page breaks everywhere
        // and thereby eating every top margin. It should be trivial to clean up and get rid of this
        // hack once the old multicol implementation is gone (see also RenderView::pushLayoutStateForPagination).
        pageLogicalHeight = fragmentedFlow->isPageLogicalHeightKnown() ? 1_lu : 0_lu;

        pageLogicalHeightChanged = fragmentedFlow->pageLogicalSizeChanged();
    }
}

bool RenderBlockFlow::requiresFragmentedFlow() const
{
    return willCreateColumns();
}

void RenderBlockFlow::setComputedColumnCountAndWidth(int count, LayoutUnit width)
{
    if (!multiColumnFlow())
        return;
    multiColumnFlow()->setColumnCountAndWidth(count, width);
    multiColumnFlow()->setProgressionIsInline(style().hasInlineColumnAxis());
    multiColumnFlow()->setProgressionIsReversed(style().columnProgression() == ColumnProgression::Reverse);
}

void RenderBlockFlow::updateColumnProgressionFromStyle(const Style::ComputedStyle& style)
{
    if (!multiColumnFlow())
        return;
    
    bool needsLayout = false;
    bool oldProgressionIsInline = multiColumnFlow()->progressionIsInline();
    bool newProgressionIsInline = style.hasInlineColumnAxis();
    if (oldProgressionIsInline != newProgressionIsInline) {
        multiColumnFlow()->setProgressionIsInline(newProgressionIsInline);
        needsLayout = true;
    }

    bool oldProgressionIsReversed = multiColumnFlow()->progressionIsReversed();
    bool newProgressionIsReversed = style.columnProgression() == ColumnProgression::Reverse;
    if (oldProgressionIsReversed != newProgressionIsReversed) {
        multiColumnFlow()->setProgressionIsReversed(newProgressionIsReversed);
        needsLayout = true;
    }

    if (needsLayout)
        setNeedsLayoutAndInvalidateContentLogicalWidths();
}

LayoutUnit RenderBlockFlow::computedColumnWidth() const
{
    if (multiColumnFlow())
        return multiColumnFlow()->computedColumnWidth();
    return contentBoxLogicalWidth();
}

unsigned RenderBlockFlow::computedColumnCount() const
{
    if (multiColumnFlow())
        return multiColumnFlow()->computedColumnCount();
    
    return 1;
}

void RenderBlockFlow::setAlignContentShiftForOverflow(LayoutUnit alignContentShift)
{
    if (alignContentShift < 0)
        ensureRareBlockFlowData().m_alignContentShift = alignContentShift;
    else if (hasRareBlockFlowData())
        rareBlockFlowData()->m_alignContentShift = { };
}

LayoutOptionalOutsets RenderBlockFlow::allowedLayoutOverflow() const
{
    LayoutOptionalOutsets allowance = RenderBox::allowedLayoutOverflow();

    if (!style().alignContent().isNormal()) {
        if (hasRareBlockFlowData()) {
            if (isHorizontalWritingMode())
                allowance.setTop(-rareBlockFlowData()->m_alignContentShift);
            else
                allowance.setLeft(-rareBlockFlowData()->m_alignContentShift);
        }
    }

    if (multiColumnFlow() && style().columnProgression() != ColumnProgression::Normal) {
        if (isHorizontalWritingMode() ^ !style().hasInlineColumnAxis())
            allowance = allowance.xFlippedCopy();
        else
            allowance = allowance.yFlippedCopy();
    }

    return allowance;
}

}
// namespace WebCore
