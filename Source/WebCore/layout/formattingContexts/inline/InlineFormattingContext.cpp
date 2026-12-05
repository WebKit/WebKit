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

InlineFormattingContext::InlineFormattingContext(const ElementBox& rootBlockContainer, LayoutState& globalLayoutState, const BlockLayoutState& parentBlockLayoutState, PlacedFloats& placedFloats)
    : InlineFormattingContext(rootBlockContainer, globalLayoutState, parentBlockLayoutState, placedFloats, IntegrationUtils { globalLayoutState })
{
}

InlineFormattingContext::InlineFormattingContext(const ElementBox& rootBlockContainer, LayoutState& globalLayoutState, const BlockLayoutState& parentBlockLayoutState, PlacedFloats& placedFloats, BlockFormattingContext& blockFormattingContext, BlockLayoutResult& blockLayoutResult)
    : InlineFormattingContext(rootBlockContainer, globalLayoutState, parentBlockLayoutState, placedFloats, IntegrationUtils { globalLayoutState, blockFormattingContext, blockLayoutResult })
{
}

InlineFormattingContext::InlineFormattingContext(const ElementBox& rootBlockContainer, LayoutState& globalLayoutState, const BlockLayoutState& parentBlockLayoutState, PlacedFloats& placedFloats, IntegrationUtils&& integrationUtils)
    : m_rootBlockContainer(rootBlockContainer)
    , m_globalLayoutState(globalLayoutState)
    , m_floatingContext(rootBlockContainer, placedFloats, { }, { })
    , m_inlineFormattingUtils(*this)
    , m_inlineQuirks(*this)
    , m_integrationUtils(WTF::move(integrationUtils))
    , m_inlineContentCache(globalLayoutState.inlineContentCache(rootBlockContainer))
    , m_inlineLayoutState(parentBlockLayoutState, placedFloats)
{
    // The placed floats are the root's own, so the floating context needs no offset, and the inline directions match.
    ASSERT(&placedFloats.blockFormattingContextRoot() == &rootBlockContainer);
    initializeInlineLayoutState(globalLayoutState);
}

std::unique_ptr<InlineLayoutResult> InlineFormattingContext::layout(const ConstraintsForInlineContent& constraints, InlineDamage* lineDamage, const InlineBreakToken* breakToken)
{
    rebuildInlineItemListIfNeeded(lineDamage);
    m_fragmentainerEnd = constraints.fragmentainerEnd();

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
        // The content continues from where the fragmentainer before stopped.
        if (breakToken)
            return { breakToken->start, { inlineItemList.size(), { } } };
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
        if (breakToken)
            return breakToken->previousLine;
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
    inlineLayoutState.setLineCount(breakToken ? breakToken->lineCount : previousLine ? previousLine->lineIndex + 1lu : 0lu);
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
            if (lineDamage || breakToken || constraints.fragmentainerEnd() || !m_globalLayoutState->inStandardsMode() || inlineLayoutState.parentBlockLayoutState().lineClamp())
                return false;
            return TextOnlySimpleLineBuilder::isEligibleForSimplifiedDisplayBuild(root());
        };
        return lineLayout(simplifiedLineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage, shouldUseSimplifiedDisplayContentBuild(), !!breakToken).moveToUniquePtr();
    }
    if (RangeBasedLineBuilder::isEligibleForRangeInlineLayout(*this, needsLayoutRange, inlineItems, inlineLayoutState.placedFloats())) {
        auto rangeBasedLineBuilder = makeUniqueRef<RangeBasedLineBuilder>(*this, constraints.horizontal(), inlineItems);
        return lineLayout(rangeBasedLineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage, false, !!breakToken).moveToUniquePtr();
    }
    auto lineBuilder = makeUniqueRef<LineBuilder>(*this, constraints.horizontal(), inlineItemList, inlineContentCache().textSpacingContext());
    return lineLayout(lineBuilder, inlineItemList, needsLayoutRange, previousLine, constraints, lineDamage, false, !!breakToken).moveToUniquePtr();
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

NODELETE static bool mayExitFromPartialLayout(const InlineDamage& lineDamage, size_t lineIndex, const InlineDisplay::Boxes& newContent)
{
    if (lineDamage.layoutStartPosition()->lineIndex == lineIndex) {
        // Never stop at the damaged line. Adding trailing overflowing content could easily produce the
        // same set of display boxes for the first damaged line.
        return false;
    }
    auto trailingContentFromPreviousLayout = lineDamage.trailingContentForLine(lineIndex);
    return trailingContentFromPreviousLayout ? (!newContent.isEmpty() && *trailingContentFromPreviousLayout == newContent.last()) : false;
}

NODELETE static inline void handleAfterSideMargin(BlockLayoutState::MarginState& marginState, InlineDisplay::Content& displayContent)
{
    if (!InlineDisplayLineBuilder::hasTrailingLineWithBlockContent(displayContent.lines))
        marginState.blockContainerMarginAfterCollapsesWithContent = false;
}

UniqueRef<InlineLayoutResult> InlineFormattingContext::lineLayout(AbstractLineBuilder& lineBuilder, const InlineItemList& inlineItemList, InlineItemRange needsLayoutRange, std::optional<PreviousLine> previousLine, const ConstraintsForInlineContent& constraints, const InlineDamage* lineDamage, bool mayUseSimplifiedDisplayContentBuild, bool isResumingAfterBreak)
{
    ASSERT(!needsLayoutRange.isEmpty());
    auto layoutResult = makeUniqueRef<InlineLayoutResult>();
    auto& inlineLayoutState = layoutState();
    auto& marginState = inlineLayoutState.marginState();

    auto isPartialLayout = InlineInvalidation::mayOnlyNeedPartialLayout(lineDamage);
    ASSERT(isPartialLayout || isResumingAfterBreak || !previousLine);
    auto fragmentainerEnd = constraints.fragmentainerEnd();

    if (!isPartialLayout && !isResumingAfterBreak && !fragmentainerEnd && (createDisplayContentForLineFromCachedContent(constraints, layoutResult.get(), mayUseSimplifiedDisplayContentBuild) || createDisplayContentForEmptyInlineContent(constraints, inlineItemList, layoutResult.get()))) {
        layoutResult->range = InlineLayoutResult::Range::Full;
        handleAfterSideMargin(marginState, layoutResult->displayContent);
        return layoutResult;
    }

    auto floatingContext = this->floatingContext();
    auto lineLogicalTop = InlineLayoutUnit { constraints.logicalTop() };
    // A forced line break that clears floats at the end of the line before the break moves the first line below the floats it clears in this
    // fragmentainer too (CSS 2.2 §9.5.2, InlineFormattingUtils::logicalTopForNextLine).
    if (isResumingAfterBreak && needsLayoutRange.start.index && !needsLayoutRange.start.offset) {
        auto& previousItem = inlineItemList[needsLayoutRange.start.index - 1];
        if (previousItem.isHardLineBreak() && previousItem.layoutBox().hasFloatClear()) {
            if (auto floatsBlockEnd = floatingContext.blockEndOfFloatsToClear(previousItem.layoutBox()))
                lineLogicalTop = std::max(lineLogicalTop, InlineLayoutUnit { floatsBlockEnd->value() });
        }
    }
    auto previousLineEnd = std::optional<InlineItemPosition> { };
    auto leadingInlineItemPosition = needsLayoutRange.start;
    auto isFirstFormattedLineCandidate = !previousLine;
    // Where each line in the fragmentainer starts, and the first one that does not fit in it, after which the lines go on as far as widows
    // asks for, to tell where the break goes.
    struct LineStart {
        InlineItemPosition position;
        std::optional<PreviousLine> previousLine;
        size_t boxCount { 0 };
        size_t pushedFloatCount { 0 };
        size_t lineCount { 0 };
    };
    auto lineStarts = Vector<LineStart> { };
    auto lineIndexAtFragmentainerEnd = std::optional<size_t> { };
    auto spaceShortage = InlineLayoutUnit { };
    auto breakBetweenLines = [&](bool honorsOrphansAndWidows) {
        // Rule 3 of css-break-3 §4.4: as many lines as orphans before the break, and as widows after it, or none here, when a break before the
        // content is allowed; otherwise the break goes where the lines stop fitting. The lines between block-level boxes are those of an
        // anonymous block container of their own (CSS 2.2 §9.2.1.1), which orphans and widows count in, and a break before them, after a
        // block-level box, is one between blocks, as is one before a block-level box.
        auto& lines = layoutResult->displayContent.lines;
        auto breakIndex = *lineIndexAtFragmentainerEnd;
        if (honorsOrphansAndWidows && !lines[breakIndex].hasBlockLevelBox()) {
            auto paragraphStart = breakIndex;
            while (paragraphStart && !lines[paragraphStart - 1].hasBlockLevelBox())
                --paragraphStart;
            auto paragraphEnd = breakIndex;
            while (paragraphEnd < lines.size() && !lines[paragraphEnd].hasBlockLevelBox())
                ++paragraphEnd;
            // A line without content, like the last one after a forced line break, is no line box (CSS 2.2 §9.4.2), which widows do not
            // count (LineLayout::lineCount).
            while (paragraphEnd > breakIndex + 1 && !lines[paragraphEnd - 1].hasContentfulInFlowBox())
                --paragraphEnd;
            auto lineCountAfter = paragraphEnd - breakIndex;
            if (lineCountAfter < fragmentainerEnd->widows) {
                auto lineCountBefore = breakIndex - paragraphStart;
                auto neededLineCount = fragmentainerEnd->widows - lineCountAfter;
                // When orphans keeps some of the lines widows asks for, and no break before the paragraph can keep them all, the ones it leaves
                // go, where that ends the paragraph in the next fragmentainer (they move once).
                auto movableLineCount = lineCountBefore > fragmentainerEnd->orphans ? lineCountBefore - fragmentainerEnd->orphans : 0;
                auto canBreakBeforeParagraph = paragraphStart || fragmentainerEnd->isBreakBeforeAllowed;
                auto endsParagraphInNextFragmentainer = [&] {
                    return lines[paragraphEnd - 1].lineBoxLogicalRect().maxY() - lines[breakIndex - movableLineCount].lineBoxLogicalRect().y() <= fragmentainerEnd->blockSize;
                };
                if (neededLineCount > movableLineCount && movableLineCount && !canBreakBeforeParagraph && endsParagraphInNextFragmentainer())
                    breakIndex -= movableLineCount;
                else
                    breakIndex -= std::min(lineCountBefore, neededLineCount);
            }
            if (breakIndex - paragraphStart < fragmentainerEnd->orphans)
                breakIndex = paragraphStart ? paragraphStart : fragmentainerEnd->isBreakBeforeAllowed ? 0 : *lineIndexAtFragmentainerEnd;
        }
        auto& lineStart = lineStarts[breakIndex];
        // With the ellipses of the lines that go, which a line-clamp container gives the line that reaches its limit.
        auto& displayContent = layoutResult->displayContent;
        displayContent.remove(breakIndex, lines.size() - breakIndex, lineStart.boxCount, displayContent.boxes.size() - lineStart.boxCount);
        // The floats of the lines after the break go with them to the next fragmentainer, where they are placed again.
        m_pushedFloats.shrink(lineStart.pushedFloatCount);
        auto breakLineIndex = lineStart.previousLine ? lineStart.previousLine->lineIndex + 1 : 0;
        auto& placedFloats = layoutState().placedFloats();
        for (auto& floatItem : Vector { placedFloats.list() }) {
            if (floatItem.placedByLine() && *floatItem.placedByLine() >= breakLineIndex)
                placedFloats.remove(floatItem.layoutBox());
        }
        layoutResult->breakToken = InlineBreakToken { lineStart.position, lineStart.previousLine, spaceShortage, false, lineStart.lineCount };
        layoutResult->range = isResumingAfterBreak ? InlineLayoutResult::Range::FromBreak : InlineLayoutResult::Range::Full;
    };

    while (true) {

        auto lineInitialRect = InlineRect { lineLogicalTop, constraints.horizontal().logicalLeft, constraints.horizontal().logicalWidth, formattingUtils().initialLineHeight(!previousLine.has_value()) };
        auto lineInput = LineInput { { leadingInlineItemPosition, needsLayoutRange.end }, lineInitialRect, formattingUtils().blockEllipsisForLine() };
        auto lineIndex = previousLine ? (previousLine->lineIndex + 1lu) : 0lu;

        auto pushedFloatCount = m_pushedFloats.size();
        auto lineLayoutResult = lineBuilder.layoutInlineContent(lineInput, previousLine, isFirstFormattedLineCandidate);
        // Either this line is the clamped line (it has the block ellipsis) or we are coming back from a block (block-in-inline) that took the clamp point.
        if (lineLayoutResult.blockEllipsis || (lineLayoutResult.isBlockContent() && formattingUtils().shouldDiscardRemainingContentInBlockDirection()))
            layoutResult->lineClamp.contentFitsWithinMaximumLines = lineLayoutResult.isLastLineWithoutBlockEllipsis || layoutState().contentFitsWithinMaximumLinesWithoutLineWidthOverride();
        auto hasContentfulInFlowContent = lineLayoutResult.hasContentfulInFlowContent();

        auto canUseSimplifiedDisplayContentBuild = mayUseSimplifiedDisplayContentBuild && hasContentfulInFlowContent;
        auto lineBox = canUseSimplifiedDisplayContentBuild ? LineBoxBuilder { *this, lineLayoutResult }.buildForRootInlineBoxOnly(lineIndex) : LineBoxBuilder { *this, lineLayoutResult }.build(lineIndex);
        auto lineCountBefore = layoutResult->displayContent.lines.size();
        if (fragmentainerEnd)
            lineStarts.append({ lineInput.needsLayoutRange.start, previousLine, layoutResult->displayContent.boxes.size(), pushedFloatCount, inlineLayoutState.lineCount() });
        auto lineLogicalRect = createDisplayContentForInlineContent(lineBox, lineLayoutResult, constraints, layoutResult->displayContent, canUseSimplifiedDisplayContentBuild);
        // Ruby annotation boxes are out-of-flow items too (InlineItemsBuilder), which their ruby base places.
        for (auto& run : lineLayoutResult.runs) {
            if (run.isOutOfFlow() && run.layoutBox().isOutOfFlowPositioned())
                layoutResult->outOfFlowBoxLines.append({ run.layoutBox(), lineIndex });
        }
        // A line that does not fit in the fragmentainer starts the next one, unless it is at the start of this one, or taller than one
        // (css-break-3 §4.4).
        if (fragmentainerEnd && !lineIndexAtFragmentainerEnd && LayoutUnit { lineLogicalRect.bottom() } > fragmentainerEnd->logicalBottom && (lineCountBefore || fragmentainerEnd->hasContentBefore) && LayoutUnit { lineLogicalRect.height() } <= fragmentainerEnd->blockSize) {
            lineIndexAtFragmentainerEnd = lineCountBefore;
            spaceShortage = lineLogicalRect.bottom() - fragmentainerEnd->logicalBottom;
        }
        // The block-level box on the line goes to the next fragmentainer, which its own walk found, or its initial letter does: the break is
        // right before its line.
        auto breaksBeforeLine = lineLayoutResult.blockContentBreak == BlockContentBreak::Before || lineLayoutResult.initialLetterGoesToNextFragmentainer;
        if (fragmentainerEnd && breaksBeforeLine && !lineIndexAtFragmentainerEnd && (lineCountBefore || fragmentainerEnd->hasContentBefore)) {
            lineIndexAtFragmentainerEnd = lineCountBefore;
            breakBetweenLines(false);
            return layoutResult;
        }
        if (lineIndexAtFragmentainerEnd && layoutResult->displayContent.lines.size() - *lineIndexAtFragmentainerEnd >= fragmentainerEnd->widows) {
            breakBetweenLines(true);
            return layoutResult;
        }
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
        // A block-level box that breaks inside at the end of the fragmentainer ends it with its line, and continues on the first line of the
        // next one.
        if (fragmentainerEnd && lineLayoutResult.blockContentBreak == BlockContentBreak::Inside && !lineIndexAtFragmentainerEnd) {
            auto blockLine = PreviousLine { lineIndex, lineLayoutResult.contentGeometry.trailingOverflowingContentWidth, true, lineLayoutResult.hasContentfulInFlowContent(), lineLayoutResult.directionality.inlineBaseDirection, WTF::move(lineLayoutResult.floatContent.suspendedFloats) };
            layoutResult->breakToken = InlineBreakToken { lineInput.needsLayoutRange.start, WTF::move(blockLine), spaceShortage, true, lineIndex + 1 };
            layoutResult->range = isResumingAfterBreak ? InlineLayoutResult::Range::FromBreak : InlineLayoutResult::Range::Full;
            return layoutResult;
        }

        auto lineContentEnd = lineLayoutResult.inlineItemRange.end;
        leadingInlineItemPosition = InlineFormattingUtils::leadingInlineItemPositionForNextLine(lineLayoutResult, previousLineEnd, needsLayoutRange.end);

        auto isEndOfContent = leadingInlineItemPosition == needsLayoutRange.end && lineLayoutResult.floatContent.suspendedFloats.isEmpty();
        // A block-level box that ends with a column spanner ends the fragmentainer, a multi-column line, after its line, and the content after it
        // starts the next one.
        if (fragmentainerEnd && lineLayoutResult.blockContentBreak == BlockContentBreak::After && !lineIndexAtFragmentainerEnd && !isEndOfContent) {
            auto blockLine = PreviousLine { lineIndex, lineLayoutResult.contentGeometry.trailingOverflowingContentWidth, true, lineLayoutResult.hasContentfulInFlowContent(), lineLayoutResult.directionality.inlineBaseDirection, WTF::move(lineLayoutResult.floatContent.suspendedFloats) };
            layoutResult->breakToken = InlineBreakToken { leadingInlineItemPosition, WTF::move(blockLine), spaceShortage, false, lineIndex + 1 };
            layoutResult->range = isResumingAfterBreak ? InlineLayoutResult::Range::FromBreak : InlineLayoutResult::Range::Full;
            return layoutResult;
        }
        if (isEndOfContent && lineIndexAtFragmentainerEnd) {
            breakBetweenLines(true);
            return layoutResult;
        }
        if (isEndOfContent) {
            layoutResult->range = isResumingAfterBreak ? InlineLayoutResult::Range::FromBreak : !isPartialLayout ? InlineLayoutResult::Range::Full : InlineLayoutResult::Range::FullFromDamage;
            break;
        }

        if (isPartialLayout && mayExitFromPartialLayout(*lineDamage, lineIndex, layoutResult->displayContent.boxes)) {
            layoutResult->range = InlineLayoutResult::Range::PartialFromDamage;
            break;
        }

        if (formattingUtils().shouldDiscardRemainingContentInBlockDirection()) {
            resetBoxGeometriesForDiscardedContent({ leadingInlineItemPosition, needsLayoutRange.end }, lineLayoutResult.floatContent.suspendedFloats);
            layoutResult->range = isResumingAfterBreak ? InlineLayoutResult::Range::FromBreak : !isPartialLayout ? InlineLayoutResult::Range::Full : InlineLayoutResult::Range::FullFromDamage;
            layoutResult->lineClamp.didDiscardContent = true;
            // The clamp point ends the content, whose lines up to it orphans and widows count, like at its end. The lines after the break,
            // the clamped one included, go to the next fragmentainer, where the content is clamped.
            if (lineIndexAtFragmentainerEnd) {
                breakBetweenLines(true);
                layoutResult->lineClamp = { };
            }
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

    InlineItemsBuilder { inlineContentCache, root(), m_globalLayoutState->securityOrigin() }.build({ });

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
            // Its content breaks from where it goes, which the block formatting context pushes it from when none of it fits.
            integrationUtils().layoutFloatContent(downcast<ElementBox>(floatBox), floatBoxGeometry);
            placedFloats.add(floatingContext.makeFloatItem(floatBox, floatBoxGeometry, containingBlock.borderBoxTopLeft));
            continue;
        }
        ASSERT_NOT_REACHED();
    }
}

bool InlineFormattingContext::pushesFloat(const Box& floatBox, const BoxGeometry& floatBoxGeometry, std::optional<bool> isBreakBeforeFloatContent) const
{
    if (!m_fragmentainerEnd)
        return false;
    if (m_fragmentainerEnd->hasFloatsPushedBefore || !m_pushedFloats.isEmpty())
        return true;
    // Forced breaks apply to floats in the normal flow of the root too (css-break-3 §3.1), but not at the start of the fragmentainer.
    using ForcedBreaks = ConstraintsForInlineContent::FragmentainerEnd::ForcedBreaks;
    if (auto forcedBreaks = m_fragmentainerEnd->forcedBreaks; forcedBreaks != ForcedBreaks::None) {
        auto breakBefore = floatBox.style().breakBefore();
        auto fragmentainerLogicalTop = m_fragmentainerEnd->logicalBottom - m_fragmentainerEnd->blockSize;
        if ((forcedBreaks == ForcedBreaks::Page ? alwaysPageBreak(breakBefore) : breakBefore == BreakBetween::Column) && BoxGeometry::marginBoxRect(floatBoxGeometry).top() > fragmentainerLogicalTop)
            return true;
    }
    // One whose content breaks goes when none of its content fits, at the break before the float (css-break-3 §4.1).
    if (isBreakBeforeFloatContent)
        return *isBreakBeforeFloatContent;
    // The margin box of an unsplittable float that does not fit moves to the next fragmentainer, unless it is at the start of the fragmentainer,
    // or taller than one.
    auto marginBox = BoxGeometry::marginBoxRect(floatBoxGeometry);
    auto fragmentainerLogicalTop = m_fragmentainerEnd->logicalBottom - m_fragmentainerEnd->blockSize;
    return marginBox.top() > fragmentainerLogicalTop && marginBox.bottom() > m_fragmentainerEnd->logicalBottom && marginBox.height() <= m_fragmentainerEnd->blockSize;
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
        if (!Line::restoreTrimmedTrailingWhitespace(lineContent.trimmedTrailingWhitespaceWidth, lineContent.runs, lineContent.inlineItemRange, inlineContentCache.inlineItems().content())) {
            ASSERT_NOT_REACHED();
            return false;
        }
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
static inline bool isOkToAccessBoxGeometry(const Box& layoutBox, const ElementBox& rootBlockContainer, std::optional<InlineFormattingContext::EscapeReason> escapeReason)
{
    if (escapeReason == InlineFormattingContext::EscapeReason::InkOverflowNeedsInitialContiningBlockForStrokeWidth && is<InitialContainingBlock>(layoutBox))
        return true;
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

const BoxGeometry& InlineFormattingContext::geometryForBox(const Box& layoutBox, std::optional<EscapeReason> escapeReason) const
{
    ASSERT_UNUSED(escapeReason, isOkToAccessBoxGeometry(layoutBox, root(), escapeReason));
    return m_globalLayoutState->geometryForBox(layoutBox);
}

BoxGeometry& InlineFormattingContext::geometryForBox(const Box& layoutBox)
{
    ASSERT(isOkToAccessBoxGeometry(layoutBox, root(), { }));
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
    InlineItemsBuilder { inlineContentCache, root(), m_globalLayoutState->securityOrigin() }.build(startPositionForInlineItemsBuilding());
    if (lineDamage)
        lineDamage->setInlineItemListClean();
    inlineContentCache.clearMaximumIntrinsicWidthLineContent();
}

}
