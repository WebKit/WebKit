/*
* Copyright (C) 2020 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationInlineContentBuilder.h"

#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "InlineDamage.h"
#include "InlineDisplayBoxInlines.h"
#include "InlineFormattingUtils.h"
#include "InlineTextBoxStyle.h"
#include "LayoutBoxGeometry.h"
#include "LayoutIntegrationInlineContent.h"
#include "LayoutState.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderView.h"
#include "SVGTextFragment.h"
#include "StringTruncator.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "UsedStyle.h"
#include <WebCore/StyleShadow.h>

namespace WebCore::LayoutIntegration {

inline static float endPaddingQuirkValue(const RenderBlockFlow& flow)
{
    // FIXME: It's the copy of the lets-adjust-overflow-for-the-caret behavior from legacy line layout.
    auto endPadding = flow.hasNonVisibleOverflow() ? flow.paddingEnd() : 0_lu;
    if (!endPadding)
        endPadding = flow.endPaddingWidthForCaret();
    if (flow.hasNonVisibleOverflow() && !endPadding && flow.element() && protect(flow.element())->isRootEditableElement() && flow.style().writingMode().deprecatedIsLeftToRightDirection())
        endPadding = 1;
    return endPadding;
}

static std::tuple<float, float> glyphOverflowInInlineDirection(size_t firstTextBoxIndex, size_t lastTextBoxIndex, const InlineDisplay::Boxes& boxes, const FloatRect& inkOverflowRect, bool isLeftToRightDirection)
{
    // FIXME: This should be on the text box level and taking all characters into account (maybe consider utilizing the measuring pass if turns out to be a perf hit)
    if (firstTextBoxIndex >= boxes.size() || lastTextBoxIndex >= boxes.size()) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto bounds = [&](auto& textBox, bool isLeading) {
        auto textContent = textBox.text().renderedContent();
        if (!textContent.length()) {
            ASSERT_NOT_REACHED();
            return FloatRect { };
        }
        auto character = isLeading ? textContent[0] : textContent[textContent.length() - 1];
        auto& fontCascade = textBox.style().fontCascade();
        auto glyphData = fontCascade.glyphDataForCharacter(character, !isLeftToRightDirection);
        return protect(glyphData.font ? *glyphData.font : fontCascade.primaryFont())->boundsForGlyph(glyphData.glyph);
    };

    auto leadingOverflow = [&] {
        auto& firstTextBox = boxes[firstTextBoxIndex];
        ASSERT(firstTextBox.isText());
        if (downcast<Layout::InlineTextBox>(firstTextBox.layoutBox()).canUseSimpleFontCodePath())
            return 0.f;
        if (auto boundsX = bounds(firstTextBox, true).x(); boundsX < 0)
            return std::max(0.f, inkOverflowRect.x() - (firstTextBox.left() + boundsX));
        return 0.f;
    };

    auto trailingOverflow = [&] {
        auto& lastTextBox = boxes[lastTextBoxIndex];
        ASSERT(lastTextBox.isText());
        if (downcast<Layout::InlineTextBox>(lastTextBox.layoutBox()).canUseSimpleFontCodePath())
            return 0.f;
        if (auto boundsMaxX = bounds(lastTextBox, false).maxX(); boundsMaxX > lastTextBox.width())
            return std::max(0.f, (lastTextBox.left() + boundsMaxX) - inkOverflowRect.maxX());
        return 0.f;
    };
    return { leadingOverflow(), trailingOverflow() };
}

InlineContentBuilder::InlineContentBuilder(const RenderBlockFlow& blockFlow)
    : m_blockFlow(blockFlow)
{
}

FloatRect InlineContentBuilder::build(std::unique_ptr<Layout::InlineLayoutResult>&& layoutResult, InlineContent& inlineContent, const Layout::InlineDamage* lineDamage) const
{
    inlineContent.releaseCaches();
    auto damageRect = FloatRect { };

    // The lines of a fragmentainer follow those of the fragmentainers before, where the content they end with continues: the last box of
    // each layout box is found again over all the lines.
    if (layoutResult && layoutResult->range == Layout::InlineLayoutResult::Range::FromBreak) {
        for (auto& box : inlineContent.displayContent().boxes)
            box.clearIsLastForLayoutBox();
        auto firstNewLineIndex = inlineContent.displayContent().lines.size();
        inlineContent.displayContent().append(WTF::move(layoutResult->displayContent));
        updateOverflow(inlineContent, firstNewLineIndex);
        for (size_t lineIndex = firstNewLineIndex; lineIndex < inlineContent.displayContent().lines.size(); ++lineIndex)
            damageRect.unite(inlineContent.displayContent().lines[lineIndex].inkOverflow());
    } else if (!layoutResult || layoutResult->range == Layout::InlineLayoutResult::Range::Full) {
        for (auto& line : inlineContent.displayContent().lines)
            damageRect.unite(line.inkOverflow());

        if (layoutResult)
            inlineContent.displayContent().set(WTF::move(layoutResult->displayContent));
        else
            inlineContent.displayContent().clear();

        updateOverflow(inlineContent, 0);

        for (auto& line : inlineContent.displayContent().lines)
            damageRect.unite(line.inkOverflow());
    } else
        damageRect = handlePartialDisplayContentUpdate(WTF::move(*layoutResult), inlineContent, lineDamage);

    computeIsFirstIsLastBoxAndBidiReorderingForInlineContent(inlineContent.displayContent().boxes);
    return damageRect;
}

static inline FloatBoxExtent strokeAndTextShadowInkOverflowOutsets(const Style::ComputedStyle& style, const IntSize& initialContainingBlockSize)
{
    auto strokeWidth = ceilf(style.usedStrokeWidth(initialContainingBlockSize));
    auto textShadow = Style::shadowOutsetExtent(style.textShadow(), style.usedZoomForLength());
    return { strokeWidth - textShadow.top(), strokeWidth + textShadow.right(), strokeWidth + textShadow.bottom(), strokeWidth - textShadow.left() };
}

NODELETE static float logicalBottomForTextDecorationContent(std::span<const InlineDisplay::Box> boxes, bool isHorizontalWritingMode)
{
    auto logicalBottom = std::optional<float> { };
    for (auto& displayBox : boxes) {
        if (displayBox.isRootInlineBox())
            continue;
        CheckedRef style = displayBox.style();
        if (!style->textDecorationLineInEffect().hasUnderline())
            continue;
        if (displayBox.isText() || style->textDecorationSkipInk() == TextDecorationSkipInk::None) {
            auto contentLogicalBottom = isHorizontalWritingMode ? displayBox.bottom() : displayBox.right();
            logicalBottom = logicalBottom ? std::max(*logicalBottom, contentLogicalBottom) : contentLogicalBottom;
        }
    }
    // This function is not called unless there's at least one run on the line with Style::TextDecorationLine::Flag::Underline.
    ASSERT(logicalBottom);
    return logicalBottom.value_or(0.f);
}

static FloatBoxExtent inkOverflowOutsetsForTextDecorations(const InlineDisplay::Box& displayBox, const Layout::ElementBox& root, std::span<const InlineDisplay::Box> boxesOnLine, WritingMode writingMode, std::optional<float>& logicalBottomForTextDecoration)
{
    ASSERT(displayBox.isText());

    auto isHorizontalWritingMode = writingMode.isHorizontal();
    auto overflowForDecoratingBox = [&](auto& decoratingBoxStyle) {
        if (!decoratingBoxStyle.textDecorationLineInEffect().hasUnderline())
            return inkOverflowForDecorations(decoratingBoxStyle);

        if (!logicalBottomForTextDecoration)
            logicalBottomForTextDecoration = logicalBottomForTextDecorationContent(boxesOnLine, isHorizontalWritingMode);
        auto textRunLogicalOffsetFromLineBottom = *logicalBottomForTextDecoration - (isHorizontalWritingMode ? displayBox.bottom() : displayBox.right());
        auto textRunLogicalHeight = isHorizontalWritingMode ? displayBox.height() : displayBox.width();
        return inkOverflowForDecorations(decoratingBoxStyle, { textRunLogicalHeight, textRunLogicalOffsetFromLineBottom });
    };

    // Note that decoration properties are not inherited but propagated, and several ancestors may each decorate
    // this text box, which then has to accommodate whichever of them overflows it the most on each side.
    auto decorationOverflow = InkOverflowForDecorations { };
    for (CheckedPtr box = &displayBox.layoutBox().parent(); box; box = &box->parent()) {
        CheckedRef style = displayBox.isFirstFormattedLine() ? box->firstLineStyle() : box->style();
        if (style->textDecorationLine()) {
            auto overflow = overflowForDecoratingBox(style.get());
            decorationOverflow.top() = std::max(decorationOverflow.top(), overflow.top());
            decorationOverflow.right() = std::max(decorationOverflow.right(), overflow.right());
            decorationOverflow.bottom() = std::max(decorationOverflow.bottom(), overflow.bottom());
            decorationOverflow.left() = std::max(decorationOverflow.left(), overflow.left());
        }
        if (box == &root)
            break;
    }

    if (decorationOverflow.isZero())
        return { };

    switch (writingMode.blockDirection()) {
    case FlowDirection::TopToBottom:
    case FlowDirection::BottomToTop:
        return { decorationOverflow.top(), decorationOverflow.right(), decorationOverflow.bottom(), decorationOverflow.left() };
    case FlowDirection::LeftToRight:
        return { decorationOverflow.right(), decorationOverflow.top(), decorationOverflow.left(), decorationOverflow.bottom() };
    case FlowDirection::RightToLeft:
        return { decorationOverflow.right(), decorationOverflow.bottom(), decorationOverflow.left(), decorationOverflow.top() };
    default:
        ASSERT_NOT_REACHED();
        return { };
    }
}

void InlineContentBuilder::updateOverflow(InlineContent& inlineContent, size_t startIndex) const
{
    updateInkOverflowForBoxes(inlineContent, startIndex);
    computeOverflowFromBoxes(inlineContent, startIndex);
}

void InlineContentBuilder::updateInkOverflowForBoxes(InlineContent& inlineContent, size_t startIndex) const
{
    if (!inlineContent.contentMayHaveInkOverflow())
        return;

    // Note that display lines don't know their box range yet (computeOverflowFromBoxes assigns it), so
    // group the boxes by the line index they carry.
    auto& displayContent = inlineContent.displayContent();
    auto boxes = displayContent.boxes.mutableSpan();
    CheckedRef root = m_blockFlow->layoutBox();
    CheckedRef view = m_blockFlow->view();
    auto initialContainingBlockSize = ceiledIntSize(LayoutSize { view->contentBoxWidth(), view->contentBoxHeight() });

    size_t firstBoxIndex = 0;
    while (firstBoxIndex < boxes.size() && boxes[firstBoxIndex].lineIndex() < startIndex)
        ++firstBoxIndex;

    while (firstBoxIndex < boxes.size()) {
        auto lineIndex = boxes[firstBoxIndex].lineIndex();
        auto boxCount = size_t { 0 };
        while (firstBoxIndex + boxCount < boxes.size() && boxes[firstBoxIndex + boxCount].lineIndex() == lineIndex)
            ++boxCount;

        auto boxesOnLine = boxes.subspan(firstBoxIndex, boxCount);
        updateInkOverflowForText(boxesOnLine, root, initialContainingBlockSize);
        updateInkOverflowForInlineBoxes(boxesOnLine, root);

        firstBoxIndex += boxCount;
    }
}

void InlineContentBuilder::updateInkOverflowForText(std::span<InlineDisplay::Box> boxes, const Layout::ElementBox& root, const IntSize& initialContainingBlockSize)
{
    auto logicalBottomForTextDecoration = std::optional<float> { };
    auto writingMode = root.writingMode();

    for (auto& displayBox : boxes) {
        if (!displayBox.isText())
            continue;

        CheckedRef textStyle = displayBox.style();

        auto textRunRect = displayBox.blockStartRelativePhysicalRect();
        auto inkOverflow = textRunRect;

        auto letterSpacing = textStyle->fontCascade().letterSpacing();
        if (letterSpacing < 0) {
            // Large negative letter spacing can produce text boxes with negative width (when glyphs position order gets completely backwards (123 turns into 321 starting at an offset))
            // Such spacing should go to ink overflow.
            if (textRunRect.width() < 0) {
                inkOverflow.setWidth({ });
                inkOverflow.shiftXEdgeTo(textRunRect.width());
            }
            // Last letter's negative spacing shrinks logical rect. Push it to ink overflow.
            inkOverflow.expand(-letterSpacing, { });
        }

        // Glyph overflow is measured on the line-over (top) and line-under (bottom) sides, while this rect (not yet flipped
        // for block direction) has block-start at its top in horizontal and at its left in vertical writing modes.
        auto glyphOverflow = displayBox.glyphOverflow();
        auto blockStartGlyphOverflow = writingMode.isLineInverted() ? glyphOverflow.bottom() : glyphOverflow.top();
        auto blockEndGlyphOverflow = writingMode.isLineInverted() ? glyphOverflow.top() : glyphOverflow.bottom();
        if (writingMode.isHorizontal())
            inkOverflow.inflate(0.f, blockStartGlyphOverflow, 0.f, blockEndGlyphOverflow);
        else
            inkOverflow.inflate(blockStartGlyphOverflow, 0.f, blockEndGlyphOverflow, 0.f);

        auto outsets = strokeAndTextShadowInkOverflowOutsets(textStyle, initialContainingBlockSize);
        inkOverflow.inflate(outsets.left(), outsets.top(), outsets.right(), outsets.bottom());

        auto decorations = inkOverflowOutsetsForTextDecorations(displayBox, root, boxes, writingMode, logicalBottomForTextDecoration);
        inkOverflow.inflate(decorations.left(), decorations.top(), decorations.right(), decorations.bottom());

        displayBox.setInkOverflow(inkOverflow);
    }
}

void InlineContentBuilder::updateInkOverflowForInlineBoxes(std::span<InlineDisplay::Box> boxes, const Layout::ElementBox& root)
{
    auto accumulatedInkOverflowRect = Layout::InlineRect { { }, { } };
    for (auto& displayBox : boxes | std::views::reverse) {
        auto mayHaveInkOverflow = displayBox.isText() || displayBox.isAtomicInlineBox() || displayBox.isGenericInlineLevelBox() || displayBox.isNonRootInlineBox();
        if (!mayHaveInkOverflow)
            continue;
        // Note that an atomic inline level box brings its own ink overflow with it (computed while building
        // the display content, from its renderer), so it only contributes to its parents here.
        if (displayBox.isAtomicInlineBox() || displayBox.isGenericInlineLevelBox()) {
            CheckedRef style = displayBox.style();
            auto inkOverflowRect = FloatRect { displayBox.blockStartRelativePhysicalRect() };

            if (style->hasOutlineInVisualOverflow()) {
                CheckedRef layoutBox = displayBox.layoutBox();
                auto usedStyle = displayBox.isFirstFormattedLine() ? layoutBox->firstLineUsedStyle() : layoutBox->usedStyle();
                inkOverflowRect.inflate(usedStyle.outlineSize());
            }

            if (!style->boxShadow().isNone()) {
                auto [topBoxShadow, bottomBoxShadow] = Style::shadowVerticalExtent(style->boxShadow(), style->usedZoomForLength());
                auto [leftBoxShadow, rightBoxShadow] = Style::shadowHorizontalExtent(style->boxShadow(), style->usedZoomForLength());
                if (topBoxShadow || bottomBoxShadow || leftBoxShadow || rightBoxShadow)
                    inkOverflowRect.inflate(-leftBoxShadow.toFloat(), -topBoxShadow.toFloat(), rightBoxShadow.toFloat(), bottomBoxShadow.toFloat());
            }

            displayBox.setInkOverflow(inkOverflowRect);
        }

        if (displayBox.isNonRootInlineBox()) {
            CheckedRef layoutBox = displayBox.layoutBox();
            CheckedRef style = layoutBox->style();
            auto inkOverflowRect = FloatRect { displayBox.blockStartRelativePhysicalRect() };
            // Fold the children in before the box's own decorations: an outline or a shadow goes around the
            // whole thing, not just around the box's own rect.
            if (!accumulatedInkOverflowRect.isEmpty())
                inkOverflowRect.uniteEvenIfEmpty(accumulatedInkOverflowRect);

            if (style->hasOutlineInVisualOverflow())
                inkOverflowRect.inflate(layoutBox->usedStyle().outlineSize());

            if (!style->boxShadow().isNone()) {
                auto [topBoxShadow, bottomBoxShadow] = Style::shadowVerticalExtent(style->boxShadow(), style->usedZoomForLength());
                auto [leftBoxShadow, rightBoxShadow] = Style::shadowHorizontalExtent(style->boxShadow(), style->usedZoomForLength());
                if (topBoxShadow || bottomBoxShadow || leftBoxShadow || rightBoxShadow)
                    inkOverflowRect.inflate(-leftBoxShadow.toFloat(), -topBoxShadow.toFloat(), rightBoxShadow.toFloat(), bottomBoxShadow.toFloat());
            }

            auto [textEmphasisAbove, textEmphasisBelow] = Layout::InlineFormattingUtils::textEmphasisForInlineBox(layoutBox, root);
            if (textEmphasisAbove || textEmphasisBelow)
                inkOverflowRect.inflate(0.f, textEmphasisAbove, 0.f, textEmphasisBelow);

            displayBox.setInkOverflow(inkOverflowRect);
        }

        auto parentBoxIsRoot = &displayBox.layoutBox().parent() == &root;
        if (parentBoxIsRoot)
            accumulatedInkOverflowRect = Layout::InlineRect { { }, { } };
        else if (accumulatedInkOverflowRect.isEmpty())
            accumulatedInkOverflowRect = displayBox.inkOverflow();
        else
            accumulatedInkOverflowRect.expandToContain(displayBox.inkOverflow());
    }
}

void InlineContentBuilder::computeOverflowFromBoxes(InlineContent& inlineContent, size_t startIndex) const
{
    auto& lines = inlineContent.displayContent().lines;
    auto& boxes = inlineContent.displayContent().boxes;

    size_t boxIndex = !startIndex ? 0 : lines[startIndex - 1].lastBoxIndex() + 1;
    CheckedRef rootBoxStyle = m_blockFlow->style();
    auto isLeftToRightInlineDirection = rootBoxStyle->writingMode().deprecatedIsLeftToRightDirection();
    auto isHorizontalWritingMode = rootBoxStyle->writingMode().isHorizontal();

    auto blockScrollableOverflowRect = FloatRect { };
    auto blockInkOverflowRect = FloatRect { };
    auto decoratingBoxesWithNegativePercentageInset = DecoratingBoxes { };

    auto hasMultilinePaintOverlap = false;
    auto paintOverlapsPreviousLine = [&](size_t lineIndex, const FloatRect& lineInkOverflowRect) {
        if (!lineIndex)
            return false;
        auto& previousInkOverflow = lines[lineIndex - 1].inkOverflow();
        return lineInkOverflowRect.y() <= previousInkOverflow.y() || previousInkOverflow.maxY() >= lineInkOverflowRect.maxY();
    };

    for (size_t lineIndex = 0; lineIndex < startIndex; ++lineIndex) {
        auto& line = lines[lineIndex];
        blockScrollableOverflowRect.unite(line.scrollableOverflow());
        blockInkOverflowRect.unite(line.inkOverflow());
        hasMultilinePaintOverlap = hasMultilinePaintOverlap || paintOverlapsPreviousLine(lineIndex, line.inkOverflow());
    }

    for (size_t lineIndex = startIndex; lineIndex < lines.size(); ++lineIndex) {
        auto& line = lines[lineIndex];
        auto lineScrollableOverflowRect = line.hasBlockLevelBox() ? FloatRect { } : line.contentScrollableOverflow();
        auto adjustOverflowLogicalWidthWithBlockFlowQuirk = [&] {
            if (line.hasBlockLevelBox()) {
                // A block box contributes its own through layoutOverflowRectForPropagation(), which uses the margin the box ended up with.
                return;
            }
            auto scrollableOverflowLogicalWidth = isHorizontalWritingMode ? lineScrollableOverflowRect.width() : lineScrollableOverflowRect.height();
            if (!isLeftToRightInlineDirection && line.contentLogicalWidth() > scrollableOverflowLogicalWidth) {
                // The only time when scrollable overflow here could be shorter than
                // the content width is when hanging RTL trailing content is applied (and ignored as scrollable overflow. See LineBoxBuilder::build.
                return;
            }
            auto adjustedOverflowLogicalWidth = line.contentLogicalWidth() + endPaddingQuirkValue(m_blockFlow);
            if (adjustedOverflowLogicalWidth > scrollableOverflowLogicalWidth) {
                auto overflowValue = adjustedOverflowLogicalWidth - scrollableOverflowLogicalWidth;
                if (isHorizontalWritingMode)
                    isLeftToRightInlineDirection ? lineScrollableOverflowRect.shiftMaxXEdgeBy(overflowValue) : lineScrollableOverflowRect.shiftXEdgeBy(-overflowValue);
                else
                    isLeftToRightInlineDirection ? lineScrollableOverflowRect.shiftMaxYEdgeBy(overflowValue) : lineScrollableOverflowRect.shiftYEdgeBy(-overflowValue);
            }
        };
        adjustOverflowLogicalWidthWithBlockFlowQuirk();

        if (line.hasContentfulInFlowBox() && !line.hasBlockLevelBox())
            inlineContent.setHasPaintedInlineLevelBoxes();

        auto firstBoxIndex = boxIndex;
        auto lineInkOverflowRect = lineScrollableOverflowRect;
        // Collect overflow from boxes.
        // Note while we compute ink overflow for all type of boxes including atomic inline level boxes (e.g. <iframe> <img>) as part of constructing
        // display boxes (see InlineDisplayContentBuilder) RenderBlockFlow expects visual overflow.
        // Visual overflow propagation is slightly different from ink overflow when it comes to renderers with self painting layers.
        // -and for now we consult atomic renderers for such visual overflow which is not how we are supposed to do in LFC.
        // (visual overflow is computed during their ::layout() call which we issue right before running inline layout)
        auto firstTextBoxIndex = std::optional<size_t> { };
        auto lastTextBoxIndex = std::optional<size_t> { };
        for (; boxIndex < boxes.size() && boxes[boxIndex].lineIndex() == lineIndex; ++boxIndex) {
            auto& box = boxes[boxIndex];

            if (box.isInlineBox()) {
                CheckedRef decoratingBoxStyle = box.style();
                if (decoratingBoxStyle->textDecorationLineInEffect() && decoratingBoxStyle->textDecorationInset().hasNegativePercentage())
                    decoratingBoxesWithNegativePercentageInset.add(CheckedRef { box.layoutBox() });
            }

            if (box.isRootInlineBox() || box.isEllipsis() || box.isLineBreak())
                continue;

            if (box.isText()) {
                lineInkOverflowRect.unite(box.inkOverflow());
                if (box.isVisible() && box.text().renderedContent().length()) {
                    firstTextBoxIndex = firstTextBoxIndex.value_or(boxIndex);
                    lastTextBoxIndex = boxIndex;
                }
                continue;
            }

            if (box.isAtomicInlineBox() || box.isBlockLevelBox()) {
                if (box.isBlockLevelBox())
                    inlineContent.setHasBlockLevelBoxes();
                // A block-level box that breaks across fragmentainers has the overflow of all its fragments on its first line.
                if (box.isBlockLevelBox() && !box.isFirstForLayoutBox())
                    continue;

                CheckedRef renderer = downcast<RenderBox>(*box.layoutBox().rendererForIntegration());
                if (!renderer->hasSelfPaintingLayer()) {
                    auto childInkOverflow = renderer->logicalVisualOverflowRectForPropagation(renderer->parent()->writingMode());
                    childInkOverflow.move(box.left(), box.top());
                    lineInkOverflowRect.unite(childInkOverflow);
                }

                if (!renderer->hasControlClip()) {
                    auto childScrollableOverflow = renderer->layoutOverflowRectForPropagation(renderer->parent()->writingMode());
                    childScrollableOverflow.move(box.left(), box.top());
                    lineScrollableOverflowRect.unite(childScrollableOverflow);
                }
                continue;
            }

            if (box.isInlineBox()) {
                bool hasSelfPaintingLayer = downcast<RenderElement>(*box.layoutBox().rendererForIntegration()).hasSelfPaintingLayer();
                if (!hasSelfPaintingLayer)
                    lineInkOverflowRect.unite(box.inkOverflow());

                if (line.hasBlockLevelBox()) {
                    if (hasSelfPaintingLayer || !box.layoutBox().style().opacity().isOpaque() || protect(box.layoutBox().style())->hasOutline()) {
                        // See if the inline box has properties that affect block-in-inline painting.
                        inlineContent.setHasPaintedInlineLevelBoxes();
                    }
                }
                continue;
            }
        }

        if (firstTextBoxIndex && lastTextBoxIndex) {
            auto [leadingOverflow, trailingOverflow] = glyphOverflowInInlineDirection(*firstTextBoxIndex, *lastTextBoxIndex, boxes, lineInkOverflowRect, line.isLeftToRightInlineDirection());
            lineInkOverflowRect.inflate(leadingOverflow, { }, trailingOverflow, { });
        }

        if (line.hasEllipsis()) {
            // "If any part of the block overflow ellipsis overflows, it is treated as scrollable overflow"
            // https://drafts.csswg.org/css-overflow-4/#block-ellipsis
            if (auto ellipsis = inlineContent.displayContent().lineEllipsis(lineIndex); ellipsis && ellipsis->type == InlineDisplay::Line::Ellipsis::Type::Block) {
                // Like text, the ellipsis overflows the line only in the inline direction: its rect is as tall as the root inline box, which
                // can be taller than the line (e.g. with a small line-height).
                auto ellipsisScrollableOverflowRect = ellipsis->blockStartRelativePhysicalRect;
                if (line.isHorizontal()) {
                    ellipsisScrollableOverflowRect.setY(lineScrollableOverflowRect.y());
                    ellipsisScrollableOverflowRect.setHeight(lineScrollableOverflowRect.height());
                } else {
                    ellipsisScrollableOverflowRect.setX(lineScrollableOverflowRect.x());
                    ellipsisScrollableOverflowRect.setWidth(lineScrollableOverflowRect.width());
                }
                lineScrollableOverflowRect.unite(ellipsisScrollableOverflowRect);
                lineInkOverflowRect.unite(ellipsis->blockStartRelativePhysicalRect);
            }
        }

        line.setScrollableOverflow(lineScrollableOverflowRect);
        line.setInkOverflow(lineInkOverflowRect);
        line.setFirstBoxIndex(firstBoxIndex);

        blockScrollableOverflowRect.unite(lineScrollableOverflowRect);
        blockInkOverflowRect.unite(lineInkOverflowRect);

        ASSERT(line.boxCount() == boxIndex - firstBoxIndex);

        hasMultilinePaintOverlap = hasMultilinePaintOverlap || paintOverlapsPreviousLine(lineIndex, lineInkOverflowRect);
    }
    inlineContent.setHasMultilinePaintOverlap(hasMultilinePaintOverlap);
    inlineContent.setScrollableOverflow(blockScrollableOverflowRect);
    inlineContent.setInkOverflow(blockInkOverflowRect);

    if (!decoratingBoxesWithNegativePercentageInset.isEmpty())
        adjustInkOverflowForPercentageTextDecorationInsets(inlineContent, startIndex, decoratingBoxesWithNegativePercentageInset);
}

void InlineContentBuilder::adjustInkOverflowForPercentageTextDecorationInsets(InlineContent& inlineContent, size_t startIndex, const DecoratingBoxes& decoratingBoxes) const
{
    // A negative 'text-decoration-inset' extends the decoration past the text box, and that overhang has to be in the ink overflow or it gets clipped.
    // When the inset is a percentage it resolves against the inline size of the whole decorating box (for box-decoration-break: slice), which spans every fragment
    // of that box and so is only known once all the lines are built.
    auto& lines = inlineContent.displayContent().lines;
    auto& boxes = inlineContent.displayContent().boxes;
    auto isHorizontalWritingMode = m_blockFlow->writingMode().isHorizontal();

    auto inlineSizeForEachDecoratingBox = [&] {
        auto inlineSizes = HashMap<CheckedRef<const Layout::Box>, float> { };
        for (auto& box : boxes) {
            if (!box.isNonRootInlineBox())
                continue;
            CheckedRef layoutBox { box.layoutBox() };
            if (!decoratingBoxes.contains(layoutBox))
                continue;
            inlineSizes.add(layoutBox, 0.f).iterator->value += isHorizontalWritingMode ? box.width() : box.height();
        }
        return inlineSizes;
    };

    auto outwardInsetForEachDecoratingBox = [&] {
        auto inlineSizes = inlineSizeForEachDecoratingBox();
        auto outwardInsets = HashMap<CheckedRef<const Layout::Box>, float> { };
        for (auto& decoratingBox : decoratingBoxes) {
            auto inlineSize = [&] {
                if (decoratingBox->isInlineBox())
                    return inlineSizes.getOptional(decoratingBox).value_or(0.f);
                auto blockContainerInlineSize = 0.f;
                for (auto& line : lines)
                    blockContainerInlineSize += line.contentLogicalWidth();
                return blockContainerInlineSize;
            }();

            CheckedRef style = decoratingBox->style();
            if (auto outwardInset = style->textDecorationInset().outwardExtent(style, inlineSize))
                outwardInsets.add(decoratingBox, outwardInset);
        }
        return outwardInsets;
    };
    auto outwardInsets = outwardInsetForEachDecoratingBox();
    if (outwardInsets.isEmpty()) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto blockInkOverflowRect = inlineContent.inkOverflow();
    auto boxIndex = !startIndex ? 0 : lines[startIndex - 1].lastBoxIndex() + 1;
    for (size_t lineIndex = startIndex; lineIndex < lines.size(); ++lineIndex) {
        auto& line = lines[lineIndex];

        auto outwardInsetOnLine = [&] {
            auto largestOutwardInset = 0.f;
            for (; boxIndex < boxes.size() && boxes[boxIndex].lineIndex() == lineIndex; ++boxIndex) {
                auto& box = boxes[boxIndex];
                if (!box.isInlineBox())
                    continue;
                if (auto outwardInset = outwardInsets.getOptional(CheckedRef { box.layoutBox() }))
                    largestOutwardInset = std::max(largestOutwardInset, *outwardInset);
            }
            return largestOutwardInset;
        };

        auto outwardInset = outwardInsetOnLine();
        if (!outwardInset)
            continue;

        auto lineInkOverflowRect = line.inkOverflow();
        auto expansion = ceilf(outwardInset);
        isHorizontalWritingMode ? lineInkOverflowRect.inflate(expansion, 0.f, expansion, 0.f) : lineInkOverflowRect.inflate(0.f, expansion, 0.f, expansion);
        line.setInkOverflow(lineInkOverflowRect);
        blockInkOverflowRect.unite(lineInkOverflowRect);
    }
    inlineContent.setInkOverflow(blockInkOverflowRect);
}

void InlineContentBuilder::computeIsFirstIsLastBoxAndBidiReorderingForInlineContent(InlineDisplay::Boxes& boxes) const
{
    if (boxes.isEmpty()) {
        // Line clamp may produce a completely empty IFC.
        return;
    }

    HashMap<const Layout::Box*, size_t> lastDisplayBoxForLayoutBoxIndexes;
    lastDisplayBoxForLayoutBoxIndexes.reserveInitialCapacity(boxes.size() - 1);

    ASSERT(boxes[0].isRootInlineBox());
    boxes[0].setIsFirstForLayoutBox();
    size_t lastRootInlineBoxIndex = 0;

    for (size_t index = 1; index < boxes.size(); ++index) {
        auto& displayBox = boxes[index];
        if (displayBox.isRootInlineBox()) {
            lastRootInlineBoxIndex = index;
            continue;
        }
        CheckedRef layoutBox = displayBox.layoutBox();
        if (is<Layout::InlineTextBox>(layoutBox) && displayBox.bidiLevel() != UBIDI_DEFAULT_LTR)
            downcast<RenderText>(*layoutBox->rendererForIntegration()).setNeedsVisualReordering();

        if (lastDisplayBoxForLayoutBoxIndexes.set(layoutBox.ptr(), index).isNewEntry)
            displayBox.setIsFirstForLayoutBox();
    }
    for (auto index : lastDisplayBoxForLayoutBoxIndexes.values())
        boxes[index].setIsLastForLayoutBox();

    boxes[lastRootInlineBoxIndex].setIsLastForLayoutBox();
}

FloatRect InlineContentBuilder::handlePartialDisplayContentUpdate(Layout::InlineLayoutResult&& layoutResult, InlineContent& inlineContent, const Layout::InlineDamage* lineDamage) const
{
    if (lineDamage && lineDamage->hasTruncatedDisplayContent())
        return appendToTruncatedDisplayContent(WTF::move(layoutResult), inlineContent, *lineDamage);

    auto firstDamagedLineIndex = [&]() -> std::optional<size_t> {
        auto& displayContentFromPreviousLayout = inlineContent.displayContent();
        if (!lineDamage || !lineDamage->layoutStartPosition() || !displayContentFromPreviousLayout.lines.size())
            return { };
        auto candidateLineIndex = lineDamage->layoutStartPosition()->lineIndex;
        if (candidateLineIndex >= displayContentFromPreviousLayout.lines.size()) {
            ASSERT_NOT_REACHED();
            return { };
        }
        if (layoutResult.displayContent.boxes.size() && candidateLineIndex > layoutResult.displayContent.boxes[0].lineIndex()) {
            // We should never generate lines _before_ the damaged line.
            ASSERT_NOT_REACHED();
            return { };
        }
        return { candidateLineIndex };
    }();

    auto firstDamagedBoxIndex = [&]() -> std::optional<size_t> {
        auto& displayContentFromPreviousLayout = inlineContent.displayContent();
        return firstDamagedLineIndex ? std::make_optional(displayContentFromPreviousLayout.lines[*firstDamagedLineIndex].firstBoxIndex()) : std::nullopt;
    }();

    auto numberOfDamagedLines = [&]() -> std::optional<size_t> {
        if (!firstDamagedLineIndex)
            return { };
        auto& displayContentFromPreviousLayout = inlineContent.displayContent();
        ASSERT(layoutResult.range != Layout::InlineLayoutResult::Range::Full);
        auto candidateLineCount = layoutResult.range == Layout::InlineLayoutResult::Range::FullFromDamage
            ? displayContentFromPreviousLayout.lines.size() - *firstDamagedLineIndex
            : layoutResult.displayContent.lines.size();

        if (*firstDamagedLineIndex + candidateLineCount > displayContentFromPreviousLayout.lines.size()) {
            ASSERT_NOT_REACHED();
            return { };
        }
        return { candidateLineCount };
    }();

    auto numberOfDamagedBoxes = [&]() -> std::optional<size_t> {
        if (!firstDamagedLineIndex || !numberOfDamagedLines || !firstDamagedBoxIndex)
            return { };
        auto& displayContentFromPreviousLayout = inlineContent.displayContent();
        ASSERT(*firstDamagedLineIndex + *numberOfDamagedLines <= displayContentFromPreviousLayout.lines.size());
        size_t boxCount = 0;
        for (size_t i = 0; i < *numberOfDamagedLines; ++i)
            boxCount += displayContentFromPreviousLayout.lines[*firstDamagedLineIndex + i].boxCount();
        ASSERT(boxCount);
        return { boxCount };
    }();

    auto damagedRect = FloatRect { };

    if (!firstDamagedLineIndex || !numberOfDamagedLines || !firstDamagedBoxIndex || !numberOfDamagedBoxes) {
        ASSERT_NOT_REACHED();
        // We failed to compute the damaged range. Do not leave stale display boxes in place.
        for (auto& line : inlineContent.displayContent().lines)
            damagedRect.unite(line.inkOverflow());
        inlineContent.displayContent().clear();
        return damagedRect;
    }

    auto numberOfNewLines = layoutResult.displayContent.lines.size();
    auto numberOfNewBoxes = layoutResult.displayContent.boxes.size();

    auto adjustDamagedRectWithLineRange = [&](size_t firstLineIndex, size_t lineCount) {
        auto& lines = inlineContent.displayContent().lines;
        ASSERT(firstLineIndex + lineCount <= lines.size());
        for (size_t i = 0; i < lineCount; ++i)
            damagedRect.unite(lines[firstLineIndex + i].inkOverflow());
    };

    // Repaint the damaged content boundary.
    adjustDamagedRectWithLineRange(*firstDamagedLineIndex, *numberOfDamagedLines);

    switch (layoutResult.range) {
    case Layout::InlineLayoutResult::Range::FullFromDamage: {
        auto& displayContent = inlineContent.displayContent();
        displayContent.remove(*firstDamagedLineIndex, *numberOfDamagedLines, *firstDamagedBoxIndex, *numberOfDamagedBoxes);
        displayContent.append(WTF::move(layoutResult.displayContent));
        break;
    }
    case Layout::InlineLayoutResult::Range::PartialFromDamage: {
        auto& displayContent = inlineContent.displayContent();
        displayContent.remove(*firstDamagedLineIndex, *numberOfDamagedLines, *firstDamagedBoxIndex, *numberOfDamagedBoxes);
        displayContent.insert(WTF::move(layoutResult.displayContent), *firstDamagedLineIndex, *firstDamagedBoxIndex);

        auto adjustCachedBoxIndexesIfNeeded = [&] {
            if (numberOfNewBoxes == *numberOfDamagedBoxes)
                return;
            auto firstCleanLineIndex = *firstDamagedLineIndex + *numberOfDamagedLines;
            auto& lines = displayContent.lines;
            for (size_t cleanLineIndex = firstCleanLineIndex; cleanLineIndex < lines.size(); ++cleanLineIndex) {
                auto firstBoxIndex = lines[cleanLineIndex].firstBoxIndex();
                if (numberOfNewBoxes >= *numberOfDamagedBoxes) {
                    lines[cleanLineIndex].setFirstBoxIndex(firstBoxIndex + (numberOfNewBoxes - *numberOfDamagedBoxes));
                    continue;
                }
                auto decrease = *numberOfDamagedBoxes - numberOfNewBoxes;
                lines[cleanLineIndex].setFirstBoxIndex(decrease > firstBoxIndex ? 0uz : firstBoxIndex - decrease);
            }
        };
        adjustCachedBoxIndexesIfNeeded();
        break;
    }
    case Layout::InlineLayoutResult::Range::Full:
    default:
        ASSERT_NOT_REACHED();
    }

    updateOverflow(inlineContent, *firstDamagedLineIndex);
    // Repaint the new content boundary.
    adjustDamagedRectWithLineRange(*firstDamagedLineIndex, numberOfNewLines);

    return damagedRect;
}

void InlineContentBuilder::truncateDisplayContent(InlineContent& inlineContent, Layout::InlineDamage& lineDamage) const
{
    auto& displayContent = inlineContent.displayContent();
    auto& lines = displayContent.lines;
    auto& boxes = displayContent.boxes;
    // No damaged line (SVG text) means every line is rebuilt.
    auto lineIndex = lineDamage.layoutStartPosition() ? lineDamage.layoutStartPosition()->lineIndex : 0;
    if (lineIndex >= lines.size())
        return;

    auto truncatedInkOverflow = FloatRect { };
    for (auto& line : lines.subspan(lineIndex))
        truncatedInkOverflow.unite(line.inkOverflow());

    auto firstBoxIndex = lineIndex ? lines[lineIndex - 1].lastBoxIndex() + 1 : 0;
    ASSERT(firstBoxIndex <= boxes.size());
    displayContent.remove(lineIndex, lines.size() - lineIndex, firstBoxIndex, boxes.size() - firstBoxIndex);

    auto& svgTextFragments = inlineContent.svgTextFragmentsForBoxes();
    if (svgTextFragments.size() > boxes.size())
        svgTextFragments.shrink(boxes.size());
    inlineContent.releaseCaches();

    lineDamage.setDisplayContentTruncated(truncatedInkOverflow);
}

FloatRect InlineContentBuilder::appendToTruncatedDisplayContent(Layout::InlineLayoutResult&& layoutResult, InlineContent& inlineContent, const Layout::InlineDamage& lineDamage) const
{
    // truncateDisplayContent dropped the lines from the damaged line on. There are no trailing display boxes
    // to stop at, so layout always runs to the end of the content. Any further change after a removal
    // invalidates the whole line layout, so the damaged line is still the one truncation happened at.
    auto& displayContent = inlineContent.displayContent();
    auto firstNewLineIndex = displayContent.lines.size();
    ASSERT(lineDamage.layoutStartPosition() && lineDamage.layoutStartPosition()->lineIndex == firstNewLineIndex);
    ASSERT(layoutResult.range == Layout::InlineLayoutResult::Range::FullFromDamage);

    // Repaint the removed content boundary.
    auto damagedRect = lineDamage.truncatedContentInkOverflow();

    displayContent.append(WTF::move(layoutResult.displayContent));
    updateOverflow(inlineContent, firstNewLineIndex);
    // Repaint the new content boundary.
    for (auto& line : displayContent.lines.subspan(firstNewLineIndex))
        damagedRect.unite(line.inkOverflow());

    return damagedRect;
}

}
