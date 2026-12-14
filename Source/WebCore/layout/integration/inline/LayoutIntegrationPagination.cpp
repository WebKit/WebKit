/*
 * Copyright (C) 2017-2020 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationPagination.h"

#include "BlockLayoutState.h"
#include "FontCascade.h"
#include "InlineIteratorLineBox.h"
#include "LayoutContainingBlockChainIterator.h"
#include "LayoutState.h"
#include "PlacedFloats.h"
#include "RenderBlockFlow.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleOrphans.h"
#include "StyleWidows.h"
#include <wtf/Borrow.h>

namespace WebCore::LayoutIntegration {

NODELETE static LayoutUnit computeFirstLineSnapAdjustment(const InlineDisplay::Line& line, const Layout::BlockLayoutState::LineGrid& lineGrid)
{
    auto gridLineHeight = lineGrid.rowHeight;

    auto& gridFontMetrics = lineGrid.primaryFont->fontMetrics();
    auto lineGridFontAscent = gridFontMetrics.intAscent(line.baselineType());
    auto lineGridFontHeight = gridFontMetrics.intHeight();
    auto lineGridHalfLeading = (gridLineHeight - lineGridFontHeight) / 2;
    auto firstLineTop = lineGrid.topRowOffset;
    auto firstTextTop = firstLineTop + lineGridHalfLeading;
    auto firstBaselinePosition = firstTextTop + lineGridFontAscent;

    auto baseline =  LayoutUnit { line.baseline() };
    return lineGrid.paginationOrigin.value_or(LayoutSize { }).height() + firstBaselinePosition - baseline;
}

std::pair<Vector<LineAdjustment>, std::optional<LayoutRestartLine>> computeAdjustmentsForPagination(const InlineContent& inlineContent, const Layout::PlacedFloats& placedFloats, size_t layoutStartLineIndex, bool allowLayoutRestart, const Layout::BlockLayoutState& blockLayoutState, RenderBlockFlow& flow)
{
    auto lineCount = inlineContent.displayContent().lines.size();
    Vector<LineAdjustment> adjustments { lineCount };

    HashMap<size_t, LayoutUnit> lineFloatBottomMap;
    for (auto& floatBox : placedFloats.list()) {
        auto placedByLine = floatBox.placedByLine();
        // Only the floats this layout placed: not the ones other blocks placed (inherited ones, ones inside a block in the inline content),
        // and not the ones on the lines before the first line a partial layout lays out.
        if (placedByLine ? *placedByLine < layoutStartLineIndex : &Layout::containingBlock(protect(floatBox.layoutBox())) != &placedFloats.blockFormattingContextRoot())
            continue;

        CheckedRef renderer = downcast<RenderBox>(*floatBox.layoutBox().rendererForIntegration());
        bool isUnsplittable = renderer->isUnsplittableForPagination() || renderer->style().breakInside() == BreakInside::Avoid;

        if (!placedByLine) {
            if (isUnsplittable) {
                flow.updateMinimumPageHeight(floatBox.marginBoxTop().value(), floatBox.marginBoxSize().height());
            }
            continue;
        }

        auto floatMinimumBottom = [&] {
            if (isUnsplittable)
                return floatBox.marginBoxBottom().value();

            if (CheckedPtr block = dynamicDowncast<RenderBlockFlow>(renderer)) {
                if (auto firstLine = InlineIterator::firstLineBoxFor(*block))
                    return LayoutUnit { firstLine->logicalBottom() };
            }
            return 0_lu;
        }();

        auto result = lineFloatBottomMap.add(*placedByLine, floatMinimumBottom);
        if (!result.isNewEntry)
            result.iterator->value = std::max(floatMinimumBottom, result.iterator->value);
    }

    std::optional<size_t> previousPageBreakIndex;
    std::optional<LayoutRestartLine> layoutRestartLine;

    size_t widows = flow.style().widows().tryValue().value_or(0).value;
    size_t orphans = flow.style().orphans().tryValue().value_or(2).value;

    auto accumulatedOffset = 0_lu;
    for (size_t lineIndex = 0; lineIndex < lineCount;) {
        auto line = InlineIterator::lineBoxFor(inlineContent, lineIndex);
        auto floatMinimumBottom = lineFloatBottomMap.getOptional(lineIndex).value_or(0_lu);

        auto adjustment = flow.computeLineAdjustmentForPagination(line, accumulatedOffset, floatMinimumBottom);
        if (layoutRestartLine && layoutRestartLine->index == lineIndex) {
            ASSERT(!layoutRestartLine->offset);
            layoutRestartLine->offset = adjustment.strut;
        }

        if (adjustment.isFirstAfterPageBreak) {
            auto remainingLines = lineCount - lineIndex;
            // Ignore the last line if it is completely empty.
            if (inlineContent.displayContent().lines.last().lineBoxRect().isEmpty())
                remainingLines--;

            // See if there are enough lines left to meet the widow requirement.
            if (!adjustment.isOversizedLine && remainingLines < widows && allowLayoutRestart && !layoutRestartLine) {
                auto previousPageLineCount = lineIndex - previousPageBreakIndex.value_or(0);
                auto neededLines = widows - remainingLines;
                auto availableLines = previousPageLineCount > orphans ? previousPageLineCount - orphans : 0;
                auto linesToMove = std::min(neededLines, availableLines);
                if (linesToMove) {
                    auto breakIndex = lineIndex - linesToMove;
                    // Set the widow break and recompute the adjustments starting from that line.
                    flow.setBreakAtLineToAvoidWidow(breakIndex + 1);
                    lineIndex = breakIndex;
                    // We need to redo the layout starting from the break for things like intrusive floats.
                    layoutRestartLine = { breakIndex, { } };
                    continue;
                }
            }

            previousPageBreakIndex = lineIndex;
        }

        accumulatedOffset += adjustment.strut;

        if (adjustment.isFirstAfterPageBreak) {
            if (!lineIndex)
                accumulatedOffset += inlineContent.clearGapBeforeFirstLine();

            if (flow.style().lineSnap() != LineSnap::None && blockLayoutState.lineGrid())
                accumulatedOffset += computeFirstLineSnapAdjustment(inlineContent.displayContent().lines[lineIndex], *blockLayoutState.lineGrid());
        }

        adjustments[lineIndex] = LineAdjustment { accumulatedOffset, adjustment.isFirstAfterPageBreak };

        ++lineIndex;
    }

    flow.clearDidBreakAtLineToAvoidWidow();

    if (!previousPageBreakIndex)
        return { };

    return { WTF::move(adjustments), layoutRestartLine };
}

void adjustLinePositionsForPagination(InlineContent& inlineContent, const Vector<LineAdjustment>& adjustments)
{
    if (adjustments.isEmpty())
        return;

    auto writingMode = inlineContent.formattingContextRoot().style().writingMode();
    bool isHorizontalWritingMode = writingMode.isHorizontal();

    auto& displayContent = inlineContent.displayContent();
    for (size_t lineIndex = 0; lineIndex < displayContent.lines.size(); ++lineIndex) {
        auto& line = displayContent.lines[lineIndex];
        auto& adjustment = adjustments[lineIndex];
        displayContent.moveLineInBlockDirection(lineIndex, adjustment.offset);
        if (adjustment.isFirstAfterPageBreak)
            line.setIsFirstAfterPageBreak();
    }
    for (auto& box : displayContent.boxes) {
        auto offset = adjustments[box.lineIndex()].offset;
        if (isHorizontalWritingMode)
            box.moveVertically(offset);
        else
            box.moveHorizontally(offset);
    }
}

void adjustFloatPositionsForPagination(Layout::PlacedFloats& placedFloats, Layout::LayoutState& layoutState, const Vector<LineAdjustment>& adjustments, size_t layoutStartLineIndex)
{
    Borrow floats = placedFloats.list();
    for (size_t index = 0; index < floats->size(); ++index) {
        // A float moves with the line that placed it. The ones an earlier layout placed on the lines before the first line a partial layout
        // lays out stay where that layout put them.
        auto line = floats[index].placedByLine();
        if (!line || *line < layoutStartLineIndex)
            continue;
        auto offset = adjustments[*line].offset;
        if (!offset)
            continue;
        layoutState.ensureGeometryForBox(protect(floats[index].layoutBox())).moveVertically(offset);
        placedFloats.moveOnBlockAxis(index, offset);
    }
}

void removeFloatsPlacedByLines(Layout::PlacedFloats& placedFloats, size_t firstLineIndex)
{
    // Inline layout starts over at this line in the same block layout, and the line and the ones after it place their floats again.
    // The floats of the lines before it stay.
    auto floatsToPlaceAgain = Vector<CheckedRef<const Layout::Box>> { };
    for (auto& floatItem : placedFloats.list()) {
        if (auto line = floatItem.placedByLine(); line && *line >= firstLineIndex)
            floatsToPlaceAgain.append(protect(floatItem.layoutBox()));
    }
    for (auto& floatBox : floatsToPlaceAgain)
        placedFloats.remove(floatBox);
}

}
