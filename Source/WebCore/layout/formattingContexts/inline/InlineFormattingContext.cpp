/*
 * Copyright (C) 2018-2024 Apple Inc. All rights reserved.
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
#include "InlineFormattingContext.h"

#include "AvailableLineWidthOverride.h"
#include "FloatingContext.h"
#include "FontCascade.h"
#include "InlineContentCache.h"
#include "InlineContentConstrainer.h"
#include "InlineDamage.h"
#include "InlineDisplayBox.h"
#include "InlineDisplayContentBuilder.h"
#include "InlineDisplayLineBuilder.h"
#include "InlineInvalidation.h"
#include "InlineItemsBuilder.h"
#include "InlineLayoutState.h"
#include "InlineLineBox.h"
#include "InlineLineBoxBuilder.h"
#include "InlineLineTypes.h"
#include "InlineTextItem.h"
#include "IntrinsicWidthHandler.h"
#include "LayoutBox.h"
#include "LayoutDescendantIterator.h"
#include "LayoutElementBox.h"
#include "LayoutInitialContainingBlock.h"
#include "LayoutInlineTextBox.h"
#include "LayoutIntegrationUtils.h"
#include "LayoutState.h"
#include "LineClampUpdater.h"
#include "Logging.h"
#include "RangeBasedLineBuilder.h"
#include "RenderBox.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextOnlySimpleLineBuilder.h"
#include "TextUtil.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore::Layout {

WTF_MAKE_TZONE_ALLOCATED_IMPL(InlineContentCache);
WTF_MAKE_TZONE_ALLOCATED_IMPL(InlineFormattingContext);
WTF_MAKE_TZONE_ALLOCATED_IMPL(InlineLayoutResult);

NODELETE static std::optional<InlineItemRange> partialRangeForDamage(const InlineItemList& inlineItemList, const InlineDamage& lineDamage)
{
    auto layoutStartPosition = lineDamage.layoutStartPosition()->inlineItemPosition;
    if (layoutStartPosition.index >= inlineItemList.size()) {
        ASSERT_NOT_REACHED();
        return { };
    }
    auto* damagedInlineTextItem = dynamicDowncast<InlineTextItem>(inlineItemList[layoutStartPosition.index]);
    if (layoutStartPosition.offset && (!damagedInlineTextItem || layoutStartPosition.offset >= damagedInlineTextItem->length())) {
        ASSERT_NOT_REACHED();
        return { };
    }
    return InlineItemRange { layoutStartPosition, { inlineItemList.size(), 0 } };
}

NODELETE static bool isEmptyInlineContent(const InlineItemList& inlineItemList)
{
    if (inlineItemList.isEmpty())
        return true;

    // Very common, pseudo before/after empty content.
    if (inlineItemList.size() != 1)
        return false;

    auto* inlineTextItem = dynamicDowncast<InlineTextItem>(inlineItemList[0]);
    return inlineTextItem && !inlineTextItem->length();
}

InlineFormattingContext::InlineFormattingContext(const ElementBox& rootBlockContainer, LayoutState& globalLayoutState, BlockLayoutState& parentBlockLayoutState)
    : m_rootBlockContainer(rootBlockContainer)
    , m_globalLayoutState(globalLayoutState)
    , m_floatingContext(rootBlockContainer, parentBlockLayoutState.placedFloats(), { }, { })
    , m_inlineFormattingUtils(*this)
    , m_inlineQuirks(*this)
    , m_integrationUtils(globalLayoutState)
    , m_inlineContentCache(globalLayoutState.inlineContentCache(rootBlockContainer))
    , m_inlineLayoutState(parentBlockLayoutState)
{
    // The placed floats are the root's own, so the root's top-left is their origin, and the inline directions match.
    ASSERT(&parentBlockLayoutState.placedFloats().blockFormattingContextRoot() == &rootBlockContainer);
    initializeInlineLayoutState(globalLayoutState);
}

std::unique_ptr<InlineLayoutResult> InlineFormattingContext::layout(const ConstraintsForInlineContent& constraints, InlineDamage* lineDamage)
{
    rebuildInlineItemListIfNeeded(lineDamage);

    if (formattingUtils().shouldDiscardRemainingContentInBlockDirection()) {
        // This inline content may be completely collapsed (i.e. after clamped block container)
        resetBoxGeometriesForDiscardedContent({ { }, { inlineContentCache().inlineItems().content().size(), { } } }, { });
        return { };
    }

    auto hasOutsideMarker = !layoutState().outsideMarkerLayoutBounds().isEmpty();
    if (!root().hasInFlowChild() && !root().hasOutOfFlowChild() && !hasOutsideMarker) {
        // Float only content does not support partial layout.
        ASSERT(!InlineInvalidation::mayOnlyNeedPartialLayout(lineDamage));
        layoutFloatContentOnly(constraints);
        return { };
    }

    auto& inlineItems = inlineContentCache().inlineItems();
    auto& inlineItemList = inlineItems.content();
    if (inlineItemList.isEmpty() && hasOutsideMarker) {
        auto layoutResult = makeUniqueRef<InlineLayoutResult>();
        createDisplayContentForEmptyInlineContent(constraints, inlineItemList, layoutResult.get());
        layoutResult->range = InlineLayoutResult::Range::Full;
        return layoutResult.moveToUniquePtr();
    }

    auto needsLayoutRange = [&]() -> InlineItemRange {
        if (!InlineInvalidation::mayOnlyNeedPartialLayout(lineDamage))
            return { { }, { inlineItemList.size(), { } } };
        if (auto partialRange = partialRangeForDamage(inlineItemList, *lineDamage))
            return *partialRange;
        // We should be able to produce partial range for partial layout.
        ASSERT_NOT_REACHED();
        // Let's turn this unexpected state to full layout.
        lineDamage = nullptr;
        return { { }, { inlineItemList.size(), { } } };
    }();

    if (needsLayoutRange.isEmpty()) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto previousLine = [&]() -> std::optional<PreviousLine> {
        if (!needsLayoutRange.start)
            return { };
        if (!lineDamage || !lineDamage->layoutStartPosition()) {
            ASSERT_NOT_REACHED();
            return { };
        }
        if (!lineDamage->layoutStartPosition()->lineIndex)
            return { };
        auto lastLineIndex = lineDamage->layoutStartPosition()->lineIndex - 1;
        // FIXME: We should be able to extract the last line information and provide it to layout as "previous line" (ends in line break and inline direction).
        return PreviousLine { lastLineIndex, { }, { }, true, { }, { } };
    }();

    auto& inlineLayoutState = layoutState();
    inlineLayoutState.setLineCount(previousLine ? previousLine->lineIndex + 1lu : 0lu);
    // FIXME: This needs partial support when line-clamped content has nested blocks.
    inlineLayoutState.setLineCountWithInlineContentIncludingNestedBlocks(inlineLayoutState.lineCount());

    auto lineClamp = inlineLayoutState.parentBlockLayoutState().lineClamp();
    auto isStableTextWrap = lineClamp && lineClamp->isStableTextWrap;
    if (!isStableTextWrap && InlineContentConstrainer::constrainsContent(root().style())) {
        auto constrainer = InlineContentConstrainer { *this, inlineItemList, constraints.horizontal() };
        if (auto constrainedLineWidths = constrainer.computeParagraphLevelConstraints(root().style().textWrapStyle())) {
            inlineLayoutState.setAvailableLineWidthOverride({ WTF::move(*constrainedLineWidths) });
            inlineLayoutState.setContentFitsWithinMaximumLinesWithoutLineWidthOverride(constrainer.contentFitsWithinMaximumLines());
        }
    }

    if (TextOnlySimpleLineBuilder::isEligibleForSimplifiedTextOnlyInlineLayoutByContent(inlineItems, inlineLayoutState) && TextOnlySimpleLineBuilder::isEligibleForSimplifiedInlineLayoutByStyle(root())) {
        auto simplifiedLineBuilder = makeUniqueRef<TextOnlySimpleLineBuilder>(*this, root(), constraints.horizontal(), inlineItemList);
        auto shouldUseSimplifiedDisplayContentBuild = [&] {
            if (lineDamage || !m_globalLayoutState->inStandardsMode() || inlineLayoutState.parentBlockLayoutState().lineClamp())
                return false;
            return TextOnlySimpleLineBuilder::isEligibleForSimplifiedDisplayBuild(root());
        };
        return lineLayout(simplifiedLineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage, shouldUseSimplifiedDisplayContentBuild()).moveToUniquePtr();
    }
    if (RangeBasedLineBuilder::isEligibleForRangeInlineLayout(*this, needsLayoutRange, inlineItems, inlineLayoutState.placedFloats())) {
        auto rangeBasedLineBuilder = makeUniqueRef<RangeBasedLineBuilder>(*this, constraints.horizontal(), inlineItems);
        return lineLayout(rangeBasedLineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage).moveToUniquePtr();
    }
    auto lineBuilder = makeUniqueRef<LineBuilder>(*this, constraints.horizontal(), inlineItemList, inlineContentCache().textSpacingContext());
    return lineLayout(lineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage).moveToUniquePtr();
}

std::pair<LayoutUnit, LayoutUnit> InlineFormattingContext::minimumMaximumContentSize(InlineDamage* lineDamage)
{
    auto& inlineContentCache = this->inlineContentCache();
    auto minimumContentSize = inlineContentCache.minimumContentSize();
    auto maximumContentSize = inlineContentCache.maximumContentSize();

    if (minimumContentSize && maximumContentSize)
        return { ceiledLayoutUnit(*minimumContentSize), ceiledLayoutUnit(*maximumContentSize) };

    rebuildInlineItemListIfNeeded(lineDamage);
    auto& inlineItems = inlineContentCache.inlineItems();

    if (!isEmptyInlineContent(inlineItems.content())) {
        auto intrinsicWidthHandler = IntrinsicWidthHandler { *this, inlineItems };

        if (!minimumContentSize)
            minimumContentSize = intrinsicWidthHandler.minimumContentSize();
        if (!maximumContentSize) {
            maximumContentSize = intrinsicWidthHandler.maximumContentSize();
            if (intrinsicWidthHandler.maximumIntrinsicWidthLineContent())
                inlineContentCache.setMaximumIntrinsicWidthLineContent(WTF::move(*intrinsicWidthHandler.maximumIntrinsicWidthLineContent()));
        }
    } else {
        minimumContentSize = minimumContentSize.value_or(0.f);
        maximumContentSize = maximumContentSize.value_or(0.f);
    }
#ifndef NDEBUG
    // FIXME: "Nominally, the smallest size a box could take that doesn’t lead to overflow that could be avoided by choosing a larger size.
    // Formally, the size of the box when sized under a min-content constraint"
    // 'nominally' seems to overrule 'formally' when inline content has negative text indent.
    // This also undermines the idea of computing min/max values independently.
    if (*minimumContentSize > *maximumContentSize) {
        auto hasNegativeImplicitMargin = [](auto& style) {
            auto textIndentFixedLength = style.textIndent().amount.tryFixed();
            return (textIndentFixedLength && textIndentFixedLength->isNegative()) || style.usedWordSpacing() < 0 || style.usedLetterSpacing() < 0;
        };
        auto contentHasNegativeImplicitMargin = hasNegativeImplicitMargin(root().style());
        if (!contentHasNegativeImplicitMargin) {
            for (auto& layoutBox : descendantsOfType<Box>(root())) {
                contentHasNegativeImplicitMargin = hasNegativeImplicitMargin(layoutBox.style());
                if (contentHasNegativeImplicitMargin)
                    break;
            }
        }
        ASSERT(contentHasNegativeImplicitMargin);
    }
#endif
    minimumContentSize = std::min(*minimumContentSize, *maximumContentSize);

    inlineContentCache.setMinimumContentSize(*minimumContentSize);
    inlineContentCache.setMaximumContentSize(*maximumContentSize);
    return { ceiledLayoutUnit(*minimumContentSize), ceiledLayoutUnit(*maximumContentSize) };
}

LayoutUnit InlineFormattingContext::minimumContentSize(InlineDamage* lineDamage)
{
    auto& inlineContentCache = this->inlineContentCache();
    if (inlineContentCache.minimumContentSize())
        return ceiledLayoutUnit(*inlineContentCache.minimumContentSize());

    rebuildInlineItemListIfNeeded(lineDamage);
    auto& inlineItems = inlineContentCache.inlineItems();
    auto minimumContentSize = InlineLayoutUnit { };
    if (!isEmptyInlineContent(inlineItems.content()))
        minimumContentSize = IntrinsicWidthHandler { *this, inlineItems }.minimumContentSize();
    inlineContentCache.setMinimumContentSize(minimumContentSize);
    return ceiledLayoutUnit(minimumContentSize);
}

LayoutUnit InlineFormattingContext::maximumContentSize(InlineDamage* lineDamage)
{
    auto& inlineContentCache = this->inlineContentCache();
    if (inlineContentCache.maximumContentSize())
        return ceiledLayoutUnit(*inlineContentCache.maximumContentSize());

    rebuildInlineItemListIfNeeded(lineDamage);
    auto& inlineItems = inlineContentCache.inlineItems();
    auto maximumContentSize = InlineLayoutUnit { };
    if (!isEmptyInlineContent(inlineItems.content())) {
        auto intrinsicWidthHandler = IntrinsicWidthHandler { *this, inlineItems };

        maximumContentSize = intrinsicWidthHandler.maximumContentSize();
        if (intrinsicWidthHandler.maximumIntrinsicWidthLineContent())
            inlineContentCache.setMaximumIntrinsicWidthLineContent(WTF::move(*intrinsicWidthHandler.maximumIntrinsicWidthLineContent()));
    }
    inlineContentCache.setMaximumContentSize(maximumContentSize);
    return ceiledLayoutUnit(maximumContentSize);
}

NODELETE static bool mayExitFromPartialLayout(const InlineDamage& lineDamage, size_t lineIndex, const InlineDisplay::Content& newContent, const Style::ComputedStyle& rootStyle)
{
    if (lineDamage.layoutStartPosition()->lineIndex == lineIndex) {
        // Never stop at the damaged line. Adding trailing overflowing content could easily produce the
        // same set of display boxes for the first damaged line.
        return false;
    }
    // Whether the next line may hyphenate depends on how many lines in a row end with a hyphen, not just this one.
    if (!rootStyle.hyphenateLimitLines().isNoLimit())
        return false;
    auto trailingContentFromPreviousLayout = lineDamage.trailingContentForLine(lineIndex);
    if (!trailingContentFromPreviousLayout || newContent.boxes.isEmpty() || newContent.lines.isEmpty())
        return false;
    // The next line starts where this line box ends.
    return trailingContentFromPreviousLayout->displayBox == newContent.boxes.last() && trailingContentFromPreviousLayout->lineBoxLogicalRect == newContent.lines.last().lineBoxLogicalRect();
}

NODELETE static inline void handleAfterSideMargin(BlockLayoutState::MarginState& marginState, InlineDisplay::Content& displayContent)
{
    if (!InlineDisplayLineBuilder::hasTrailingLineWithBlockContent(displayContent.lines))
        marginState.canCollapseMarginAfterWithChildren = false;
}

// A partial layout from the damaged line to the end of the content builds its lines and boxes from empty. Expect the rest of
// the content to have as many lines per item, and boxes per line, as the lines before the damage.
static void reserveCapacityForDisplayContentAfterDamage(InlineDisplay::Content& displayContent, const InlineDamage& lineDamage, InlineItemRange needsLayoutRange)
{
    if (lineDamage.hasTrailingContent())
        return;
    auto precedingLineCount = lineDamage.layoutStartPosition()->lineIndex;
    auto precedingItemCount = needsLayoutRange.start.index;
    // Items that wrap across several lines make the rate unsafe to extrapolate.
    if (!precedingLineCount || precedingItemCount < precedingLineCount)
        return;
    auto linesPerItem = static_cast<double>(precedingLineCount) / precedingItemCount;
    auto boxesPerLine = static_cast<double>(lineDamage.precedingDisplayBoxCount()) / precedingLineCount;
    auto estimatedLineCount = (needsLayoutRange.end.index - precedingItemCount) * linesPerItem * InlineFormattingUtils::estimatedSizeMargin;
    // Leave room for the lines and boxes before the damage too, so integration can put them in front of the result instead of copying both.
    InlineFormattingUtils::reserveCapacityForEstimatedSize(displayContent.lines, precedingLineCount + static_cast<size_t>(estimatedLineCount));
    InlineFormattingUtils::reserveCapacityForEstimatedSize(displayContent.boxes, lineDamage.precedingDisplayBoxCount() + static_cast<size_t>(estimatedLineCount * boxesPerLine));
}

UniqueRef<InlineLayoutResult> InlineFormattingContext::lineLayout(AbstractLineBuilder& lineBuilder, const InlineItemList& inlineItemList, InlineItemRange needsLayoutRange, std::optional<PreviousLine> previousLine, const ConstraintsForInlineContent& constraints, const InlineDamage* lineDamage, bool mayUseSimplifiedDisplayContentBuild)
{
    ASSERT(!needsLayoutRange.isEmpty());
    auto layoutResult = makeUniqueRef<InlineLayoutResult>();
    auto& inlineLayoutState = layoutState();
    auto& marginState = inlineLayoutState.parentBlockLayoutState().marginState();

    auto isPartialLayout = InlineInvalidation::mayOnlyNeedPartialLayout(lineDamage);
    ASSERT(isPartialLayout || !previousLine);

    if (!isPartialLayout && (createDisplayContentForLineFromCachedContent(constraints, layoutResult.get(), mayUseSimplifiedDisplayContentBuild) || createDisplayContentForEmptyInlineContent(constraints, inlineItemList, layoutResult.get()))) {
        layoutResult->range = InlineLayoutResult::Range::Full;
        handleAfterSideMargin(marginState, layoutResult->displayContent);
        return layoutResult;
    }

    if (isPartialLayout)
        reserveCapacityForDisplayContentAfterDamage(layoutResult->displayContent, *lineDamage, needsLayoutRange);

    auto floatingContext = this->floatingContext();
    auto lineLogicalTop = InlineLayoutUnit { constraints.logicalTop() };
    auto previousLineEnd = std::optional<InlineItemPosition> { };
    auto leadingInlineItemPosition = needsLayoutRange.start;
    auto isFirstFormattedLineCandidate = !previousLine;

    while (true) {

        auto lineInitialRect = InlineRect { lineLogicalTop, constraints.horizontal().logicalLeft, constraints.horizontal().logicalWidth, formattingUtils().initialLineHeight(!previousLine.has_value()) };
        auto lineInput = LineInput { { leadingInlineItemPosition, needsLayoutRange.end }, lineInitialRect, formattingUtils().blockEllipsisForLine() };
        auto lineIndex = previousLine ? (previousLine->lineIndex + 1lu) : 0lu;

        auto lineLayoutResult = lineBuilder.layoutInlineContent(lineInput, previousLine, isFirstFormattedLineCandidate);
        // Either this line is the clamped line (it has the block ellipsis) or we are coming back from a block (block-in-inline) that took the clamp point.
        if (lineLayoutResult.blockEllipsis || (lineLayoutResult.isBlockContent() && formattingUtils().shouldDiscardRemainingContentInBlockDirection()))
            layoutResult->lineClamp.contentFitsWithinMaximumLines = lineLayoutResult.isLastLineWithoutBlockEllipsis || layoutState().contentFitsWithinMaximumLinesWithoutLineWidthOverride();
        auto hasContentfulInFlowContent = lineLayoutResult.hasContentfulInFlowContent();

        auto canUseSimplifiedDisplayContentBuild = mayUseSimplifiedDisplayContentBuild && hasContentfulInFlowContent;
        auto lineBox = canUseSimplifiedDisplayContentBuild ? LineBoxBuilder { *this, lineLayoutResult }.buildForRootInlineBoxOnly(lineIndex) : LineBoxBuilder { *this, lineLayoutResult }.build(lineIndex);
        auto lineLogicalRect = createDisplayContentForInlineContent(lineBox, lineLayoutResult, constraints, layoutResult->displayContent, canUseSimplifiedDisplayContentBuild);
        if (!canUseSimplifiedDisplayContentBuild) {
            updateBoxGeometryForPlacedFloats(lineLayoutResult.floatContent.placedFloats);
            if (isFirstFormattedLineCandidate)
                moveFirstLetterWithFirstLine(lineLayoutResult);
            updateLayoutStateWithLineLayoutResult(lineLayoutResult, lineLogicalRect, floatingContext);
        }
        if (hasContentfulInFlowContent) {
            isFirstFormattedLineCandidate = false;
            inlineLayoutState.incrementLineCount();
        }

        auto lineContentEnd = lineLayoutResult.inlineItemRange.end;
        leadingInlineItemPosition = InlineFormattingUtils::leadingInlineItemPositionForNextLine(lineLayoutResult, previousLineEnd, needsLayoutRange.end);

        auto isEndOfContent = leadingInlineItemPosition == needsLayoutRange.end && lineLayoutResult.floatContent.suspendedFloats.isEmpty();
        if (isEndOfContent) {
            layoutResult->range = !isPartialLayout ? InlineLayoutResult::Range::Full : InlineLayoutResult::Range::FullFromDamage;
            break;
        }

        if (isPartialLayout && mayExitFromPartialLayout(*lineDamage, lineIndex, layoutResult->displayContent, root().style())) {
            layoutResult->range = InlineLayoutResult::Range::PartialFromDamage;
            break;
        }

        if (formattingUtils().shouldDiscardRemainingContentInBlockDirection()) {
            resetBoxGeometriesForDiscardedContent({ leadingInlineItemPosition, needsLayoutRange.end }, lineLayoutResult.floatContent.suspendedFloats);
            layoutResult->range = !isPartialLayout ? InlineLayoutResult::Range::Full : InlineLayoutResult::Range::FullFromDamage;
            layoutResult->lineClamp.didDiscardContent = true;
            break;
        }

        previousLine = PreviousLine { lineIndex, lineLayoutResult.contentGeometry.trailingOverflowingContentWidth, lineLayoutResult.endsWithLineBreak() || lineLayoutResult.isBlockContent(), lineLayoutResult.hasContentfulInFlowContent(), lineLayoutResult.directionality.inlineBaseDirection, WTF::move(lineLayoutResult.floatContent.suspendedFloats) };
        previousLineEnd = lineContentEnd;
        lineLogicalTop = formattingUtils().logicalTopForNextLine(lineLayoutResult, lineLogicalRect, floatingContext);
    }
    InlineDisplayLineBuilder::addLegacyLineClampTrailingLinkBoxIfApplicable(*this, inlineLayoutState, layoutResult->displayContent);
    handleAfterSideMargin(marginState, layoutResult->displayContent);

    return layoutResult;
}

void InlineFormattingContext::layoutFloatContentOnly(const ConstraintsForInlineContent& constraints)
{
    ASSERT(!root().hasInFlowChild());

    auto& inlineContentCache = this->inlineContentCache();
    auto floatingContext = this->floatingContext();
    auto& placedFloats = layoutState().placedFloats();

    InlineItemsBuilder { inlineContentCache, root(), m_globalLayoutState->securityOrigin(), m_globalLayoutState->shouldNotForceLineBreakAtLineSeparator() }.build({ });

    for (auto& inlineItem : inlineContentCache.inlineItems().content()) {
        if (inlineItem.isFloat()) {
            CheckedRef floatBox = inlineItem.layoutBox();

            integrationUtils().layoutWithFormattingContextForBox(downcast<ElementBox>(floatBox));

            auto& floatBoxGeometry = geometryForBox(floatBox);
            auto staticPosition = LayoutPoint { constraints.horizontal().logicalLeft, constraints.logicalTop() };
            staticPosition.move(floatBoxGeometry.marginStart(), floatBoxGeometry.marginBefore());
            floatBoxGeometry.setTopLeft(staticPosition);

            auto containingBlock = FloatingContext::ContainingBlock { { }, constraints.horizontal() };
            auto floatBoxTopLeft = floatingContext.positionForFloat(floatBox, floatBoxGeometry, containingBlock);
            floatBoxGeometry.setTopLeft(floatBoxTopLeft);
            placedFloats.add(floatingContext.makeFloatItem(floatBox, floatBoxGeometry, containingBlock.borderBoxTopLeft));
            continue;
        }
        ASSERT_NOT_REACHED();
    }
}

void InlineFormattingContext::updateLayoutStateWithLineLayoutResult(const LineLayoutResult& lineLayoutResult, const InlineRect& lineLogicalRect, const FloatingContext& floatingContext)
{
    auto& layoutState = this->layoutState();
    if (auto firstLineGap = lineLayoutResult.lineGeometry.initialLetterClearGap) {
        ASSERT(!layoutState.clearGapBeforeFirstLine());
        layoutState.setClearGapBeforeFirstLine(*firstLineGap);
    }

    if (lineLayoutResult.isFirstLast.isLastLineWithInlineContent) {
        auto logicalTopCandidate = formattingUtils().logicalTopForNextLine(lineLayoutResult, lineLogicalRect, floatingContext);
        layoutState.setClearGapAfterLastLine(std::max(0.f, logicalTopCandidate - lineLogicalRect.bottom()));
    }

    lineLayoutResult.endsWithHyphen() ? layoutState.incrementSuccessiveHyphenatedLineCount() : layoutState.resetSuccessiveHyphenatedLineCount();
}

void InlineFormattingContext::moveFirstLetterWithFirstLine(const LineLayoutResult& firstLineLayoutResult)
{
    // text-box-trim moved the first formatted line's content up (see LineBoxBuilder::applyTextBoxTrimOnLineBoxIfNeeded()), and the first letter goes with it.
    // A first letter that the content after it does not fit next to is on a line of its own, before the first formatted line.
    auto trim = LayoutUnit { firstLineLayoutResult.firstLineStartTrim };
    if (!trim)
        return;
    auto& placedFloats = layoutState().placedFloats();
    for (size_t index = 0; index < placedFloats.list().size(); ++index) {
        auto& floatItem = placedFloats.list()[index];
        if (!floatItem.isInFormattingContextOf(root()) || floatItem.layoutBox().style().pseudoElementType() != PseudoElementType::FirstLetter)
            continue;
        geometryForBox(protect(floatItem.layoutBox())).moveVertically(-trim);
        placedFloats.moveOnBlockAxis(index, -trim);
    }
}

void InlineFormattingContext::updateBoxGeometryForPlacedFloats(const LineLayoutResult::PlacedFloatList& placedFloats)
{
    for (auto& floatItem : placedFloats) {
        auto& boxGeometry = geometryForBox(protect(floatItem.layoutBox()));
        auto usedGeometry = floatItem.boxGeometry();
        boxGeometry.setTopLeft(BoxGeometry::borderBoxTopLeft(usedGeometry));
        // Adopt trimmed inline direction margin.
        boxGeometry.setHorizontalMargin(usedGeometry.horizontalMargin());
    }
}

InlineRect InlineFormattingContext::createDisplayContentForInlineContent(const LineBox& lineBox, const LineLayoutResult& lineLayoutResult, const ConstraintsForInlineContent& constraints, InlineDisplay::Content& displayContent, bool canUseSimplifiedDisplayContentBuild)
{
    if (canUseSimplifiedDisplayContentBuild) {
        auto lineBoxRect = lineBox.logicalRect();
        auto rootInlineBoxRect = lineBox.logicalRectForRootInlineBox();
        auto displayLine = InlineDisplay::Line { lineBoxRect, { lineBoxRect.top() + rootInlineBoxRect.top(), lineBoxRect.top() + rootInlineBoxRect.bottom() }, lineBox.alignmentBaseline(), rootInlineBoxRect.left(), rootInlineBoxRect.width() };

        auto numberOfDisplayBoxesFromPreviousLines = displayContent.boxes.size();
        displayContent.boxes.appendVector(InlineDisplayContentBuilder { *this, constraints, lineBox, displayLine }.buildTextOnlyContent(lineLayoutResult));
        ASSERT(displayContent.boxes.size() > numberOfDisplayBoxesFromPreviousLines);
        displayLine.setBoxCount(displayContent.boxes.size() - numberOfDisplayBoxesFromPreviousLines);
        displayContent.lines.append(displayLine);
        return lineBoxRect;
    }

    auto& inlineLayoutState = layoutState();
    auto lineClamp = inlineLayoutState.parentBlockLayoutState().lineClamp();
    // Eligible lines from nested block containers are already included (see layoutWithFormattingContextForBlockInInline).
    auto numberOfLinesWithInlineContent = inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks() + (lineLayoutResult.hasContentfulInlineContent() ? 1 : 0);
    auto numberOfVisibleLinesAllowed = lineClamp ? std::make_optional(lineClamp->maximumLines) : std::nullopt;

    auto lineIsFullyTruncatedInBlockDirection = numberOfVisibleLinesAllowed ? numberOfLinesWithInlineContent > *numberOfVisibleLinesAllowed : false;
    auto displayLine = InlineDisplayLineBuilder { *this, constraints }.build(lineLayoutResult, lineBox, lineIsFullyTruncatedInBlockDirection);
    auto boxes = InlineDisplayContentBuilder { *this, constraints, lineBox, displayLine }.build(lineLayoutResult);
    displayLine.setBoxCount(boxes.size());

    auto ellipsis = std::optional<InlineDisplay::Line::Ellipsis> { };
    // When a block line is clamped, its content gets clamped and not this line itself.
    if (!lineLayoutResult.isBlockContent()) {
        auto isLegacyLineClamp = lineClamp && lineClamp->isLegacy;
        CheckedRef styleForTruncation = root().isAnonymous() ? IntegrationUtils::firstNonAnonymousAncestorStyle(root()) : root().style();
        auto truncationPolicy = InlineFormattingUtils::lineEndingTruncationPolicy(styleForTruncation, numberOfLinesWithInlineContent, numberOfVisibleLinesAllowed, lineLayoutResult.hasContentfulInFlowContent());
        ellipsis = InlineDisplayLineBuilder::placeTrailingEllipsisIfNeeded(truncationPolicy, styleForTruncation, lineLayoutResult.blockEllipsis, displayLine, boxes.mutableSpan(), isLegacyLineClamp);
        if (ellipsis) {
            displayLine.setHasEllipsis();
            auto lineHasLegacyLineClamp = isLegacyLineClamp && truncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection;
            if (lineHasLegacyLineClamp)
                inlineLayoutState.setLegacyClampedLineIndex(lineBox.lineIndex());
        }
    }

    displayContent.boxes.appendVector(WTF::move(boxes));
    displayContent.lines.append(displayLine);
    if (ellipsis)
        displayContent.setEllipsisOnTrailingLine(WTF::move(*ellipsis));
    inlineLayoutState.setLineCountWithInlineContentIncludingNestedBlocks(numberOfLinesWithInlineContent);
    return InlineFormattingUtils::flipPhysicalRectToLogicalForWritingMode(displayContent.lines.last().lineBoxRect(), root().writingMode());
}

void InlineFormattingContext::resetBoxGeometriesForDiscardedContent(const InlineItemRange& discardedRange, const LineLayoutResult::SuspendedFloatList& suspendedFloats)
{
    if (discardedRange.isEmpty() && suspendedFloats.isEmpty())
        return;

    auto setIsForcedHidden = [](auto& box) {
        if (CheckedPtr renderer = dynamicDowncast<RenderElement>(box.rendererForIntegration()))
            LineClampUpdater::setIsForcedHidden(*renderer, true);
    };

    auto& inlineItemList = inlineContentCache().inlineItems().content();
    for (auto index = discardedRange.startIndex(); index < discardedRange.endIndex(); ++index) {
        auto& inlineItem = inlineItemList[index];
        auto hasBoxGeometry = inlineItem.isAtomicInlineBox() || inlineItem.isFloat() || inlineItem.isHardLineBreak() || inlineItem.isInlineBoxStart() || inlineItem.isOutOfFlow();
        if (!hasBoxGeometry)
            continue;
        geometryForBox(protect(inlineItem.layoutBox())).reset();
        // Floats, atomic inline-level boxes and inline boxes that start after the clamp point are invisible boxes, and so is "any absolutely
        // positioned box which has an invisible box within its containing block chain" (see LineClampUpdater::setIsForcedHidden).
        // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
        if (inlineItem.isFloat() || inlineItem.isAtomicInlineBox() || inlineItem.isInlineBoxStart())
            setIsForcedHidden(protect(inlineItem.layoutBox()).get());
    }

    for (CheckedPtr floatBox : suspendedFloats) {
        geometryForBox(*floatBox).reset();
        setIsForcedHidden(*floatBox);
    }
}

bool InlineFormattingContext::createDisplayContentForLineFromCachedContent(const ConstraintsForInlineContent& constraints, InlineLayoutResult& layoutResult, bool mayUseSimplifiedDisplayContentBuild)
{
    auto& inlineContentCache = this->inlineContentCache();

    if (!inlineContentCache.maximumIntrinsicWidthLineContent() || !inlineContentCache.maximumContentSize())
        return false;

    // The cached line was built without making room for the block ellipsis.
    if (formattingUtils().blockEllipsisForLine())
        return false;

    auto horizontalAvailableSpace = constraints.horizontal().logicalWidth;
    if (*inlineContentCache.maximumContentSize() > horizontalAvailableSpace) {
        inlineContentCache.clearMaximumIntrinsicWidthLineContent();
        return false;
    }
    if (!layoutState().placedFloats().isEmpty()) {
        inlineContentCache.clearMaximumIntrinsicWidthLineContent();
        return false;
    }

    auto& lineContent = *inlineContentCache.maximumIntrinsicWidthLineContent();
    auto restoreTrimmedTrailingWhitespaceIfApplicable = [&]() -> std::optional<bool> {
        // Special 'line-break: after-white-space' behavior where min/max width trims trailing whitespace, while
        // layout should preserve _overflowing_ trailing whitespace.
        if (root().style().lineBreak() != LineBreak::AfterWhiteSpace || !lineContent.trimmedTrailingWhitespaceWidth)
            return { };
        if (ceiledLayoutUnit(lineContent.contentGeometry.logicalWidth) + LayoutUnit::epsilon() <= horizontalAvailableSpace)
            return { };
        if (!Line::restoreTrimmedTrailingWhitespace(lineContent.trimmedTrailingWhitespaceWidth, lineContent.runs, lineContent.inlineItemRange, inlineContentCache.inlineItems().content()))
            return false;
        lineContent.contentGeometry.logicalWidth += lineContent.trimmedTrailingWhitespaceWidth;
        lineContent.contentGeometry.logicalRightIncludingNegativeMargin += lineContent.trimmedTrailingWhitespaceWidth;
        lineContent.trimmedTrailingWhitespaceWidth = { };
        return true;
    };
    auto successfullyTrimmed = restoreTrimmedTrailingWhitespaceIfApplicable();
    if (successfullyTrimmed && !*successfullyTrimmed) {
        inlineContentCache.clearMaximumIntrinsicWidthLineContent();
        return false;
    }

    auto logicalTopLeft = InlineLayoutPoint { constraints.horizontal().logicalLeft, constraints.logicalTop() };
    lineContent.lineGeometry.logicalTopLeft = logicalTopLeft;
    lineContent.lineGeometry.logicalWidth = constraints.horizontal().logicalWidth;
    lineContent.lineGeometry.initialLogicalTopLeft = logicalTopLeft;
    lineContent.contentGeometry.logicalLeft = InlineFormattingUtils::horizontalAlignmentOffset(protect(root().style()), lineContent.contentGeometry.logicalWidth, lineContent.lineGeometry.logicalWidth, lineContent.hangingContent.logicalWidth, true);

    auto canUseSimplifiedDisplayContentBuild = mayUseSimplifiedDisplayContentBuild && lineContent.hasContentfulInFlowContent();
    auto lineBox = canUseSimplifiedDisplayContentBuild ? LineBoxBuilder { *this, lineContent }.buildForRootInlineBoxOnly({ }) : LineBoxBuilder { *this, lineContent }.build({ });
    createDisplayContentForInlineContent(lineBox, lineContent, constraints, layoutResult.displayContent, canUseSimplifiedDisplayContentBuild);
    layoutResult.isFromMaximumIntrinsicWidthLine = true;
    return true;
}

bool InlineFormattingContext::createDisplayContentForEmptyInlineContent(const ConstraintsForInlineContent& constraints, const InlineItemList& inlineItemList, InlineLayoutResult& layoutResult)
{
    if (!isEmptyInlineContent(inlineItemList))
        return false;

    auto emptyLineBreakingResult =  LineLayoutResult { };
    auto logicalTopLeft = InlineLayoutPoint { constraints.horizontal().logicalLeft, constraints.logicalTop() };
    emptyLineBreakingResult.lineGeometry = { logicalTopLeft, { constraints.horizontal().logicalWidth }, logicalTopLeft };
    auto lineBox = LineBoxBuilder { *this, emptyLineBreakingResult }.build({ });
    createDisplayContentForInlineContent(lineBox, emptyLineBreakingResult, constraints, layoutResult.displayContent);
    return true;
}

void InlineFormattingContext::initializeInlineLayoutState(const LayoutState& globalLayoutState)
{
    auto& inlineLayoutState = layoutState();

    if (auto limitLinesValue = root().style().hyphenateLimitLines().tryValue())
        inlineLayoutState.setHyphenationLimitLines(limitLinesValue->value);
    // FIXME: Remove when IFC takes care of running layout on inline-blocks.
    inlineLayoutState.setShouldNotSynthesizeInlineBlockBaseline();
    if (globalLayoutState.inStandardsMode())
        inlineLayoutState.setInStandardsMode();
    if (globalLayoutState.inQuirksMode())
        inlineLayoutState.setInQuirksMode();
    if (globalLayoutState.isTextShapingAcrossInlineBoxesEnabled())
        inlineLayoutState.setShouldShapeTextAcrossInlineBoxes();
    if (globalLayoutState.isAlignmentBaselineOnInlineBoxesEnabled())
        inlineLayoutState.setShouldUseAlignmentBaseline();
}

#if ASSERT_ENABLED
static inline bool isOkToAccessBoxGeometry(const Box& layoutBox, const ElementBox& rootBlockContainer)
{
    // This is the non-escape case of accessing a box's geometry information within the same formatting context when computing static position for out-of-flow boxes.
    if (layoutBox.isOutOfFlowPositioned())
        return true;
    auto containingBlock = [&]() -> const Box* {
        for (auto* ancestor = &layoutBox.parent(); !is<InitialContainingBlock>(*ancestor); ancestor = &ancestor->parent()) {
            if (ancestor->isContainingBlockForInFlow())
                return ancestor;
        }
        return nullptr;
    };
    // This is the non-escape case of accessing a box's geometry information within the same formatting context.
    return containingBlock() == &rootBlockContainer;
};
#endif

const BoxGeometry& InlineFormattingContext::geometryForBox(const Box& layoutBox) const
{
    ASSERT(isOkToAccessBoxGeometry(layoutBox, root()));
    return m_globalLayoutState->geometryForBox(layoutBox);
}

BoxGeometry& InlineFormattingContext::geometryForBox(const Box& layoutBox)
{
    ASSERT(isOkToAccessBoxGeometry(layoutBox, root()));
    return m_globalLayoutState->ensureGeometryForBox(layoutBox);
}

void InlineFormattingContext::rebuildInlineItemListIfNeeded(InlineDamage* lineDamage)
{
    auto& inlineContentCache = this->inlineContentCache();
    auto inlineItemListNeedsUpdate = inlineContentCache.inlineItems().isEmpty() || (lineDamage && lineDamage->isInlineItemListDirty());
    if (!inlineItemListNeedsUpdate)
        return;

    auto startPositionForInlineItemsBuilding = [&]() -> InlineItemPosition {
        if (!lineDamage) {
            ASSERT(inlineContentCache.inlineItems().isEmpty());
            return { };
        }
        if (auto startPosition = lineDamage->layoutStartPosition()) {
            if (lineDamage->reasons().contains(InlineDamage::Reason::Pagination)) {
                // FIXME: We don't support partial rebuild with certain types of content. Let's just re-collect inline items.
                return { };
            }
            if (inlineContentCache.inlineItems().hasWhiteSpaceTrim()) {
                // white-space-trim discards collapsible white space based on cross-box adjacency that a
                // partial rebuild starting mid-content cannot resolve. Re-collect all inline items.
                return { };
            }
            return startPosition->inlineItemPosition;
        }
        // Unsupported damage. Need to run full build/layout.
        return { };
    };
    InlineItemsBuilder { inlineContentCache, root(), m_globalLayoutState->securityOrigin(), m_globalLayoutState->shouldNotForceLineBreakAtLineSeparator() }.build(startPositionForInlineItemsBuilding());
    if (lineDamage)
        lineDamage->setInlineItemListClean();
    inlineContentCache.clearMaximumIntrinsicWidthLineContent();
}

}
