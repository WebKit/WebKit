/*
 * Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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
#include "InlineFormattingUtils.h"

#include "FloatingContext.h"
#include "FontCascade.h"
#include "InlineDisplayContent.h"
#include "InlineLevelBoxInlines.h"
#include "InlineLineBoxVerticalAligner.h"
#include "InlineLineTypes.h"
#include "InlineQuirks.h"
#include "LayoutBoxInlines.h"
#include "LayoutElementBox.h"
#include "LayoutIntegrationUtils.h"
#include "RenderObjectDocument.h"
#include "RubyFormattingContext.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "TextUtil.h"
#include <ranges>

namespace WebCore::Layout {

InlineFormattingUtils::InlineFormattingUtils(const InlineFormattingContext& inlineFormattingContext)
    : m_inlineFormattingContext(inlineFormattingContext)
{
}

InlineLayoutUnit InlineFormattingUtils::logicalTopForNextLine(const LineLayoutResult& lineLayoutResult, const InlineRect& lineLogicalRect, const FloatingContext& floatingContext) const
{
    auto didManageToPlaceInlineContentOrFloat = !lineLayoutResult.inlineItemRange.isEmpty();
    if (didManageToPlaceInlineContentOrFloat) {
        auto logicalTopCandidateByContent = [&] {
            // Normally the next line's logical top is the previous line's logical bottom, but when the line ends
            // with the clear property set, the next line needs to clear the existing floats.
            if (!lineLayoutResult.hasContentfulInlineContent())
                return lineLogicalRect.bottom();
            CheckedRef lastRunLayoutBox = lineLayoutResult.runs.last().layoutBox();
            if (!lastRunLayoutBox->hasFloatClear() || lastRunLayoutBox->isOutOfFlowPositioned())
                return lineLogicalRect.bottom();
            auto blockAxisPositionWithClearance = floatingContext.blockAxisPositionWithClearance(lastRunLayoutBox.get(), formattingContext().geometryForBox(lastRunLayoutBox.get()), { });
            if (!blockAxisPositionWithClearance)
                return lineLogicalRect.bottom();
            return std::max(lineLogicalRect.bottom(), InlineLayoutUnit(blockAxisPositionWithClearance->position));
        };
        return logicalTopCandidateByContent();
    }

    auto intrusiveFloatBottom = [&]() -> std::optional<InlineLayoutUnit> {
        // Floats must have prevented us placing any content on the line.
        // Move next line below the intrusive float(s).
        ASSERT(!lineLayoutResult.hasContentfulInlineContent() || lineLayoutResult.runs[0].isLineSpanningInlineBoxStart());
        auto nextLineLogicalTop = [&]() -> LayoutUnit {
            if (auto nextLineLogicalTopCandidate = lineLayoutResult.hintForNextLineTopToAvoidIntrusiveFloat)
                return LayoutUnit { *nextLineLogicalTopCandidate };
            // We have to have a hint when intrusive floats prevented any inline content placement.
            ASSERT_NOT_REACHED();
            return LayoutUnit { lineLogicalRect.top() + protect(formattingContext().root().style())->usedLineHeight() };
        };
        auto floatConstraints = floatingContext.constraints(AxisPosition<FormattingContextRoot> { toLayoutUnit(lineLogicalRect.top()) }, AxisPosition<FormattingContextRoot> { nextLineLogicalTop() }, FloatingContext::MayBeAboveLastFloat::Yes);
        if (floatConstraints.start && floatConstraints.end) {
            // In case of left and right constraints, we need to pick the one that's closer to the current line.
            return std::min(floatConstraints.start->y(), floatConstraints.end->y()).value();
        }
        if (floatConstraints.start)
            return floatConstraints.start->y().value();
        if (floatConstraints.end)
            return floatConstraints.end->y().value();
        // If we didn't manage to place a content on this vertical position due to intrusive floats, we have to have
        // at least one float here.
        ASSERT_NOT_REACHED();
        return { };
    };
    if (auto firstAvailableVerticalPosition = intrusiveFloatBottom(); firstAvailableVerticalPosition && *firstAvailableVerticalPosition > lineLogicalRect.top())
        return *firstAvailableVerticalPosition;
    // Do not get stuck on the same vertical position even when we find ourselves in this unexpected state.
    return ceil(nextafter(lineLogicalRect.bottom(), std::numeric_limits<float>::max()));
}

bool InlineFormattingUtils::inlineLevelBoxAffectsLineBox(const InlineLevelBox& inlineLevelBox, const LineBox& lineBox) const
{
    if (!inlineLevelBox.mayStretchLineBox())
        return false;

    // https://drafts.csswg.org/css-overflow-4/#block-ellipsis
    // "If this results in the entire contents of the line box being displaced, the line box is considered to contain a strut styled according to the root inline box"
    if (lineBox.blockEllipsisDisplacesEntireContent())
        return inlineLevelBox.isRootInlineBox();

    if (inlineLevelBox.isLineBreakBox()) {
        // A line break box affects the line box when it has a non-default
        // line-height (e.g. br { line-height: 200px }).
        if (inlineLevelBox.isPreferredLineHeightFontMetricsBased())
            return false;
        return formattingContext().layoutState().inStandardsMode() ? true : InlineQuirks::lineBreakBoxIsOnlyContentOnLine(lineBox);
    }
    if (inlineLevelBox.isInlineBox())
        return formattingContext().layoutState().inStandardsMode() ? true : formattingContext().quirks().inlineBoxAffectsLineBox(inlineLevelBox);
    if (inlineLevelBox.isAtomicInlineBox())
        return !inlineLevelBox.layoutBox().isRubyAnnotationBox();
    return false;
}

InlineRect InlineFormattingUtils::flipPhysicalRectToLogicalForWritingMode(const InlineRect& physicalRect, WritingMode writingMode)
{
    switch (writingMode.blockDirection()) {
    case FlowDirection::TopToBottom:
    case FlowDirection::BottomToTop:
        return physicalRect;
    case FlowDirection::LeftToRight:
    case FlowDirection::RightToLeft:
        // FIXME: While vertical-lr and vertical-rl modes do differ in the ordering direction of line boxes
        // in a block container (see: https://drafts.csswg.org/css-writing-modes/#block-flow)
        // we ignore it for now as RenderBlock takes care of it for us.
        return InlineRect { physicalRect.left(), physicalRect.top(), physicalRect.height(), physicalRect.width() };
    }
    ASSERT_NOT_REACHED();
    return physicalRect;
}

InlineLayoutUnit InlineFormattingUtils::computedTextIndentForFirstLine(const ElementBox& root, InlineLayoutUnit availableWidth)
{
    auto shouldIndent = root.style().textIndent().eachLine.has_value() || (root.isAnonymousTextIndentCandidateForIntegration() || !root.isAnonymous() || (!root.isInlineIntegrationRoot() && root.parent().firstInFlowChild() == &root));
    // Specifying 'hanging' inverts whether the line should be indented or not.
    if (shouldIndent == root.style().textIndent().hanging.has_value())
        return { };
    auto& textIndentAmount = root.style().textIndent().amount;
    return textIndentAmount == 0_css_px ? 0.f : Style::evaluate<InlineLayoutUnit>(textIndentAmount, availableWidth, root.style().usedZoomForLength());
}

InlineLayoutUnit InlineFormattingUtils::computedTextIndent(IsIntrinsicWidthMode isIntrinsicWidthMode, IsFirstFormattedLine isFirstFormattedLine, std::optional<PreviousLineEndsParagraph> previousLineEndsParagraph, InlineLayoutUnit availableWidth) const
{
    CheckedRef root = formattingContext().root();

    // text-indent property specifies the indentation applied to lines of inline content in a block.
    // The indent is treated as a margin applied to the start edge of the line box.
    // The first formatted line of an element is always indented. For example, the first line of an anonymous block box
    // is only affected if it is the first child of its parent element.
    // If 'each-line' is specified, indentation also applies to all lines where the previous line ends with a hard break.
    // [Integration] root()->parent() would normally produce a valid layout box.
    auto shouldIndent = false;
    if (root->style().textIndent().eachLine.has_value())
        shouldIndent = isFirstFormattedLine == IsFirstFormattedLine::Yes || (previousLineEndsParagraph && *previousLineEndsParagraph == PreviousLineEndsParagraph::Yes);
    else if (root->isAnonymousTextIndentCandidateForIntegration()
        || !root->isAnonymous()
        || (!root->isInlineIntegrationRoot() && root->parent().firstInFlowChild() == root.ptr()))
            shouldIndent = isFirstFormattedLine == IsFirstFormattedLine::Yes;

    // Specifying 'hanging' inverts whether the line should be indented or not.
    if (root->style().textIndent().hanging.has_value())
        shouldIndent = !shouldIndent;

    if (!shouldIndent)
        return { };

    auto& textIndentAmount = root->style().textIndent().amount;
    if (textIndentAmount == 0_css_px)
        return { };
    if (isIntrinsicWidthMode == IsIntrinsicWidthMode::Yes && textIndentAmount.isPercentOrCalculated()) {
        // Percentages and calc() expressions containing percentages must be treated as 0
        // for the purpose of calculating intrinsic size contributions, with a zero percentage
        // basis so fixed-length components in calc() are still preserved.
        // https://drafts.csswg.org/css-text/#text-indent-property
        return Style::evaluate<InlineLayoutUnit>(textIndentAmount, 0, root->style().usedZoomForLength());
    }
    return Style::evaluate<InlineLayoutUnit>(textIndentAmount, availableWidth, root->style().usedZoomForLength());
}

InlineLayoutUnit InlineFormattingUtils::initialLineHeight(bool isFirstLine) const
{
    if (formattingContext().layoutState().inStandardsMode())
        return isFirstLine ? protect(formattingContext().root().firstLineStyle())->usedLineHeight() : protect(formattingContext().root().style())->usedLineHeight();
    return formattingContext().quirks().initialLineHeight();
}

FloatingContext::Constraints InlineFormattingUtils::floatConstraintsForLine(InlineLayoutUnit lineLogicalTop, InlineLayoutUnit contentLogicalHeight, const FloatingContext& floatingContext) const
{
    auto logicalTopCandidate = LayoutUnit { lineLogicalTop };
    auto logicalBottomCandidate = LayoutUnit { lineLogicalTop + contentLogicalHeight };
    if (logicalTopCandidate.mightBeSaturated() || logicalBottomCandidate.mightBeSaturated())
        return { };
    // Check for intruding floats and adjust logical left/available width for this line accordingly.
    return floatingContext.constraints(AxisPosition<FormattingContextRoot> { logicalTopCandidate }, AxisPosition<FormattingContextRoot> { logicalBottomCandidate }, FloatingContext::MayBeAboveLastFloat::Yes);
}

InlineLayoutUnit InlineFormattingUtils::horizontalAlignmentOffset(const Style::ComputedStyle& rootStyle, InlineLayoutUnit contentLogicalRight, InlineLayoutUnit lineLogicalWidth, InlineLayoutUnit hangingTrailingWidth, bool isLastLineOrLineEndsWithForcedLineBreak, std::optional<TextDirection> inlineBaseDirectionOverride)
{
    // Depending on the line's alignment/justification, the hanging glyph can be placed outside the line box.
    if (hangingTrailingWidth) {
        // If white-space is set to pre-wrap, the UA must (unconditionally) hang this sequence, unless the sequence is followed
        // by a forced line break, in which case it must conditionally hang the sequence is instead.
        // Note that end of last line in a paragraph is considered a forced break.
        auto isConditionalHanging = isLastLineOrLineEndsWithForcedLineBreak;
        // In some cases, a glyph at the end of a line can conditionally hang: it hangs only if it does not otherwise fit in the line prior to justification.
        if (isConditionalHanging) {
            // FIXME: Conditional hanging needs partial overflow trimming at glyph boundary, one by one until they fit.
            contentLogicalRight = std::min(contentLogicalRight, lineLogicalWidth);
        } else
            contentLogicalRight -= hangingTrailingWidth;
    }

    auto horizontalAvailableSpace = lineLogicalWidth - contentLogicalRight;

    if (horizontalAvailableSpace <= 0)
        return { };

    auto isLeftToRightDirection = inlineBaseDirectionOverride.value_or(rootStyle.writingMode().bidiDirection()) == TextDirection::LTR;

    auto computedHorizontalAlignment = [&] {
        auto textAlign = rootStyle.textAlign();
        if (!isLastLineOrLineEndsWithForcedLineBreak)
            return textAlign;
        // The last line before a forced break or the end of the block is aligned according to text-align-last.
        switch (rootStyle.textAlignLast()) {
        case Style::TextAlignLast::Auto:
            if (textAlign == Style::TextAlign::Justify)
                return Style::TextAlign::Start;
            return textAlign;
        case Style::TextAlignLast::Start:
            return Style::TextAlign::Start;
        case Style::TextAlignLast::End:
            return Style::TextAlign::End;
        case Style::TextAlignLast::Left:
            return Style::TextAlign::Left;
        case Style::TextAlignLast::Right:
            return Style::TextAlign::Right;
        case Style::TextAlignLast::Center:
            return Style::TextAlign::Center;
        case Style::TextAlignLast::Justify:
            return Style::TextAlign::Justify;
        default:
            ASSERT_NOT_REACHED();
            return Style::TextAlign::Start;
        }
    };

    switch (computedHorizontalAlignment()) {
    case Style::TextAlign::Left:
    case Style::TextAlign::WebKitLeft:
        if (!isLeftToRightDirection)
            return horizontalAvailableSpace;
        [[fallthrough]];
    case Style::TextAlign::Start:
        return { };
    case Style::TextAlign::Right:
    case Style::TextAlign::WebKitRight:
        if (!isLeftToRightDirection)
            return { };
        [[fallthrough]];
    case Style::TextAlign::End:
        return horizontalAvailableSpace;
    case Style::TextAlign::Center:
    case Style::TextAlign::WebKitCenter:
        return horizontalAvailableSpace / 2;
    case Style::TextAlign::Justify:
        // Style::TextAlign::Justify is a run alignment (and we only do inline box alignment here)
        return { };
    default:
        ASSERT_NOT_IMPLEMENTED_YET();
        return { };
    }
    ASSERT_NOT_REACHED();
    return { };
}

InlineItemPosition InlineFormattingUtils::leadingInlineItemPositionForNextLine(const LineLayoutResult& lineLayoutResult, std::optional<InlineItemPosition> previousLineContentEnd, InlineItemPosition layoutRangeEnd)
{
    auto lineContentEnd = lineLayoutResult.inlineItemRange.end;
    if (!previousLineContentEnd)
        return lineContentEnd;
    if (previousLineContentEnd->index < lineContentEnd.index || (previousLineContentEnd->index == lineContentEnd.index && previousLineContentEnd->offset < lineContentEnd.offset)) {
        // Either full or partial advancing.
        return lineContentEnd;
    }
    if (lineContentEnd == *previousLineContentEnd && (!lineLayoutResult.floatContent.hasIntrusiveFloat.isEmpty() || !lineLayoutResult.floatContent.placedFloats.isEmpty())) {
        // Couldn't manage to put any content on line due to floats.
        return lineContentEnd;
    }
    if (lineContentEnd == *previousLineContentEnd && lineLayoutResult.blockEllipsis) {
        // The block ellipsis displaced the entire content of this line. The next line is past the clamp point and does not get an ellipsis, so it makes progress.
        return lineContentEnd;
    }
    if (lineContentEnd == layoutRangeEnd) {
        // End of content.
        return layoutRangeEnd;
    }
    // This looks like a partial content and we are stuck. Let's force-move over to the next inline item.
    // We certainly lose some content, but we would be busy looping otherwise.
    ASSERT_NOT_REACHED();
    return { std::min(lineContentEnd.index + 1, layoutRangeEnd.index), { } };
}

InlineLayoutUnit InlineFormattingUtils::inlineItemWidth(const InlineItem& inlineItem, InlineLayoutUnit contentLogicalLeft, bool useFirstLineStyle) const
{
    if (auto* inlineTextItem = dynamicDowncast<InlineTextItem>(inlineItem)) {
        if (auto contentWidth = inlineTextItem->width())
            return *contentWidth;
        auto& fontCascade = useFirstLineStyle ? inlineTextItem->firstLineStyle().fontCascade() : inlineTextItem->style().fontCascade();
        if (!inlineTextItem->isWhitespace() || InlineTextItem::shouldPreserveSpacesAndTabs(*inlineTextItem))
            return TextUtil::width(*inlineTextItem, fontCascade, contentLogicalLeft);
        return TextUtil::width(*inlineTextItem, fontCascade, inlineTextItem->start(), inlineTextItem->start() + 1, contentLogicalLeft);
    }

    if (inlineItem.isLineBreak() || inlineItem.isWordBreakOpportunity())
        return { };

    CheckedRef layoutBox = inlineItem.layoutBox();
    auto& boxGeometry = formattingContext().geometryForBox(layoutBox.get());

    if (layoutBox->isReplacedBox())
        return boxGeometry.marginBoxWidth();

    if (inlineItem.isInlineBoxStart())
        return boxGeometry.marginStart() + boxGeometry.borderStart() + boxGeometry.paddingStart();

    if (inlineItem.isInlineBoxEnd())
        return boxGeometry.marginEnd() + boxGeometry.borderEnd() + boxGeometry.paddingEnd();

    if (inlineItem.isOutOfFlow())
        return { };

    if (inlineItem.isBlock())
        return boxGeometry.marginBoxWidth();

    // Non-replaced inline box (e.g. inline-block)
    return boxGeometry.marginBoxWidth();
}

InlineLayoutUnit InlineFormattingUtils::intrinsicMarginBoxWidth(const ElementBox& box, IntrinsicWidthMode intrinsicWidthMode) const
{
    // The box's content is the render tree's to lay out, so it is the render tree that knows the box's width under this constraint.
    auto& integrationUtils = formattingContext().integrationUtils();
    auto contribution = intrinsicWidthMode == IntrinsicWidthMode::Minimum ? integrationUtils.minContentLogicalWidthContribution(box) : integrationUtils.maxContentLogicalWidthContribution(box);
    auto& boxGeometry = formattingContext().geometryForBox(box);
    return contribution + boxGeometry.marginStart() + boxGeometry.marginEnd();
}

static inline bool endsWithSoftWrapOpportunity(const InlineTextItem& previousInlineTextItem, const InlineTextItem& nextInlineTextItem)
{
    ASSERT(!nextInlineTextItem.isWhitespace());
    // We are at the position after a whitespace.
    if (previousInlineTextItem.isWhitespace())
        return true;
    // When both these non-whitespace runs belong to the same layout box with the same bidi level, it's guaranteed that
    // they are split at a soft breaking opportunity. See InlineItemsBuilder::moveToNextBreakablePosition.
    if (&previousInlineTextItem.inlineTextBox() == &nextInlineTextItem.inlineTextBox()) {
        if (previousInlineTextItem.bidiLevel() == nextInlineTextItem.bidiLevel())
            return true;
        // The bidi boundary may or may not be the reason for splitting the inline text box content.
        // FIXME: We could add a "reason flag" to InlineTextItem to tell why the split happened.
        CheckedRef style = previousInlineTextItem.style();
        auto lineBreakIteratorFactory = CachedLineBreakIteratorFactory { previousInlineTextItem.inlineTextBox().content(), Style::toPlatform(style->usedLocale()).impl(), TextUtil::lineBreakIteratorMode(style->lineBreak()), TextUtil::contentAnalysis(style->wordBreak()) };
        auto softWrapOpportunityCandidate = nextInlineTextItem.start();
        return TextUtil::findNextBreakablePosition(lineBreakIteratorFactory, softWrapOpportunityCandidate, style.get()) == softWrapOpportunityCandidate;
    }
    return TextUtil::mayBreakInBetween(previousInlineTextItem, nextInlineTextItem);
}

static inline const ElementBox& nearestCommonAncestor(const Box& first, const Box& second, const ElementBox& rootBox)
{
    SUPPRESS_UNCHECKED_LOCAL auto& firstParent = first.parent();
    SUPPRESS_UNCHECKED_LOCAL auto& secondParent = second.parent();
    // Cover a few common cases first.
    // 'some content'
    if (&firstParent == &secondParent)
        return firstParent;
    // some<span>content</span>
    if (&secondParent != &rootBox && &secondParent.parent() == &firstParent)
        return firstParent;
    // <span>some</span>content
    if (&firstParent != &rootBox && &firstParent.parent() == &secondParent)
        return secondParent;
    // <span>some</span><span>content</span>
    if (&firstParent != &rootBox && &secondParent != &rootBox && &firstParent.parent() == &secondParent.parent())
        return firstParent.parent();

    HashSet<CheckedRef<const ElementBox>> descendantsSet;
    for (SUPPRESS_UNCHECKED_LOCAL auto* descendant = &firstParent; descendant != &rootBox; descendant = &descendant->parent())
        descendantsSet.add(*descendant);
    for (SUPPRESS_UNCHECKED_LOCAL auto* descendant = &secondParent; descendant != &rootBox; descendant = &descendant->parent()) {
        if (!descendantsSet.add(*descendant).isNewEntry)
            return *descendant;
    }
    return rootBox;
}

bool InlineFormattingUtils::isAtSoftWrapOpportunity(const InlineItem& previous, const InlineItem& next, std::optional<IntrinsicWidthMode> intrinsicWidthMode) const
{
    // FIXME: Transition no-wrapping logic from InlineContentBreaker to here where we compute the soft wrap opportunity indexes.
    // "is at" simple means that there's a soft wrap opportunity right after the [previous].
    // [text][ ][text][inline box start]... (<div>text content<span>..</div>)
    // soft wrap indexes: 0 and 1 definitely, 2 depends on the content after the [inline box start].

    // https://www.w3.org/TR/css-text-4/#line-break-details
    // Figure out if the new incoming content puts the uncommitted content on a soft wrap opportunity.
    // e.g. [inline box start][prior_continuous_content][inline box end] (<span>prior_continuous_content</span>)
    // An incoming <img> box would enable us to commit the "<span>prior_continuous_content</span>" content
    // but an incoming text content would not necessarily.
    ASSERT(previous.isText() || previous.isAtomicInlineBox() || previous.layoutBox().isRubyInlineBox());
    ASSERT(next.isText() || next.isAtomicInlineBox() || next.layoutBox().isRubyInlineBox());

    // Text has the white-space of its own style. It differs from the parent box style for text in a display: contents element.
    auto wrappingStyle = [](auto& inlineItem) -> const Style::ComputedStyle& {
        return inlineItem.isText() ? inlineItem.style() : inlineItem.layoutBox().parent().style();
    };
    auto mayWrapPrevious = TextUtil::isWrappingAllowed(wrappingStyle(previous));
    auto mayWrapNext = TextUtil::isWrappingAllowed(wrappingStyle(next));
    if (&previous.layoutBox().parent() == &next.layoutBox().parent() && !mayWrapPrevious && !mayWrapNext)
        return false;

    auto isMarkerContent = [](auto& inlineItem) {
        return inlineItem.layoutBox().parent().style().isListMarkerStyle();
    };
    if (isMarkerContent(previous) && !isMarkerContent(next))
        return TextUtil::isWrappingAllowed(nearestCommonAncestor(protect(previous.layoutBox()), protect(next.layoutBox()), protect(formattingContext().root())).style());

    if (is<InlineTextItem>(previous) && is<InlineTextItem>(next)) {
        auto& previousInlineTextItem = uncheckedDowncast<InlineTextItem>(previous);
        auto& nextInlineTextItem = uncheckedDowncast<InlineTextItem>(next);
        if (previousInlineTextItem.isWhitespace() || nextInlineTextItem.isWhitespace()) {
            // For soft wrap opportunities created by characters that disappear at the line break (e.g. U+0020 SPACE), properties on the box directly
            // containing that character control the line breaking at that opportunity.
            // "<nowrap> </nowrap>after"
            if (previousInlineTextItem.isWhitespace())
                return mayWrapPrevious;

            // "<span>before</span><nowrap> </nowrap>"
            if (!mayWrapNext)
                return false;
            // 'white-space: break-spaces' and '-webkit-line-break: after-white-space': line breaking opportunity exists after every preserved white space character, but not before.
            auto& style = nextInlineTextItem.style();
            return style.whiteSpaceCollapse() != WhiteSpaceCollapse::BreakSpaces && style.lineBreak() != LineBreak::AfterWhiteSpace;
        }
        if (previous.style().lineBreak() == LineBreak::Anywhere || next.style().lineBreak() == LineBreak::Anywhere) {
            // which elements’ line-break, word-break, and overflow-wrap properties control the determination of soft wrap opportunities at such boundaries is undefined in this level.
            // There is a soft wrap opportunity around every typographic character unit, including around any punctuation character or preserved white spaces, or in the middle of words.
            return true;
        }
        // Both previous and next items are non-whitespace text.
        // [text][text] : is a continuous content.
        // [text-][text] : after [hyphen] position is a soft wrap opportunity.
        auto previousAndNextHaveSameParent = &previousInlineTextItem.layoutBox().parent() == &nextInlineTextItem.layoutBox().parent();
        if (previousAndNextHaveSameParent && !TextUtil::isWrappingAllowed(previousInlineTextItem.style()) && !TextUtil::isWrappingAllowed(nextInlineTextItem.style()))
            return false;
        // For soft wrap opportunities defined by the boundary between two characters, the white-space property on the nearest common ancestor of the two characters controls breaking.
        if (!endsWithSoftWrapOpportunity(previousInlineTextItem, nextInlineTextItem))
            return false;
        return TextUtil::isWrappingAllowed(nearestCommonAncestor(protect(previousInlineTextItem.layoutBox()), protect(nextInlineTextItem.layoutBox()), protect(formattingContext().root())).style());
    }
    if (previous.isAtomicInlineBox() || next.isAtomicInlineBox()) {
        auto isImageWithNoSoftWrapOpportunityNextTo = [&](auto& inlineItem, auto& adjacentInlineItem) {
            if (!inlineItem.layoutBox().isImage() || formattingContext().quirks().hasSoftWrapOpportunityAroundImages(intrinsicWidthMode))
                return false;
            // Whitespace next to the image is a soft wrap opportunity of its own.
            auto* adjacentInlineTextItem = dynamicDowncast<InlineTextItem>(adjacentInlineItem);
            return !adjacentInlineTextItem || !adjacentInlineTextItem->isWhitespace();
        };
        if (isImageWithNoSoftWrapOpportunityNextTo(previous, next) || isImageWithNoSoftWrapOpportunityNextTo(next, previous))
            return false;
        // [text][inline box start][inline box end][inline box] (text<span></span><img>) : there's a soft wrap opportunity between the [text] and [img].
        // The line breaking behavior of a replaced element or other atomic inline is equivalent to an ideographic character.
        return true;
    }

    ASSERT_NOT_REACHED();
    return true;
}

size_t InlineFormattingUtils::nextWrapOpportunity(size_t startIndex, const InlineItemRange& layoutRange, std::span<const InlineItem> inlineItemList, std::optional<IntrinsicWidthMode> intrinsicWidthMode) const
{
    // 1. Find the start candidate by skipping leading non-content items e.g "<span><span>start". Opportunity is after "<span><span>".
    // 2. Find the end candidate by skipping non-content items inbetween e.g. "<span><span>start</span>end". Opportunity is after "</span>".
    // 3. Check if there's a soft wrap opportunity between the 2 candidate inline items and repeat.
    // 4. Any force line break/explicit wrap content inbetween is considered as wrap opportunity.

    // [ex-][inline box start][inline box end][float][ample] (ex-<span></span><div style="float:left"></div>ample). Wrap index is at [ex-].
    // [ex][inline box start][amp-][inline box start][le] (ex<span>amp-<span>ample). Wrap index is at [amp-].
    // [ex-][inline box start][line break][ample] (ex-<span><br>ample). Wrap index is after [br].
    auto previousInlineItemIndex = std::optional<size_t> { };
    for (auto index = startIndex; index < layoutRange.endIndex(); ++index) {
        auto& currentItem = inlineItemList[index];
        if (currentItem.isLineBreak() || currentItem.isWordBreakOpportunity()) {
            // We always stop at explicit wrapping opportunities e.g. <br>. However the wrap position may be at later position.
            // e.g. <span><span><br></span></span> <- wrap position is after the second </span>
            // but in case of <span><br><span></span></span> <- wrap position is right after <br>.
            for (++index; index < layoutRange.endIndex() && inlineItemList[index].isInlineBoxEnd(); ++index) { }
            return index;
        }
        auto isInlineBox = currentItem.isInlineBoxStart() || currentItem.isInlineBoxEnd();
        if (isInlineBox) {
            // Need to see what comes next to decide.
            continue;
        }
        if (currentItem.isOutOfFlow()) {
            // This item is invisible to line breaking. Need to pretend it's not here.
            continue;
        }
        if (currentItem.isBlock()) {
            // Let's break before and after a block level box.
            auto wrappingPosition = index == startIndex ? std::min(index + 1, layoutRange.endIndex()) : index;
            return wrappingPosition;
        }
        ASSERT(currentItem.isText() || currentItem.isAtomicInlineBox() || currentItem.isFloat() || currentItem.layoutBox().isRubyInlineBox());
        if (currentItem.isFloat()) {
            // While floats are not part of the inline content and they are not supposed to introduce soft wrap opportunities,
            // e.g. [text][float box][float box][text][float box][text] is essentially just [text][text][text]
            // figuring out whether a float (or set of floats) should stay on the line or not (and handle potentially out of order inline items)
            // brings in unnecessary complexity.
            // For now let's always treat a float as a soft wrap opportunity.
            auto wrappingPosition = index == startIndex ? std::min(index + 1, layoutRange.endIndex()) : index;
            return wrappingPosition;
        }
        if (!previousInlineItemIndex) {
            previousInlineItemIndex = index;
            continue;
        }
        // At this point previous and current items are not necessarily adjacent items e.g "previous<span>current</span>"
        auto& previousItem = inlineItemList[*previousInlineItemIndex];
        if (isAtSoftWrapOpportunity(previousItem, currentItem, intrinsicWidthMode)) {
            if (*previousInlineItemIndex + 1 == index && (!previousItem.isText() || !currentItem.isText())) {
                // We only know the exact soft wrap opportunity index when the previous and current items are next to each other.
                return index;
            }
            // There's a soft wrap opportunity between 'previousInlineItemIndex' and 'index'.
            // Now forward-find from the start position to see where we can actually wrap.
            // [ex-][ample] vs. [ex-][inline box start][inline box end][ample]
            // where [ex-] is previousInlineItemIndex and [ample] is index.

            // inline content and their inline boxes form unbreakable content.
            // ex-<span></span>ample               : wrap opportunity is after "ex-<span></span>".
            // ex-<span>ample                      : wrap opportunity is after "ex-".
            // ex-<span><span></span></span>ample  : wrap opportunity is after "ex-<span><span></span></span>".
            // ex-</span></span>ample              : wrap opportunity is after "ex-</span></span>".
            // ex-</span><span>ample               : wrap opportunity is after "ex-</span>".
            // ex-<span><span>ample                : wrap opportunity is after "ex-".
            struct InlineBoxPosition {
                CheckedPtr<const Box> inlineBox;
                size_t index { 0 };
            };
            Vector<InlineBoxPosition> inlineBoxStack;
            auto start = *previousInlineItemIndex;
            auto end = index;
            // Soft wrap opportunity is at the first inline box that encloses the trailing content.
            for (auto candidateIndex = start + 1; candidateIndex < end; ++candidateIndex) {
                auto& inlineItem = inlineItemList[candidateIndex];
                ASSERT(inlineItem.isInlineBoxStartOrEnd() || inlineItem.isOutOfFlow());
                if (inlineItem.isInlineBoxStart())
                    inlineBoxStack.append({ &inlineItem.layoutBox(), candidateIndex });
                else if (inlineItem.isInlineBoxEnd() && !inlineBoxStack.isEmpty())
                    inlineBoxStack.removeLast();
            }
            return inlineBoxStack.isEmpty() ? index : inlineBoxStack.first().index;
        }
        previousInlineItemIndex = index;
    }
    return layoutRange.endIndex();
}

std::pair<InlineLayoutUnit, InlineLayoutUnit> InlineFormattingUtils::textEmphasisForInlineBox(const Box& layoutBox, const ElementBox& rootBox)
{
    // Generic, non-inline box inline-level content (e.g. replaced elements) can't have text-emphasis annotations.
    ASSERT(layoutBox.isInlineBox() || &layoutBox == &rootBox);

    CheckedRef style = layoutBox.style();
    auto hasTextEmphasis =  !style->textEmphasisStyle().isNone();
    if (!hasTextEmphasis)
        return { };
    auto emphasisPosition = style->textEmphasisPosition();
    // Normally we resolve visual -> logical values at pre-layout time, but emphasis values are not part of the general box geometry.
    auto hasAboveTextEmphasis = false;
    auto hasUnderTextEmphasis = false;
    if (style->writingMode().isVerticalTypographic()) {
        hasAboveTextEmphasis = !emphasisPosition.contains(Style::TextEmphasisPositionValue::Left);
        hasUnderTextEmphasis = !hasAboveTextEmphasis;
    } else {
        hasAboveTextEmphasis = !emphasisPosition.contains(Style::TextEmphasisPositionValue::Under);
        hasUnderTextEmphasis = !hasAboveTextEmphasis;
    }

    if (!hasAboveTextEmphasis && !hasUnderTextEmphasis)
        return { };

    auto enclosingRubyBase = [&]() -> const ElementBox* {
        if (&layoutBox == &rootBox)
            return nullptr;
        for (auto* ancestor = &layoutBox.parent(); ancestor != &rootBox; ancestor = &ancestor->parent()) {
            if (ancestor->isRubyBase())
                return ancestor;
        }
        return nullptr;
    };
    if (CheckedPtr rubyBase = enclosingRubyBase(); rubyBase && RubyFormattingContext::hasInterlinearAnnotation(*rubyBase)) {
        auto annotationPosition = rubyBase->style().rubyPosition();
        if ((hasAboveTextEmphasis && annotationPosition == RubyPosition::Over) || (hasUnderTextEmphasis && annotationPosition == RubyPosition::Under)) {
            // FIXME: Check if annotation box has content.
            return { };
        }
    }
    auto annotationSize = style->fontCascade().emphasisMarkHeight(style->textEmphasisStyle().markString());
    return { hasAboveTextEmphasis ? annotationSize : 0.f, hasAboveTextEmphasis ? 0.f : annotationSize };
}

LineEndingTruncationPolicy InlineFormattingUtils::lineEndingTruncationPolicy(const Style::ComputedStyle& rootStyle, size_t numberOfContentfulLines, std::optional<size_t> numberOfVisibleLinesAllowed, bool currentLineIsContentful)
{
    if (numberOfVisibleLinesAllowed) {
        if (!currentLineIsContentful) {
            // Content with no inline should never ever receive ellipsis.
            return LineEndingTruncationPolicy::NoTruncation;
        }
        if (numberOfContentfulLines >= *numberOfVisibleLinesAllowed) {
            // The clamped line's block ellipsis replaces the text-overflow ellipsis, while the lines below it are not visible at all.
            return numberOfContentfulLines == *numberOfVisibleLinesAllowed ? LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection : LineEndingTruncationPolicy::NoTruncation;
        }
        // Lines above the clamp point are not affected by clamping, so text-overflow is what may truncate them.
    }

    // Truncation is in effect when the block container has overflow other than visible.
    if (rootStyle.overflowX() != Overflow::Visible && !rootStyle.textOverflow().isClip())
        return LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection;
    return LineEndingTruncationPolicy::NoTruncation;
}

std::optional<LineLayoutResult::InlineContentEnding> InlineFormattingUtils::inlineContentEnding(const LineResult& lineContent)
{
    if (!lineContent.runs.isEmpty() && lineContent.runs.last().isBlock()) {
#if ASSERT_ENABLED
    for (auto& run : lineContent.runs)
        ASSERT(run.isLineSpanningInlineBoxStart() || run.isBlock());
#endif
        return { };
    }

    for (auto& run : lineContent.runs | std::views::reverse) {
        ASSERT(!run.isBlock());
        if (run.isOutOfFlow())
            continue;
        if (run.isLineBreak())
            return { LineLayoutResult::InlineContentEnding::LineBreak };
        // Line::addTrailingHyphen puts the hyphen on the last text run, which inline box boundaries and word break opportunities may follow (e.g. <span>hyph&shy;</span>).
        for (auto& trailingRun : lineContent.runs | std::views::reverse) {
            if (trailingRun.isText())
                return { trailingRun.textContent().needsHyphen ? LineLayoutResult::InlineContentEnding::Hyphen : LineLayoutResult::InlineContentEnding::Generic };
        }
        return { LineLayoutResult::InlineContentEnding::Generic };
    }
    return { };
}

bool InlineFormattingUtils::shouldDiscardRemainingContentInBlockDirection() const
{
    auto& inlineLayoutState = formattingContext().layoutState();
    auto lineClamp = inlineLayoutState.parentBlockLayoutState().lineClamp();
    if (!lineClamp || !lineClamp->shouldDiscardOverflow)
        return false;
    ASSERT(!lineClamp->isLegacy);
    return lineClamp->maximumLines == inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks();
}

std::optional<BlockOverflowEllipsis> InlineFormattingUtils::blockEllipsisForLine(std::optional<size_t> numberOfPrecedingLines) const
{
    auto& inlineLayoutState = formattingContext().layoutState();
    auto lineClamp = inlineLayoutState.parentBlockLayoutState().lineClamp();
    // Legacy line clamp truncates the clamped line's content after line breaking instead (see InlineDisplayLineBuilder::placeTrailingEllipsisIfNeeded).
    if (!lineClamp || lineClamp->isLegacy)
        return { };
    // Clamping is eager: the line that reaches the limit gets the ellipsis even when no content follows it.
    if (numberOfPrecedingLines.value_or(inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks()) + 1 != lineClamp->maximumLines)
        return { };

    CheckedRef root = formattingContext().root();
    CheckedRef styleForTruncation = root->isAnonymous() ? IntegrationUtils::firstNonAnonymousAncestorStyle(root) : root->style();
    auto ellipsisText = WTF::switchOn(styleForTruncation->blockEllipsis(),
        [&](const CSS::Keyword::NoEllipsis&) -> AtomString {
            return nullAtom();
        },
        [&](const CSS::Keyword::Ellipsis&) -> AtomString {
            return TextUtil::ellipsisText();
        },
        [&](const Style::String& string) -> AtomString {
            // https://drafts.csswg.org/css-overflow-4/#valdef-block-ellipsis-string
            return TextUtil::ellipsisStringWithCollapsedForcedLineBreaks(string.value);
        }
    );
    if (ellipsisText.isEmpty())
        return { };
    // The ellipsis is not part of ::first-line, and it is painted with the root style too (see EllipsisBoxPainter).
    // "The ellipsis is subject to the effects of the 'hanging punctuation' property."
    // https://drafts.csswg.org/css-overflow-4/#block-ellipsis
    CheckedRef rootStyle = root->style();
    auto logicalWidth = std::max(0.f, rootStyle->fontCascade().width(ellipsisText.string()));
    auto hangingWidth = TextUtil::hangablePunctuationEndWidth(ellipsisText.string(), rootStyle);
    return BlockOverflowEllipsis { ellipsisText, logicalWidth - hangingWidth, hangingWidth };
}

}
