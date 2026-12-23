/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "InlineDisplayLineBuilder.h"

#include "GraphicsContext.h"
#include "InlineDisplayContentBuilder.h"
#include "LayoutBoxGeometry.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextUtil.h"
#include <wtf/text/StringBuilder.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore::Layout {

NODELETE static InlineRect mapLineRectLogicalToPhysical(const InlineRect& lineLogicalRect, const LayoutSize formattingRootBorderBoxSize, WritingMode writingMode)
{
    if (writingMode.isHorizontal())
        return lineLogicalRect;
    if (writingMode.isLogicalLeftLineLeft())
        return { lineLogicalRect.left(), lineLogicalRect.top(), lineLogicalRect.height(), lineLogicalRect.width() };

    return {
        formattingRootBorderBoxSize.height() - lineLogicalRect.right(),
        lineLogicalRect.top(),
        lineLogicalRect.height(),
        lineLogicalRect.width()
    };
}

InlineDisplayLineBuilder::InlineDisplayLineBuilder(InlineFormattingContext& inlineFormattingContext, const ConstraintsForInlineContent& constraints)
    : m_inlineFormattingContext(inlineFormattingContext)
    , m_constraints(constraints)
{
}

InlineDisplayLineBuilder::EnclosingLineGeometry InlineDisplayLineBuilder::collectEnclosingLineGeometry(const LineLayoutResult& lineLayoutResult, const LineBox& lineBox, const InlineRect& lineBoxRect) const
{
    auto& rootInlineBox = lineBox.rootInlineBox();
    auto initialEnclosingTopAndBottom = [&]() -> std::tuple<std::optional<InlineLayoutUnit>, std::optional<InlineLayoutUnit>>  {
        if (!lineLayoutResult.hasContentfulInFlowContent() || !rootInlineBox.hasContent())
            return { };
        return {
            lineBoxRect.top() + rootInlineBox.logicalTop() - rootInlineBox.textEmphasisAbove().value_or(0.f),
            lineBoxRect.top() + rootInlineBox.logicalBottom() + rootInlineBox.textEmphasisBelow().value_or(0.f)
        };
    };
    auto [enclosingBorderBoxTop, enclosingBorderBoxBottom] = initialEnclosingTopAndBottom();
    auto enclosingContentAreaTop = enclosingBorderBoxTop;
    auto enclosingContentAreaBottom = enclosingBorderBoxBottom;
    auto contentOverflowRect = [&]() -> InlineRect {
        auto rect = lineBoxRect;
        auto rootInlineBoxWidth = lineBox.logicalRectForRootInlineBox().width();
        auto isLeftToRightDirection = root().writingMode().isBidiLTR();
        if (lineLayoutResult.hangingContent.shouldContributeToScrollableOverflow)
            rect.expandHorizontally(lineLayoutResult.hangingContent.logicalWidth);
        else if (!isLeftToRightDirection) {
            // This is to balance hanging RTL trailing content. See LineBoxBuilder::build.
            rootInlineBoxWidth -= lineLayoutResult.hangingContent.logicalWidth;
        }
        auto rootInlineBoxHorizontalOverflow = rootInlineBoxWidth - rect.width();
        // A block box contributes its own through layoutOverflowRectForPropagation(), which uses the margin the box ended up with.
        if (rootInlineBoxHorizontalOverflow > 0 && !lineLayoutResult.isBlockContent())
            isLeftToRightDirection ? rect.shiftRightBy(rootInlineBoxHorizontalOverflow) : rect.shiftLeftBy(-rootInlineBoxHorizontalOverflow);
        return rect;
    }();
    for (auto& inlineLevelBox : lineBox.nonRootInlineLevelBoxes()) {
        if (!inlineLevelBox.isAtomicInlineBox() && !inlineLevelBox.isInlineBox() && !inlineLevelBox.isLineBreakBox())
            continue;

        CheckedRef layoutBox = inlineLevelBox.layoutBox();
        auto borderBox = InlineRect { };
        auto contentAreaOrBorderBox = InlineRect { };

        if (inlineLevelBox.isAtomicInlineBox()) {
            borderBox = lineBox.logicalBorderBoxForAtomicInlineBox(layoutBox, formattingContext().geometryForBox(layoutBox));
            borderBox.moveBy(lineBoxRect.topLeft());
        } else if (inlineLevelBox.isInlineBox()) {
            auto& boxGeometry = formattingContext().geometryForBox(layoutBox);
            // In standards mode, inline boxes always start with an imaginary strut.
            auto isContentful = formattingContext().layoutState().inStandardsMode() || inlineLevelBox.hasContent() || boxGeometry.horizontalBorderAndPadding();
            if (!isContentful)
                continue;
            borderBox = lineBox.logicalBorderBoxForInlineBox(layoutBox, boxGeometry);
            borderBox.moveBy(lineBoxRect.topLeft());
            contentAreaOrBorderBox = lineBox.logicalContentBoxForInlineBox(layoutBox);
            contentAreaOrBorderBox.moveBy(lineBoxRect.topLeft());
            // Collect scrollable overflow from inline boxes. All other inline level boxes (e.g atomic inline level boxes) stretch the line.
            if (lineLayoutResult.hasContentfulInFlowContent()) {
                // Empty lines (e.g. anonymous pre/post blocks) don't expect scrollbar overflow.
                contentOverflowRect.expandVerticallyToContain(borderBox);
            }
        } else if (inlineLevelBox.isLineBreakBox()) {
            borderBox = lineBox.logicalBorderBoxForInlineBox(layoutBox, formattingContext().geometryForBox(layoutBox));
            borderBox.moveBy(lineBoxRect.topLeft());
        } else
            ASSERT_NOT_REACHED();

        if (!inlineLevelBox.isInlineBox())
            contentAreaOrBorderBox = borderBox;

        auto textEmphasisAbove = inlineLevelBox.textEmphasisAbove().value_or(0.f);
        auto textEmphasisBelow = inlineLevelBox.textEmphasisBelow().value_or(0.f);
        auto adjustedBorderBoxTop = borderBox.top() - textEmphasisAbove;
        auto adjustedBorderBoxBottom = borderBox.bottom() + textEmphasisBelow;
        enclosingBorderBoxTop = std::min(enclosingBorderBoxTop.value_or(adjustedBorderBoxTop), adjustedBorderBoxTop);
        enclosingBorderBoxBottom = std::max(enclosingBorderBoxBottom.value_or(adjustedBorderBoxBottom), adjustedBorderBoxBottom);

        auto adjustedContentAreaTop = contentAreaOrBorderBox.top() - textEmphasisAbove;
        auto adjustedContentAreaBottom = contentAreaOrBorderBox.bottom() + textEmphasisBelow;
        enclosingContentAreaTop = std::min(enclosingContentAreaTop.value_or(adjustedContentAreaTop), adjustedContentAreaTop);
        enclosingContentAreaBottom = std::max(enclosingContentAreaBottom.value_or(adjustedContentAreaBottom), adjustedContentAreaBottom);
    }
    return {
        { enclosingBorderBoxTop.value_or(lineBoxRect.top()), enclosingBorderBoxBottom.value_or(lineBoxRect.bottom()) },
        { enclosingContentAreaTop.value_or(lineBoxRect.top()), enclosingContentAreaBottom.value_or(lineBoxRect.bottom()) },
        contentOverflowRect
    };
}

InlineDisplay::Line InlineDisplayLineBuilder::build(const LineLayoutResult& lineLayoutResult, const LineBox& lineBox, bool lineIsFullyTruncatedInBlockDirection) const
{
    auto& constraints = this->constraints();
    auto isLeftToRightDirection = lineLayoutResult.directionality.inlineBaseDirection == TextDirection::LTR;

    InlineRect lineBoxLogicalRect = lineBox.logicalRect();
    auto lineBoxLineLeftEdge = isLeftToRightDirection
        ? lineBoxLogicalRect.left()
        : InlineLayoutUnit { constraints.contentBoxLineLeftEdge() + constraints.horizontal().logicalRight()  } - lineBoxLogicalRect.right();
    lineBoxLogicalRect.setLeft(lineBoxLineLeftEdge);
    auto enclosingLineGeometry = collectEnclosingLineGeometry(lineLayoutResult, lineBox, lineBoxLogicalRect);

    auto& rootInlineBox = lineBox.rootInlineBox();
    auto rootInlineBoxRect = lineBox.logicalRectForRootInlineBox();
    auto contentLineLeftEdge = isLeftToRightDirection
        ? rootInlineBoxRect.left()
        : lineBoxLogicalRect.width() - lineLayoutResult.contentGeometry.logicalRightIncludingNegativeMargin; // Note that with hanging content lineLayoutResult.contentGeometry.logicalRight is not the same as rootLineBoxRect.right().

    auto hasContentfulContent = [&] {
        if (lineLayoutResult.hasContentfulInFlowContent())
            return true;
        return lineLayoutResult.isFirstLast.isFirstFormattedLine == IsFirstFormattedLine::Yes && !formattingContext().layoutState().outsideMarkerLayoutBounds().isEmpty();
    };
    auto hasInflowContent = [&] {
        if (hasContentfulContent())
            return true;
        for (auto& run : lineLayoutResult.runs) {
            if (!run.isOutOfFlow())
                return true;
        }
        return false;
    };
    auto writingMode = root().writingMode();
    return InlineDisplay::Line { hasInflowContent()
        , hasContentfulContent()
        , lineLayoutResult.isBlockContent()
        , lineBoxLogicalRect
        , mapLineRectLogicalToPhysical(lineBoxLogicalRect, constraints.formattingRootBorderBoxSize(), writingMode)
        , mapLineRectLogicalToPhysical(enclosingLineGeometry.contentOverflowRect, constraints.formattingRootBorderBoxSize(), writingMode)
        , enclosingLineGeometry.enclosingBorderBoxTopAndBottom
        , enclosingLineGeometry.enclosingContentAreaTopAndBottom
        , lineBox.alignmentBaseline()
        , lineBox.baselineType()
        , rootInlineBoxRect.left()
        , contentLineLeftEdge
        , rootInlineBox.logicalWidth()
        , isLeftToRightDirection
        , rootInlineBox.layoutBox().writingMode().isHorizontal()
        , lineIsFullyTruncatedInBlockDirection
    };
}

struct VisibleText {
    size_t start { 0 };
    size_t length { 0 }; // 0 when the text is fully truncated.
    float width { 0 }; // The visible part is measured on its own.
};

// Truncates text (of the given length and width) so that it fits the available width, hiding what overflows at the end edge of the line.
// That is the logical end of text in the direction of the line, and the logical start of text in the other direction (the visible part is
// the logically leading or trailing part of the text, respectively).
// breakWord(availableWidth) returns the logically leading part of the text that fits availableWidth (see TextUtil::breakWord),
// width(from, to) measures a part of the text, characterLength(position) is the length of the user perceived character at position
// and lastCharacterLength() is the length of the last user perceived character.
template<typename BreakWord, typename Width, typename CharacterLength, typename LastCharacterLength>
static VisibleText truncateText(size_t length, float contentWidth, float availableWidth, bool canFullyTruncate, bool hasLineDirection, NOESCAPE const BreakWord& breakWord, NOESCAPE const Width& width, NOESCAPE const CharacterLength& characterLength, NOESCAPE const LastCharacterLength& lastCharacterLength)
{
    if (!availableWidth && canFullyTruncate)
        return { };

    if (!hasLineDirection) {
        // While truncation normally starts at the end of the content and progress backwards, with mismatching direction
        // we take a different approach and truncate content the other way around (i.e. ellipsis follows inline direction truncating the beginning of the content).
        // <div dir=rtl>some long content</div>
        // [...ng content]
        auto trailingPart = [&](size_t visibleLength) -> VisibleText {
            return { length - visibleLength, visibleLength, width(length - visibleLength, length) };
        };
        if (!availableWidth)
            return trailingPart(lastCharacterLength());
        auto availableWidthForTruncatedContent = contentWidth - availableWidth;
        auto truncatedSide = breakWord(availableWidthForTruncatedContent);

        ASSERT(truncatedSide.length < length);
        auto visibleLength = length - truncatedSide.length;
        // TextUtil::breakWord never returns overflowing content (left side) which means the right side is normally wider (by one character) than what we need.
        auto visibleContentOverflows = truncatedSide.logicalWidth < availableWidthForTruncatedContent;
        if (!visibleContentOverflows)
            return trailingPart(visibleLength);

        auto firstVisibleCharacterLength = characterLength(length - visibleLength);
        auto wouldFullyTruncate = firstVisibleCharacterLength >= visibleLength;
        if (wouldFullyTruncate && canFullyTruncate)
            return { };

        // Drop the first visible character unless it is the only one.
        if (!wouldFullyTruncate)
            visibleLength -= firstVisibleCharacterLength;
        return trailingPart(visibleLength);
    }

    auto visibleSide = breakWord(availableWidth);
    if (visibleSide.length)
        return { 0, visibleSide.length, visibleSide.logicalWidth };
    if (canFullyTruncate)
        return { };
    auto firstLength = characterLength(0);
    return { 0, firstLength, width(0, firstLength) };
}

static float truncate(InlineDisplay::Box& displayBox, float contentWidth, float availableWidthForContent, bool canFullyTruncate, bool isLeftToRightInlineDirection)
{
    if (displayBox.isText()) {
        CheckedRef inlineTextBox = downcast<InlineTextBox>(displayBox.layoutBox());
        auto& textContent = displayBox.text();
        auto& fontCascade = displayBox.style().fontCascade();
        auto start = textContent.start();
        auto length = textContent.length();
        auto isLeftToRightContent = !(displayBox.bidiLevel() % 2);
        auto visibleText = truncateText(length, contentWidth, availableWidthForContent, canFullyTruncate, isLeftToRightContent == isLeftToRightInlineDirection,
            [&](float availableWidth) {
                return TextUtil::breakWord(inlineTextBox, start, length, contentWidth, availableWidth, { }, fontCascade);
            },
            [&](size_t from, size_t to) {
                return TextUtil::width(inlineTextBox, fontCascade, start + from, start + to, { }, TextUtil::UseTrailingWhitespaceMeasuringOptimization::No);
            },
            [&](size_t position) {
                return std::min(length - position, TextUtil::firstUserPerceivedCharacterLength(inlineTextBox, start + position, length - position));
            },
            [&] {
                return TextUtil::lastUserPerceivedCharacterLength(StringView { inlineTextBox->content() }.substring(start, length));
            });
        if (!visibleText.length) {
            displayBox.setIsFullyTruncated();
            return { };
        }
        textContent.setPartiallyVisibleContent(visibleText.start, visibleText.length, visibleText.width);
        // The visible part is measured without expansion.
        displayBox.setExpansion({ });
        return visibleText.width;
    }

    if (canFullyTruncate) {
        // Atomic inline level boxes are never partially truncated.
        displayBox.setIsFullyTruncated();
        return { };
    }
    return contentWidth;
}

static float truncateOverflowingDisplayBoxes(std::span<InlineDisplay::Box> boxes, size_t startIndex, size_t endIndex, float lineBoxPhysicalLeft, float lineBoxPhysicalRight, float ellipsisWidth, bool isLeftToRightInlineDirection, const Style::ComputedStyle& rootStyle, LineEndingTruncationPolicy lineEndingTruncationPolicy)
{
    ASSERT(endIndex && startIndex <= endIndex);
    // We gotta truncate some runs.
    auto isHorizontal = rootStyle.writingMode().isHorizontal();
    // Display boxes are in visual order, from line-left to line-right, which is from bottom to top in sideways-lr. Truncation uses line-relative
    // positions in the same order, measured from the bottom of the line box in sideways-lr, and turns the ellipsis position back to physical.
    auto isLineLeftAtBottom = !isHorizontal && !rootStyle.writingMode().isLogicalLeftLineLeft();
    auto toLineRelative = [&](float physicalPosition) {
        return isLineLeftAtBottom ? lineBoxPhysicalLeft + lineBoxPhysicalRight - physicalPosition : physicalPosition;
    };
    auto toPhysical = [&](float lineRelativePosition) {
        return isLineLeftAtBottom ? lineBoxPhysicalLeft + lineBoxPhysicalRight - lineRelativePosition : lineRelativePosition;
    };
    auto lineLeft = [&](auto& displayBox) {
        if (isHorizontal)
            return displayBox.left();
        return toLineRelative(isLineLeftAtBottom ? displayBox.bottom() : displayBox.top());
    };
    auto lineRight = [&](auto& displayBox) {
        if (isHorizontal)
            return displayBox.right();
        return toLineRelative(isLineLeftAtBottom ? displayBox.top() : displayBox.bottom());
    };
    auto width = [&] (auto& displayBox) {
        return isHorizontal ? displayBox.width() : displayBox.height();
    };
    auto physicalEllipsisStart = [&](float lineRelativeEllipsisStart) {
        return toPhysical(isLineLeftAtBottom ? lineRelativeEllipsisStart + ellipsisWidth : lineRelativeEllipsisStart);
    };
    // The logically first character or atomic inline-level element on a line must be clipped rather than ellipsed.
    auto isFirstContentRun = true;
    if (isLeftToRightInlineDirection) {
        auto lineRightForContentEnd = std::max(0.f, lineBoxPhysicalRight - ellipsisWidth);
#if USE_FLOAT_AS_INLINE_LAYOUT_UNIT
        if (lineRightForContentEnd)
            lineRightForContentEnd += LayoutUnit::epsilon();
#endif
        auto truncateRight = std::optional<float> { };
        for (auto index = startIndex; index <= endIndex; ++index) {
            auto& displayBox = boxes[index];
            if (displayBox.isInlineBox())
                continue;
            if (lineRight(displayBox) > lineRightForContentEnd) {
                auto visibleWidth = truncate(displayBox, width(displayBox), std::max(0.f, lineRightForContentEnd - lineLeft(displayBox)), !isFirstContentRun, isLeftToRightInlineDirection);
                auto truncatePosition = lineLeft(displayBox) + visibleWidth;
                truncateRight = truncateRight.value_or(truncatePosition);
            }
            isFirstContentRun = false;
        }
        ASSERT_UNUSED(lineEndingTruncationPolicy, lineEndingTruncationPolicy != LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection || truncateRight.has_value() || lineRight(boxes.back()) == lineRightForContentEnd || boxes.back().isInlineBox());
        return physicalEllipsisStart(truncateRight.value_or(lineRight(boxes.back())));
    }

    auto truncateLeft = std::optional<float> { };
    auto lineLeftForContentEnd = std::max(0.f, lineBoxPhysicalLeft + ellipsisWidth);
#if USE_FLOAT_AS_INLINE_LAYOUT_UNIT
    if (lineLeftForContentEnd)
        lineLeftForContentEnd -= LayoutUnit::epsilon();
#endif
    for (size_t index = endIndex + 1; index-- > startIndex;) {
        auto& displayBox = boxes[index];
        if (displayBox.isInlineBox())
            continue;
        if (lineLeft(displayBox) < lineLeftForContentEnd) {
            auto visibleWidth = truncate(displayBox, width(displayBox), std::max(0.f, lineRight(displayBox) - lineLeftForContentEnd), !isFirstContentRun, isLeftToRightInlineDirection);
            auto truncatePosition = lineRight(displayBox) - visibleWidth;
            truncateLeft = truncateLeft.value_or(truncatePosition);
        }
        isFirstContentRun = false;
    }

    ASSERT_UNUSED(lineEndingTruncationPolicy, lineEndingTruncationPolicy != LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection || truncateLeft.has_value() || lineLeft(boxes.front()) == lineLeftForContentEnd || boxes.front().isInlineBox());
    return physicalEllipsisStart(truncateLeft.value_or(lineLeft(boxes.front())) - ellipsisWidth);
}

static std::optional<FloatRect> trailingEllipsisPhysicalRectAfterTruncation(LineEndingTruncationPolicy lineEndingTruncationPolicy, const String& ellipsisText, const InlineDisplay::Line& displayLine, std::span<InlineDisplay::Box> displayBoxes)
{
    ASSERT(lineEndingTruncationPolicy != LineEndingTruncationPolicy::NoTruncation);
    if (displayBoxes.empty())
        return { };

    auto needsEllipsis = [&] {
        if (lineEndingTruncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection)
            return displayLine.contentLogicalWidth() && displayLine.contentLogicalWidth() > displayLine.lineBoxLogicalRect().width();
        ASSERT(lineEndingTruncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection);
        // We consider even the last line as overflow in block direction due to the propagated nature of line-clamp where clamping is shared
        // across sibling IFCs. If this IFC has the last formatted line (in which case the last line needs no ellipsis) the parent BFC reissues a layout with no clamping.
        return true;
    };
    if (!needsEllipsis())
        return { };

    ASSERT(displayBoxes.front().isRootInlineBox());
    auto& rootInlineBox = displayBoxes.front();
    // The ellipsis is not part of ::first-line, and it is painted with the root style too (see EllipsisBoxPainter).
    CheckedRef rootStyle = rootInlineBox.layoutBox().style();
    auto ellipsisWidth = std::max(0.f, rootStyle->fontCascade().width(ellipsisText));

    auto contentNeedsTruncation = [&] {
        switch (lineEndingTruncationPolicy) {
        case LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection:
            ASSERT(displayLine.contentLogicalWidth() > displayLine.lineBoxLogicalRect().width());
            return true;
        case LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection:
            return displayLine.contentLogicalLeft() + displayLine.contentLogicalWidth() + ellipsisWidth > displayLine.lineBoxLogicalRect().maxX();
        default:
            ASSERT_NOT_REACHED();
            return false;
        }
    };

    auto ellipsisStart = 0.f;
    if (!contentNeedsTruncation()) {
        // The content does not overflow the line box. The ellipsis is supposed to be either visually trailing or leading depending on the inline direction.
        if (displayBoxes.size() > 1)
            ellipsisStart = displayLine.isLeftToRightInlineDirection() ? displayBoxes.back().right() : displayBoxes[1].left() - ellipsisWidth;
        else {
            // All we have is the root inline box.
            ellipsisStart = rootInlineBox.left();
        }
    } else {
        auto lineBoxPhysicalLeft = rootStyle->writingMode().isHorizontal() ? displayLine.left() : displayLine.top();
        auto lineBoxPhysicalRight = std::max(rootStyle->writingMode().isHorizontal() ? displayLine.right() : displayLine.bottom(), lineBoxPhysicalLeft);
        ellipsisStart = truncateOverflowingDisplayBoxes(displayBoxes, 0, displayBoxes.size() - 1, lineBoxPhysicalLeft, lineBoxPhysicalRight, ellipsisWidth, displayLine.isLeftToRightInlineDirection(), rootStyle, lineEndingTruncationPolicy);
    }

    if (rootStyle->writingMode().isHorizontal())
        return FloatRect { ellipsisStart, rootInlineBox.top(), ellipsisWidth, rootInlineBox.height() };
    return FloatRect { rootInlineBox.left(), ellipsisStart, rootInlineBox.width(), ellipsisWidth };
}

NODELETE static inline bool isEligibleForLinkBoxLineClamp(auto& displayBoxes)
{
    if (displayBoxes.size() < 3) {
        // We need at least 3 display boxes to generate content with link ([root inline box][inline box][content])
        return false;
    }
    auto writingMode = displayBoxes[0].layoutBox().writingMode();
    if (writingMode.isBidiRTL() || writingMode.isVertical())
        return false;
    auto& linkCandidateBox = displayBoxes[displayBoxes.size() - 2];
    if (!linkCandidateBox.isNonRootInlineBox() || !linkCandidateBox.isFirstForLayoutBox()) {
        // Link spanning multiple lines looks odd with line-clamp.
        return false;
    }
    return linkCandidateBox.layoutBox().style().isLink();
}

static constexpr int legacyMatchingLinkBoxOffset = 3;
static inline void makeRoomForLinkBoxOnClampedLineIfNeeded(auto& content, auto clampedLineIndex, auto& displayBoxes, auto insertionPosition, auto linkContentWidth)
{
    ASSERT(insertionPosition);
    auto& clampedLine = content.lines[clampedLineIndex];
    auto ellipsisBoxRect = content.lineEllipsis(clampedLineIndex)->blockStartRelativePhysicalRect;
    if (ellipsisBoxRect.maxX() + linkContentWidth <= clampedLine.right())
        return;
    CheckedRef rootStyle = displayBoxes[0].layoutBox().style();
    auto startIndex = [&]() -> size_t {
        ASSERT(insertionPosition);
        for (size_t index = insertionPosition - 1; index--;) {
            if (displayBoxes[index].isRootInlineBox())
                return index + 1;
            return index;
        }
        ASSERT_NOT_REACHED();
        return 0;
    };
    auto endIndex = insertionPosition - 1;
    auto ellispsisPosition = clampedLine.right() - linkContentWidth - legacyMatchingLinkBoxOffset;
    auto ellipsisStart = truncateOverflowingDisplayBoxes(displayBoxes, startIndex(), endIndex, clampedLine.left(), ellispsisPosition, ellipsisBoxRect.width(), clampedLine.isLeftToRightInlineDirection(), rootStyle, LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection);
    ellipsisBoxRect.setX(ellipsisStart);

    content.setLineEllipsis(clampedLineIndex, { InlineDisplay::Line::Ellipsis::Type::Block,
        ellipsisBoxRect,
        TextUtil::ellipsisText()
    });
    clampedLine.setHasEllipsis();
}

NODELETE static inline void moveDisplayBoxToClampedLine(auto& content, auto clampedLineIndex, auto& displayBox, auto horizontalOffset)
{
    auto& clampedLine = content.lines[clampedLineIndex];
    displayBox.setLeft(content.lineEllipsis(clampedLineIndex)->blockStartRelativePhysicalRect.maxX() + horizontalOffset + legacyMatchingLinkBoxOffset);
    // Assume baseline alignment here.
    displayBox.moveVertically((clampedLine.top() + clampedLine.baseline()) - (content.lines.last().top() + content.lines.last().baseline()));

    auto& originalLine = content.lines[displayBox.lineIndex()];
    originalLine.setBoxCount(originalLine.boxCount() - 1);
    displayBox.moveToLine(clampedLineIndex);
    clampedLine.setBoxCount(clampedLine.boxCount() + 1);
}

void InlineDisplayLineBuilder::addLegacyLineClampTrailingLinkBoxIfApplicable(const InlineFormattingContext& inlineFormattingContext, const InlineLayoutState& inlineLayoutState, InlineDisplay::Content& displayContent)
{
    // This is link-box type of line clamping (-webkit-line-clamp) where we check if the inline content ends in a link
    // and move such link content next to the clamped line's trailing ellispsis. It is meant to produce the following rendering
    //
    // first line
    // second line is clamped... more info
    //
    // where "more info" is a link and it comes from the end of the inline content (normally invisible due to block direction clamping)
    // This is to match legacy line clamping behavior (and not a block-ellispsis: <string> implementation) which was introduced
    // at https://commits.webkit.org/6086@main to support special article rendering with clamped lines.
    // It supports horizontal, left-to-right content only where the link inline box has (non-split) text content and when
    // the link content ('more info') fits the clamped line.
    auto clampedLineIndex = inlineLayoutState.legacyClampedLineIndex();
    if (!clampedLineIndex)
        return;
    auto& displayLines = displayContent.lines;
    if (displayLines.isEmpty() || *clampedLineIndex >= displayLines.size() || !displayLines[*clampedLineIndex].hasEllipsis()) {
        ASSERT_NOT_REACHED();
        return;
    }
    if (*clampedLineIndex == displayLines.size() - 1) {
        // No need to link-box line clamp the last line.
        return;
    }

    if (!isEligibleForLinkBoxLineClamp(displayContent.boxes))
        return;

    auto& displayBoxes = displayContent.boxes;
    auto insertionPosition = [&]() -> std::optional<size_t> {
        for (size_t boxIndex = 0; boxIndex < displayBoxes.size(); ++boxIndex) {
            if (displayBoxes[boxIndex].lineIndex() > *clampedLineIndex)
                return boxIndex;
        }
        return { };
    }();

    if (!insertionPosition || !*insertionPosition || *insertionPosition >= displayBoxes.size() - 1) {
        // Unexpected cases where the insertion point is at the leading/trailing box. They both indicate incorrect line-clamp
        // position and would produce incorrect rendering.
        ASSERT_NOT_REACHED_WITH_SECURITY_IMPLICATION();
        return;
    }
    auto& clampedLine = displayLines[*clampedLineIndex];
    auto linkContentWidth = displayBoxes[displayBoxes.size() - 2].blockStartRelativePhysicalRect().width();
    if (linkContentWidth >= clampedLine.lineBoxWidth()) {
        // Not enough space for "more info" content.
        return;
    }
    auto linkContentDisplayBox = displayBoxes.takeLast();
    auto linkInlineBoxDisplayBox = displayBoxes.takeLast();

    auto handleTrailingLineBreakIfApplicable = [&] {
        // "more info" gets inserted after the trailing run on the clamped line unless the trailing content is forced line break.
        auto& trailingDisplayBox = displayBoxes[*insertionPosition - 1];
        if (!trailingDisplayBox.isLineBreak())
            return;
        // Move trailing line break after the link box.
        trailingDisplayBox.moveHorizontally(linkContentWidth);
        --*insertionPosition;
    };
    handleTrailingLineBreakIfApplicable();

    makeRoomForLinkBoxOnClampedLineIfNeeded(displayContent, *clampedLineIndex, displayBoxes, *insertionPosition, linkContentWidth);

    // link box content
    moveDisplayBoxToClampedLine(displayContent, *clampedLineIndex, linkContentDisplayBox, inlineFormattingContext.geometryForBox(protect(linkInlineBoxDisplayBox.layoutBox())).marginBorderAndPaddingStart());
    displayBoxes.insert(*insertionPosition, linkContentDisplayBox);
    // Link inline box
    moveDisplayBoxToClampedLine(displayContent, *clampedLineIndex, linkInlineBoxDisplayBox, LayoutUnit { });
    displayBoxes.insert(*insertionPosition, linkInlineBoxDisplayBox);

    clampedLine.setHasContentAfterEllipsisBox();
}

NODELETE static InlineDisplay::Line::Ellipsis trailingBlockEllipsis(const BlockOverflowEllipsis& blockEllipsis, const InlineDisplay::Line& displayLine, const InlineDisplay::Box& rootInlineBox)
{
    ASSERT(rootInlineBox.isRootInlineBox());
    // Being an isolate at the paragraph embedding level that follows the content, it always ends up at the visual end of the line in the paragraph direction.
    auto ellipsisWidth = blockEllipsis.logicalWidth + blockEllipsis.hangingWidth;
    auto lineBoxPhysicalLeft = displayLine.isHorizontal() ? displayLine.left() : displayLine.top();
    auto ellipsisStart = displayLine.isLeftToRightInlineDirection() ? lineBoxPhysicalLeft + displayLine.contentLogicalLeft() + displayLine.contentLogicalWidth() : lineBoxPhysicalLeft + displayLine.contentLogicalLeftIgnoringInlineDirection() - ellipsisWidth;
    auto physicalRect = displayLine.isHorizontal() ? FloatRect { ellipsisStart, rootInlineBox.top(), ellipsisWidth, rootInlineBox.height() } : FloatRect { rootInlineBox.left(), ellipsisStart, rootInlineBox.width(), ellipsisWidth };
    return { InlineDisplay::Line::Ellipsis::Type::Block, physicalRect, blockEllipsis.text };
}

static AtomString textOverflowEllipsisText(const Style::ComputedStyle& style)
{
    return WTF::switchOn(style.textOverflow(),
        [&](const CSS::Keyword::Clip&) -> AtomString {
            return nullAtom();
        },
        [&](const CSS::Keyword::Ellipsis&) -> AtomString {
            return TextUtil::ellipsisText();
        },
        [&](const Style::String& string) -> AtomString {
            // https://drafts.csswg.org/css-overflow-4/#overflow-string
            return TextUtil::ellipsisStringWithCollapsedForcedLineBreaks(string.value);
        }
    );
}

// Returns the part of the text run that is visible when it is truncated like content (see truncateText).
static StringView visiblePartOfTextRun(StringView text, float textWidth, bool hasLineDirection, float availableWidth, bool canFullyTruncate, const FontCascade& fontCascade)
{
    auto visibleText = truncateText(text.length(), textWidth, availableWidth, canFullyTruncate, hasLineDirection,
        [&](float availableWidth) {
            return TextUtil::breakWord(text, textWidth, availableWidth, fontCascade);
        },
        [&](size_t from, size_t to) {
            return fontCascade.width(TextRun { text.substring(from, to - from) });
        },
        [&](size_t position) {
            return TextUtil::firstUserPerceivedCharacterLength(text.substring(position));
        },
        [&] {
            return TextUtil::lastUserPerceivedCharacterLength(text);
        });
    return text.substring(visibleText.start, visibleText.length);
}

static void truncateBlockEllipsisForTextOverflow(InlineDisplay::Line::Ellipsis& blockEllipsis, float hangingWidth, bool isFirstContentOnLine, const InlineDisplay::Line& displayLine, const Style::ComputedStyle& styleForTruncation, const FontCascade& fontCascade)
{
    // "If a line has a block overflow ellipsis, then any handling relating to it, including displacing content from the end of the line, occurs first.
    // If the line still overflows after that (e.g. because the block overflow ellipsis is too long), then it is ellipsed according to the text-overflow property."
    // https://drafts.csswg.org/css-overflow-4/#text-overflow

    // 1. Check that text-overflow applies: the box clips its overflow, and text-overflow is not clip.
    if (styleForTruncation.overflowX() == Overflow::Visible)
        return;
    auto isHorizontal = displayLine.isHorizontal();
    auto textOverflowText = textOverflowEllipsisText(styleForTruncation);
    if (textOverflowText.isEmpty())
        return;

    // 2. Check whether the block ellipsis overflows the line box at its end edge (the right edge in left-to-right, the left edge in right-to-left).
    // Hanging punctuation at the end of the block ellipsis is meant to hang outside of the line box, so it does not count as overflow.
    auto lineBoxPhysicalLeft = isHorizontal ? displayLine.left() : displayLine.top();
    auto lineBoxPhysicalRight = isHorizontal ? displayLine.right() : displayLine.bottom();
    auto ellipsisPhysicalLeft = isHorizontal ? blockEllipsis.blockStartRelativePhysicalRect.x() : blockEllipsis.blockStartRelativePhysicalRect.y();
    auto ellipsisPhysicalRight = isHorizontal ? blockEllipsis.blockStartRelativePhysicalRect.maxX() : blockEllipsis.blockStartRelativePhysicalRect.maxY();
    auto isLeftToRight = displayLine.isLeftToRightInlineDirection();
#if USE_FLOAT_AS_INLINE_LAYOUT_UNIT
    // The line box width is a floored LayoutUnit while the ellipsis is measured in floats, so allow for epsilon-scale differences
    // (see truncateOverflowingDisplayBoxes).
    if (isLeftToRight)
        lineBoxPhysicalRight += LayoutUnit::epsilon();
    else
        lineBoxPhysicalLeft -= LayoutUnit::epsilon();
#endif
    if (isLeftToRight ? ellipsisPhysicalRight - hangingWidth <= lineBoxPhysicalRight : ellipsisPhysicalLeft + hangingWidth >= lineBoxPhysicalLeft)
        return;

    // 3. Replace the block ellipsis with what is left of it after hiding what overflows the end edge, followed by the text-overflow ellipsis.
    // The block ellipsis is painted as bidi runs in visual order (see GlyphPainter::drawBidiText()), so hiding content at the end edge may take
    // the logical end of some runs and the logical start of others. What is left of each run is appended in visual order from the start edge, and
    // what is left of runs in the other direction is isolated, so that the line's direction lays them out in that order again.
    auto availableWidth = (isLeftToRight ? lineBoxPhysicalRight - ellipsisPhysicalLeft : ellipsisPhysicalRight - lineBoxPhysicalLeft) - fontCascade.width(textOverflowText);
    auto lineDirection = isLeftToRight ? TextDirection::LTR : TextDirection::RTL;
    auto subruns = TextRun { StringView { blockEllipsis.text }, { .direction = lineDirection } }.visuallyOrderedSubruns();
    if (!isLeftToRight)
        subruns.reverse();
    StringBuilder textBuilder;
    for (auto& subrun : subruns) {
        auto hasLineDirection = subrun.direction() == lineDirection;
        auto subrunWidth = fontCascade.width(subrun);
        // "The first character or atomic inline-level element on a line must be clipped rather than ellipsed."
        auto canFullyTruncate = !isFirstContentOnLine || !textBuilder.isEmpty();
        auto visibleText = subrunWidth <= availableWidth ? subrun.text() : visiblePartOfTextRun(subrun.text(), subrunWidth, hasLineDirection, std::max(0.f, availableWidth), canFullyTruncate, fontCascade);
        if (hasLineDirection)
            textBuilder.append(visibleText);
        else if (!visibleText.isEmpty())
            textBuilder.append(isLeftToRight ? rightToLeftIsolate : leftToRightIsolate, visibleText, popDirectionalIsolate);
        if (subrunWidth > availableWidth)
            break;
        availableWidth -= subrunWidth;
    }
    textBuilder.append(textOverflowText);

    // 4. Keep the start edge of the block ellipsis in place.
    auto text = textBuilder.toAtomString();
    auto width = std::max(0.f, fontCascade.width(text));
    auto start = isLeftToRight ? ellipsisPhysicalLeft : ellipsisPhysicalRight - width;
    if (isHorizontal)
        blockEllipsis.blockStartRelativePhysicalRect = { start, blockEllipsis.blockStartRelativePhysicalRect.y(), width, blockEllipsis.blockStartRelativePhysicalRect.height() };
    else
        blockEllipsis.blockStartRelativePhysicalRect = { blockEllipsis.blockStartRelativePhysicalRect.x(), start, blockEllipsis.blockStartRelativePhysicalRect.width(), width };
    blockEllipsis.text = WTF::move(text);
}

std::optional<InlineDisplay::Line::Ellipsis> InlineDisplayLineBuilder::placeTrailingEllipsisIfNeeded(LineEndingTruncationPolicy truncationPolicy, const Style::ComputedStyle& styleForTruncation, const std::optional<BlockOverflowEllipsis>& blockEllipsis, InlineDisplay::Line& displayLine, std::span<InlineDisplay::Box> displayBoxes, bool isLegacyLineClamp)
{
    if (!displayBoxes.size())
        return { };
    // Line breaking already made room for the block ellipsis (as much as displacing content can), and text-overflow applies to what still overflows.
    // Otherwise the content is truncated here to make room for the ellipsis.
    if (blockEllipsis) {
        auto ellipsis = trailingBlockEllipsis(*blockEllipsis, displayLine, displayBoxes[0]);
        // "The first character or atomic inline-level element on a line must be clipped rather than ellipsed."
        // https://drafts.csswg.org/css-overflow-4/#text-overflow
        // The block ellipsis is the first content on the line when line breaking displaced all of the line's content to make room for it.
        // Inline boxes are not content here (see truncateOverflowingDisplayBoxes).
        auto isFirstContentOnLine = std::ranges::all_of(displayBoxes, [](auto& displayBox) {
            return displayBox.isInlineBox();
        });
        // The block ellipsis is measured and painted with the root style, not the ::first-line style (see InlineFormattingUtils::blockEllipsisForLine).
        truncateBlockEllipsisForTextOverflow(ellipsis, blockEllipsis->hangingWidth, isFirstContentOnLine, displayLine, styleForTruncation, displayBoxes[0].layoutBox().style().fontCascade());
        return ellipsis;
    }
    if (truncationPolicy == LineEndingTruncationPolicy::NoTruncation)
        return { };
    // Without a block ellipsis from line breaking (e.g. block-ellipsis: none), only legacy line clamp gets an ellipsis in the block direction.
    if (truncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInBlockDirection && !isLegacyLineClamp)
        return { };

    auto ellipsisText = [&] -> AtomString {
        if (truncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection)
            return textOverflowEllipsisText(styleForTruncation);
        // Legacy line clamp always uses ...
        return TextUtil::ellipsisText();
    }();

    if (ellipsisText.isEmpty())
        return { };

    auto ellipsisRect = trailingEllipsisPhysicalRectAfterTruncation(truncationPolicy, ellipsisText, displayLine, displayBoxes);
    if (!ellipsisRect)
        return { };

    auto ellipsisType = truncationPolicy == LineEndingTruncationPolicy::WhenContentOverflowsInInlineDirection ? InlineDisplay::Line::Ellipsis::Type::Inline : InlineDisplay::Line::Ellipsis::Type::Block;
    return InlineDisplay::Line::Ellipsis {
        ellipsisType,
        *ellipsisRect,
        ellipsisText
    };
}

bool InlineDisplayLineBuilder::hasTrailingLineWithBlockContent(const InlineDisplay::Lines& displayLines)
{
    for (auto& line : displayLines | std::views::reverse) {
        if (!line.hasContentfulInFlowBox())
            continue;
        return line.hasBlockLevelBox();
    }
    return false;
}

}
