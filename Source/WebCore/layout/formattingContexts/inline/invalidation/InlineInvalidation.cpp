/*
 * Copyright (C) 2021-2024 Apple Inc. All rights reserved.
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
#include "InlineInvalidation.h"

#include "InlineDamage.h"
#include "InlineSoftLineBreakItem.h"
#include "InlineTextItem.h"
#include "LayoutElementBox.h"
#include "LayoutInlineTextBox.h"
#include "LayoutUnit.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextBreakingPositionContext.h"
#include "WritingMode.h"
#include <ranges>
#include <wtf/Range.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore::Layout {

WTF_MAKE_TZONE_ALLOCATED_IMPL(InlineDamage);

InlineInvalidation::InlineInvalidation(InlineDamage& inlineDamage, const InlineItemList& inlineItemList, const InlineDisplay::Content& displayContent)
    : m_inlineDamage(inlineDamage)
    , m_inlineItemList(inlineItemList)
    , m_displayContent(displayContent)
{
}

bool InlineInvalidation::rootStyleWillChange(const ElementBox& formattingContextRoot, const Style::ComputedStyle& newStyle, Style::Difference diff)
{
    ASSERT(formattingContextRoot.establishesInlineFormattingContext());

    if (diff == Style::DifferenceResult::Layout) {
        m_inlineDamage.resetLayoutPosition();
        m_inlineDamage.setDamageReason(InlineDamage::Reason::StyleChange);
    }

    if (m_inlineDamage.isInlineItemListDirty())
        return true;

    if (rootStyleChangeNeedsInlineItemListUpdate(formattingContextRoot, newStyle))
        m_inlineDamage.setInlineItemListDirty();

    return true;
}

bool InlineInvalidation::rootStyleChangeNeedsInlineItemListUpdate(const ElementBox& formattingContextRoot, const Style::ComputedStyle& newStyle)
{
    ASSERT(formattingContextRoot.establishesInlineFormattingContext());

    CheckedRef oldStyle = formattingContextRoot.style();

    if (TextBreakingPositionContext { oldStyle } != TextBreakingPositionContext { newStyle })
        return true;

    if (!oldStyle->fontCascadeEqual(newStyle))
        return true;

    CheckedPtr newFirstLineStyle = newStyle.pseudoElementStyle({ PseudoElementType::FirstLine });
    CheckedPtr oldFirstLineStyle = oldStyle->pseudoElementStyle({ PseudoElementType::FirstLine });
    if (newFirstLineStyle && oldFirstLineStyle && !oldFirstLineStyle->fontCascadeEqual(*newFirstLineStyle))
        return true;

    if ((newFirstLineStyle && !newFirstLineStyle->fontCascadeEqual(oldStyle)) || (oldFirstLineStyle && !oldFirstLineStyle->fontCascadeEqual(newStyle)))
        return true;

    if (oldStyle->writingMode().bidiDirection() != newStyle.writingMode().bidiDirection() || oldStyle->unicodeBidi() != newStyle.unicodeBidi() || oldStyle->tabSize() != newStyle.tabSize() || oldStyle->textSecurity() != newStyle.textSecurity())
        return true;

    // 'white-space-trim' changes which collapsible white space items are generated for this formatting context.
    if (oldStyle->whiteSpaceTrim() != newStyle.whiteSpaceTrim())
        return true;

    return false;
}

bool InlineInvalidation::styleWillChange(const Box& layoutBox, const Style::ComputedStyle& newStyle, Style::Difference diff)
{
    if (diff == Style::DifferenceResult::Layout) {
        m_inlineDamage.resetLayoutPosition();
        m_inlineDamage.setDamageReason(InlineDamage::Reason::StyleChange);
    }

    if (m_inlineDamage.isInlineItemListDirty())
        return true;

    if (styleChangeNeedsInlineItemListUpdate(layoutBox, newStyle))
        m_inlineDamage.setInlineItemListDirty();

    return true;
}

bool InlineInvalidation::styleChangeNeedsInlineItemListUpdate(const Box& layoutBox, const Style::ComputedStyle& newStyle)
{
    if (layoutBox.isInlineTextBox()) {
        // Either the root or parent inline box takes care of this style change.
        return false;
    }

    CheckedRef oldStyle = layoutBox.style();

    auto hasInlineItemTypeChanged = oldStyle->hasOutOfFlowPosition() != newStyle.hasOutOfFlowPosition()
        || (oldStyle->floating() != Float::None) != (newStyle.floating() != Float::None)
        || oldStyle->display() != newStyle.display();
    if (hasInlineItemTypeChanged)
        return true;

    // 'white-space-trim' changes which collapsible white space items are generated around its carrier
    // (an inline box or an inline-block), so the inline item list must be rebuilt.
    if (oldStyle->whiteSpaceTrim() != newStyle.whiteSpaceTrim())
        return true;

    if (!layoutBox.isInlineBox())
        return false;

    auto contentMayNeedNewBreakingPositionsAndMeasuring = TextBreakingPositionContext { oldStyle } != TextBreakingPositionContext { newStyle } || !oldStyle->fontCascadeEqual(newStyle);
    if (contentMayNeedNewBreakingPositionsAndMeasuring)
        return true;

    auto bidiContextChanged = oldStyle->unicodeBidi() != newStyle.unicodeBidi() || oldStyle->writingMode().bidiDirection() != newStyle.writingMode().bidiDirection();
    if (bidiContextChanged)
        return true;

    return false;
}

static bool hasCleanInlineItemList(const InlineDamage* inlineDamage, const InlineItemList& inlineItemList)
{
    if (inlineItemList.isEmpty())
        return false;
    return !inlineDamage || !inlineDamage->isInlineItemListDirty();
}

bool InlineInvalidation::rootStyleChangeInvalidatesInlineItemsWithoutLines(const InlineDamage* inlineDamage, const InlineItemList& inlineItemList, const ElementBox& formattingContextRoot, const Style::ComputedStyle& newStyle)
{
    return hasCleanInlineItemList(inlineDamage, inlineItemList) && rootStyleChangeNeedsInlineItemListUpdate(formattingContextRoot, newStyle);
}

bool InlineInvalidation::styleChangeInvalidatesInlineItemsWithoutLines(const InlineDamage* inlineDamage, const InlineItemList& inlineItemList, const Box& layoutBox, const Style::ComputedStyle& newStyle)
{
    return hasCleanInlineItemList(inlineDamage, inlineItemList) && styleChangeNeedsInlineItemListUpdate(layoutBox, newStyle);
}

bool InlineInvalidation::inlineLevelBoxContentWillChange(const Box&)
{
    // FIXME: Add support for partial layout when inline box content change may trigger size change.
    m_inlineDamage.resetLayoutPosition();
    return true;
}

struct DamagedContent {
    const CheckedRef<const Box> layoutBox;
    // Only text type of boxes may have offset. No offset also simply points to the end of the layout box.
    std::optional<size_t> offset { };
    enum class Type : uint8_t {
        Insertion,
        Removal
    };
    Type type { Type::Insertion };
};
static std::optional<size_t> damagedLineIndex(const DamagedContent& damagedContent, const InlineDisplay::Boxes& displayBoxes)
{
    ASSERT(!displayBoxes.isEmpty());

    if (displayBoxes.size() == 1) {
        // Let's return the first line on empty content (when only root inline display box is present). 
        return displayBoxes.last().lineIndex();
    }

    auto lastDisplayBoxIndexForLayoutBox = [&]() -> std::optional<size_t> {
        for (auto index = displayBoxes.size(); index--;) {
            auto& displayBox = displayBoxes[index];
            if (damagedContent.layoutBox.ptr() == &displayBox.layoutBox())
                return index;
        }
        // FIXME: When the damaged layout box does not generate even one display box (all collapsed), we should
        // look at previous/next content to damage lines.
        return { };
    };
    auto lastDisplayBoxIndex = lastDisplayBoxIndexForLayoutBox();
    if (!lastDisplayBoxIndex) {
        // FIXME: Completely collapsed content should not trigger full invalidation.
        return { };
    }

    auto candidateLineIndex = [&](auto damagedDisplayBoxIndex) -> std::optional<size_t> {
        if (!damagedDisplayBoxIndex || damagedDisplayBoxIndex >= displayBoxes.size()) {
            ASSERT_NOT_REACHED();
            return { };
        }
        auto& damagedDisplayBox = displayBoxes[damagedDisplayBoxIndex];
        ASSERT(&damagedDisplayBox.layoutBox() == damagedContent.layoutBox.ptr());
        // In case of content deletion, we may need to damage the "previous" line.
        if (damagedContent.type == DamagedContent::Type::Insertion || !damagedDisplayBox.lineIndex())
            return { damagedDisplayBox.lineIndex() };
        auto previousLineEndsWithLineBreak = [&] {
            // Under bidi, the line break may not be the visually last box on the previous line. Going back a line is unnecessary then, but still correct.
            for (auto index = damagedDisplayBoxIndex; index--;) {
                if (displayBoxes[index].lineIndex() != damagedDisplayBox.lineIndex())
                    return displayBoxes[index].isLineBreak();
            }
            ASSERT_NOT_REACHED();
            return false;
        };
        if (!previousLineEndsWithLineBreak()) {
            // Removal may shrink the line's leading content so that it now fits on the previous line.
            // FIXME: Only removals before the first soft wrap opportunity on the line can do that. Non-whitespace inline items end at
            // soft wrap opportunities, so we could stay on the current line when the removal is past the line's leading inline item
            // (keeping in mind that the leading content may continue into the next inline box, e.g. <b>ma</b>kes).
            return { damagedDisplayBox.lineIndex() - 1 };
        }
        if (!displayBoxes[damagedDisplayBoxIndex - 1].isRootInlineBox()) {
            // There's more content in front, it's safe to stay on the current line.
            ASSERT(displayBoxes[damagedDisplayBoxIndex - 1].lineIndex() == damagedDisplayBox.lineIndex());
            return { damagedDisplayBox.lineIndex() };
        }
        auto damagedContentIsFirstContentOnLine = !damagedDisplayBox.isText() || (damagedContent.offset && (!*damagedContent.offset || damagedDisplayBox.text().start() == *damagedContent.offset));
        return { damagedContentIsFirstContentOnLine ? damagedDisplayBox.lineIndex() - 1 : damagedDisplayBox.lineIndex() };
    };

    auto leadingIndexForDisplayBox = *lastDisplayBoxIndex;
    if (damagedContent.layoutBox->isLineBreakBox() || damagedContent.layoutBox->isReplacedBox())
        return candidateLineIndex(leadingIndexForDisplayBox);

    if (is<InlineTextBox>(damagedContent.layoutBox)) {
        if (!damagedContent.offset)
            return candidateLineIndex(leadingIndexForDisplayBox);

        if (damagedContent.offset > displayBoxes[leadingIndexForDisplayBox].text().end()) {
            // Text inserted after the last rendered character (e.g. after white space trimmed or collapsed at the end of the line) starts on that character's line.
            if (damagedContent.type == DamagedContent::Type::Insertion)
                return candidateLineIndex(leadingIndexForDisplayBox);
            // Protect against text updater providing bogus damage offset (offset is _after_ the last display box here).
            // Let's just fallback to full invalidation.
            return { };
        }

        for (auto index = leadingIndexForDisplayBox; index > 0; --index) {
            auto& displayBox = displayBoxes[index];
            if (displayBox.isRootInlineBox() || (displayBox.isInlineBox() && !displayBox.isFirstForLayoutBox())) {
                // Multi line damage includes line leading root inline display boxes (and maybe line spanning inline boxes).
                continue;
            }
            if (&displayBoxes[index].layoutBox() != damagedContent.layoutBox.ptr()) {
                // We should always be able to find the damaged offset within this layout box.
                break;
            }
            ASSERT(displayBox.isTextOrSoftLineBreak());
            // Find out which display box has the damaged offset position.
            auto startOffset = displayBox.text().start();
            if (startOffset <= *damagedContent.offset) {
                // FIXME: Add support for leading inline box deletion too.
                return candidateLineIndex(index);
            }
            leadingIndexForDisplayBox = index;
        }
        // In some cases leading content does not produce a display box (collapsed whitespace), let's just use the first display box.
        ASSERT(leadingIndexForDisplayBox);
        return candidateLineIndex(leadingIndexForDisplayBox);
    }
    ASSERT_NOT_IMPLEMENTED_YET();
    return { };
}

static const InlineDisplay::Box* leadingContentDisplayForLineIndex(size_t lineIndex, const InlineDisplay::Boxes& displayBoxes)
{
    auto rootInlineBoxIndexOnLine = [&]() -> size_t {
        for (auto index = displayBoxes.size(); index--;) {
            auto& displayBox = displayBoxes[index];
            if (displayBox.lineIndex() == lineIndex && displayBox.isRootInlineBox())
                return index;
        }
        ASSERT_NOT_REACHED();
        return 0;
    };

    for (auto firstContentDisplayBoxIndex = rootInlineBoxIndexOnLine() + 1; firstContentDisplayBoxIndex < displayBoxes.size(); ++firstContentDisplayBoxIndex) {
        auto& displayBox = displayBoxes[firstContentDisplayBoxIndex];
        if (displayBox.isRootInlineBox())
            return nullptr;
        if (!displayBox.isNonRootInlineBox() || displayBox.isFirstForLayoutBox())
            return &displayBox;
    }
    return nullptr;
}

static std::optional<InlineItemPosition> inlineItemPositionForDisplayBox(const InlineDisplay::Box& displayBox, const InlineItemList& inlineItemList)
{
    ASSERT(!inlineItemList.isEmpty());

    auto lastInlineItemIndexForDisplayBox = [&]() -> std::optional<size_t> {
        for (size_t index = inlineItemList.size(); index--;) {
            if (&inlineItemList[index].layoutBox() == &displayBox.layoutBox() && !inlineItemList[index].isInlineBoxEnd())
                return index;
        }
        return { };
    }();

    if (!lastInlineItemIndexForDisplayBox)
        return { };

    // This is our last InlineItem associated with this layout box. Let's find out
    // which previous InlineItem is at the beginning of this display box.
    auto inlineItemIndex = *lastInlineItemIndexForDisplayBox;
    if (!displayBox.isTextOrSoftLineBreak())
        return InlineItemPosition { inlineItemIndex, 0 };
    // 1. A display box could consist of one or more InlineItems.
    // 2. A display box could start at any offset inside an InlineItem.
    auto startOffset = displayBox.text().start();
    while (true) {
        auto inlineTextItemRange = [&]() -> WTF::Range<unsigned> {
            if (auto* inlineTextItem = dynamicDowncast<InlineTextItem>(inlineItemList[inlineItemIndex]))
                return { inlineTextItem->start(), inlineTextItem->end() };
            if (auto* inlineSoftBreakItem = dynamicDowncast<InlineSoftLineBreakItem>(inlineItemList[inlineItemIndex])) {
                auto startPosition = inlineSoftBreakItem->position();
                return { startPosition, startPosition + 1 };
            }
            ASSERT_NOT_REACHED();
            return { };
        };
        auto textRange = inlineTextItemRange();
        if (textRange.begin() <= startOffset && textRange.end() > startOffset)
            return InlineItemPosition { inlineItemIndex, startOffset - textRange.begin() };
        if (!inlineItemIndex--)
            break;
    }
    return { };
}

static std::optional<InlineItemPosition> inlineItemPositionForDamagedContentPosition(const DamagedContent& damagedContent, InlineItemPosition candidatePosition, const InlineItemList& inlineItemList)
{
    ASSERT(candidatePosition.index < inlineItemList.size());
    if (!candidatePosition)
        return candidatePosition;
    if (!is<InlineTextBox>(damagedContent.layoutBox)) {
        ASSERT(!damagedContent.offset);
        return candidatePosition;
    }
    auto candidateInlineItem = inlineItemList[candidatePosition.index];
    if (&candidateInlineItem.layoutBox() != damagedContent.layoutBox.ptr() || !isAnyOf<InlineTextItem, InlineSoftLineBreakItem>(candidateInlineItem))
        return candidatePosition;
    if (!damagedContent.offset) {
        // When damage points to "after" the layout box, whatever InlineItem we found is surely before the damage.
        return candidatePosition;
    }

    auto startPosition = [&](auto& inlineItem) {
        auto* inlineTextItem = dynamicDowncast<InlineTextItem>(inlineItem);
        return inlineTextItem ? inlineTextItem->start() : downcast<InlineSoftLineBreakItem>(inlineItem).position();
    };

    auto contentOffset = startPosition(candidateInlineItem) + candidatePosition.offset;
    if (contentOffset < *damagedContent.offset) {
        // The damaged content is after the start of this inline item.
        return candidatePosition;
    }
    // When the inline item's entire content is being removed, we need to find the previous inline item that belongs to this damaged layout box.
    if (contentOffset == *damagedContent.offset && damagedContent.type != DamagedContent::Type::Removal)
        return candidatePosition;

    if (!contentOffset) {
        // There's no previous inline item that belongs to this damaged layout box. This can only happen on the first line (leading content
        // removal on subsequent lines damages the previous line), where inline items in front of this layout box don't produce display boxes
        // (e.g. <br style="position: absolute">). Let's start at the first inline item.
        return InlineItemPosition { };
    }

    // The damage offset is before the first display box we managed to find for this layout box.
    // Let's adjust the candidate position by moving it over to the damaged offset.
    for (auto index = candidatePosition.index; index--;) {
        auto& previousInlineItem = inlineItemList[index];
        if (&candidateInlineItem.layoutBox() != &previousInlineItem.layoutBox()) {
            // We should stay on the same layout box.
            ASSERT_NOT_REACHED();
            return { };
        }
        if (startPosition(previousInlineItem) <= *damagedContent.offset)
            return InlineItemPosition { index, { } };
    }
    return { };
}

NODELETE static bool isValidInlineItemPositionForLine(const InlineItemPosition& inlineItemPosition, size_t lineIndex)
{
    // It's clearly not correct when starting position is 0 while the damaged line is not the first one.
    if (!inlineItemPosition && lineIndex)
        return false;
    // FIXME: Consider checking for the case when we are on the first line with a non-zero inlineItemPosition.
    return true;
}

static std::optional<InlineItemPosition> leadingInlineItemPositionOnLastLine(const InlineItemList& inlineItemList, const InlineDisplay::Boxes& displayBoxes)
{
    ASSERT(!displayBoxes.isEmpty());
    auto lastLineIndex = displayBoxes.last().lineIndex();
    auto leadingContentDisplayBoxOnInvalidatedLine = leadingContentDisplayForLineIndex(lastLineIndex, displayBoxes);
    if (!leadingContentDisplayBoxOnInvalidatedLine)
        return { };

    auto inlineItemPositionForLeadingDisplayBox = inlineItemPositionForDisplayBox(*leadingContentDisplayBoxOnInvalidatedLine, inlineItemList);
    if (!inlineItemPositionForLeadingDisplayBox)
        return { };

    if (!isValidInlineItemPositionForLine(*inlineItemPositionForLeadingDisplayBox, lastLineIndex)) {
        ASSERT_NOT_REACHED();
        return { };
    }

    return InlineItemPosition { *inlineItemPositionForLeadingDisplayBox };
}

struct InvalidatedLine {
    size_t index { 0 };
    InlineItemPosition leadingInlineItemPosition { };
    size_t damagedLineIndex { 0 };
};
static std::optional<InvalidatedLine> invalidatedLineByDamagedBox(const DamagedContent& damagedContent, const InlineItemList& inlineItemList, const InlineDisplay::Boxes& displayBoxes)
{
    ASSERT(!displayBoxes.isEmpty());
    // 1. Find the root inline box based on the damaged layout box (this is our damaged line)
    // 2. Find the first content display box on this damaged line
    // 3. Find the associated InlineItem with partial text offset if applicable
    auto damagedLine = damagedLineIndex(damagedContent, displayBoxes);
    if (!damagedLine)
        return { };

    // We can't be sure whether a newly inserted content introduces a new breaking opportunity, so let's just initiate layout from the previous line.
    auto lineToInvalidate = damagedContent.type == DamagedContent::Type::Removal ? *damagedLine : !*damagedLine ? 0 : *damagedLine - 1;
    auto leadingContentDisplayBoxOnInvalidatedLine = leadingContentDisplayForLineIndex(lineToInvalidate, displayBoxes);
    if (!leadingContentDisplayBoxOnInvalidatedLine) {
        // This is a completely empty line (e.g. <div><span> </span></div> where the whitespace is collapsed).
        return { };
    }
    if (auto inlineItemPositionForLeadingDisplayBox = inlineItemPositionForDisplayBox(*leadingContentDisplayBoxOnInvalidatedLine, inlineItemList)) {
        if (!isValidInlineItemPositionForLine(*inlineItemPositionForLeadingDisplayBox, lineToInvalidate)) {
            ASSERT_NOT_REACHED();
            return { };
        }
        // In some rare cases, the leading display box's inline item position is after the actual damage (e.g. when collapsed leading content is removed).
        if (auto adjustedPosition = inlineItemPositionForDamagedContentPosition(damagedContent, *inlineItemPositionForLeadingDisplayBox, inlineItemList))
            return InvalidatedLine { lineToInvalidate, *adjustedPosition, *damagedLine };
    }
    return { };
}

NODELETE static bool startsAtRemovedBox(const InvalidatedLine& invalidatedLine, const Box& removedBox, const InlineItemList& inlineItemList)
{
    // Partial inline item building starts at the leading inline item's layout box, so that box has to stay in the tree.
    auto& startPosition = invalidatedLine.leadingInlineItemPosition;
    return startPosition && &inlineItemList[startPosition.index].layoutBox() == &removedBox;
}

static InlineDamage::TrailingContentList trailingContentAfterDamagedLine(size_t damagedLineIndex, const InlineDisplay::Content& displayContent)
{
    auto trailingContentList = InlineDamage::TrailingContentList { };
    auto& lines = displayContent.lines;
    auto& boxes = displayContent.boxes;
    for (size_t lineIndex = damagedLineIndex + 1; lineIndex < lines.size(); ++lineIndex) {
        auto lastDisplayBoxIndexForLine = lines[lineIndex].firstBoxIndex() + lines[lineIndex].boxCount() - 1;
        if (lastDisplayBoxIndexForLine >= boxes.size()) {
            ASSERT_NOT_REACHED();
            return { };
        }
        trailingContentList.append({ boxes[lastDisplayBoxIndexForLine], lines[lineIndex].lineBoxLogicalRect() });
    }
    return trailingContentList;
}

bool InlineInvalidation::updateInlineDamage(const InvalidatedLine& invalidatedLine, InlineDamage::Reason reason, LayoutUnit pageTopAdjustment)
{
    auto isValidDamage = [&] {
        // Check for consistency.
        if (!invalidatedLine.leadingInlineItemPosition) {
            // We have to start at the first line if damage points to the leading inline item.
            return !invalidatedLine.index;
        }
        return true;
    };
    if (!isValidDamage()) {
        ASSERT_NOT_REACHED();
        m_inlineDamage.resetLayoutPosition();
        return false;
    }

    auto precedingLineHasBlockLevelBox = [&] {
        for (size_t index = 0; index < invalidatedLine.index; ++index) {
            if (m_displayContent.lines[index].hasBlockLevelBox())
                return true;
        }
        return false;
    };
    if (precedingLineHasBlockLevelBox()) {
        m_inlineDamage.resetLayoutPosition();
        return false;
    }

    auto partialContentTop = LayoutUnit { invalidatedLine.index ? m_displayContent.lines[invalidatedLine.index - 1].lineBoxLogicalRect().maxY() : 0 } + pageTopAdjustment;

    auto layoutStartPosition = InlineDamage::LayoutPosition {
        invalidatedLine.index,
        invalidatedLine.leadingInlineItemPosition,
        partialContentTop
    };

    m_inlineDamage.setDamageReason(reason);
    m_inlineDamage.setLayoutStartPosition(WTF::move(layoutStartPosition));

    // The previous layout has no lines for appended content, and a pagination restart removes the floats of every line
    // from the restart line on (removeFloatsPlacedByLines), so partial layout has to run to the end.
    if (!m_inlineDamage.reasons().containsAny({ InlineDamage::Reason::Append, InlineDamage::Reason::Pagination }))
        m_inlineDamage.setTrailingContentList(trailingContentAfterDamagedLine(invalidatedLine.damagedLineIndex, m_displayContent));
    return true;
}

NODELETE static bool isSupportedContent(const Box& layoutBox)
{
    return is<InlineTextBox>(layoutBox) || layoutBox.isLineBreakBox() || layoutBox.isReplacedBox() || layoutBox.isInlineBox();
}

bool InlineInvalidation::setFullLayoutIfNeeded(const Box& layoutBox)
{
    if (!isSupportedContent(layoutBox)) {
        ASSERT_NOT_REACHED();
        m_inlineDamage.resetLayoutPosition();
        return true;
    }

    if (displayBoxes().isEmpty()) {
        ASSERT_NOT_REACHED();
        m_inlineDamage.resetLayoutPosition();
        return true;
    }

    if (m_inlineItemList.isEmpty()) {
        // We must be under memory pressure.
        m_inlineDamage.resetLayoutPosition();
        return true;
    }

    if (m_inlineDamage.reasons().contains(InlineDamage::Reason::StyleChange)) {
        m_inlineDamage.resetLayoutPosition();
        return true;
    }

    return false;
}

static size_t lastLineIndexWithContentOf(const Box& layoutBox, const InlineDisplay::Boxes& displayBoxes)
{
    for (auto& displayBox : displayBoxes | std::views::reverse) {
        if (&displayBox.layoutBox() == &layoutBox)
            return displayBox.lineIndex();
    }
    return 0;
}

bool InlineInvalidation::textInserted(const InlineTextBox& newOrDamagedInlineTextBox, std::optional<size_t> offset)
{
    m_inlineDamage.setInlineItemListDirty();

    if (setFullLayoutIfNeeded(newOrDamagedInlineTextBox))
        return false;

    auto& displayBoxes = this->displayBoxes();
    auto invalidatedLine = std::optional<InvalidatedLine> { };
    auto damageReason = offset ? InlineDamage::Reason::ContentChange : newOrDamagedInlineTextBox.nextInFlowSibling() ? InlineDamage::Reason::Insert : InlineDamage::Reason::Append;
    switch (damageReason) {
    case InlineDamage::Reason::ContentChange:
        // Existing text box got modified. Dirty all the way up to the damaged position's line.
        invalidatedLine = invalidatedLineByDamagedBox({ newOrDamagedInlineTextBox, *offset }, m_inlineItemList, displayBoxes);
        // The content after the change moved within the text box, so a line that ends in the text box may look the same as before.
        if (invalidatedLine)
            invalidatedLine->damagedLineIndex = std::max(invalidatedLine->damagedLineIndex, lastLineIndexWithContentOf(newOrDamagedInlineTextBox, displayBoxes));
        break;
    case InlineDamage::Reason::Append:
        // New text box got appended. Let's dirty the last line.
        if (auto leadingInlineItemPosition = leadingInlineItemPositionOnLastLine(m_inlineItemList, displayBoxes)) {
            auto lastLineIndex = displayBoxes.last().lineIndex();
            invalidatedLine = InvalidatedLine { lastLineIndex, *leadingInlineItemPosition, lastLineIndex };
        }
        break;
    case InlineDamage::Reason::Insert: {
        invalidatedLine = InvalidatedLine { };
        // New text box got inserted. Let's damage existing content starting from the previous sibling.
        if (CheckedPtr previousSibling = newOrDamagedInlineTextBox.previousInFlowSibling())
            invalidatedLine = invalidatedLineByDamagedBox({ *previousSibling }, m_inlineItemList, displayBoxes);
        break;
        }
    default:
        ASSERT_NOT_REACHED();
        break;
    }

    if (invalidatedLine)
        return updateInlineDamage(*invalidatedLine, damageReason);

    m_inlineDamage.resetLayoutPosition();
    return false;
}

bool InlineInvalidation::textWillBeRemoved(const InlineTextBox& damagedInlineTextBox, std::optional<size_t> offset)
{
    m_inlineDamage.setInlineItemListDirty();

    if (setFullLayoutIfNeeded(damagedInlineTextBox))
        return false;

    auto invalidatedLine = invalidatedLineByDamagedBox({ damagedInlineTextBox, offset.value_or(0), DamagedContent::Type::Removal }, m_inlineItemList, displayBoxes());
    // No offset means the text box itself is removed from the tree.
    if (invalidatedLine && (offset || !startsAtRemovedBox(*invalidatedLine, damagedInlineTextBox, m_inlineItemList))) {
        // The content after the removed text moved within the text box, so a line that ends in the text box may look the same as before.
        invalidatedLine->damagedLineIndex = std::max(invalidatedLine->damagedLineIndex, lastLineIndexWithContentOf(damagedInlineTextBox, displayBoxes()));
        return updateInlineDamage(*invalidatedLine, InlineDamage::Reason::Remove);
    }

    m_inlineDamage.resetLayoutPosition();
    return false;
}

bool InlineInvalidation::inlineLevelBoxInserted(const Box& layoutBox)
{
    m_inlineDamage.setInlineItemListDirty();

    if (setFullLayoutIfNeeded(layoutBox))
        return false;

    auto& displayBoxes = this->displayBoxes();
    auto invalidatedLine = std::optional<InvalidatedLine> { };
    if (!layoutBox.nextInFlowSibling()) {
        // New box got appended. Let's dirty the last line.
        if (m_inlineDamage.reasons() == InlineDamage::Reason::Append) {
            // Series of append operations always produces the same damage position.
            return m_inlineDamage.layoutStartPosition().has_value();
        }
        ASSERT(!m_inlineDamage.reasons());
        if (auto leadingInlineItemPosition = leadingInlineItemPositionOnLastLine(m_inlineItemList, displayBoxes)) {
            auto lastLineIndex = displayBoxes.last().lineIndex();
            invalidatedLine = InvalidatedLine { lastLineIndex, *leadingInlineItemPosition, lastLineIndex };
        }
    } else {
        invalidatedLine = InvalidatedLine { };
        // New box got inserted. Let's damage existing content starting from the previous sibling.
        if (CheckedPtr previousSibling = layoutBox.previousInFlowSibling())
            invalidatedLine = invalidatedLineByDamagedBox({ *previousSibling }, m_inlineItemList, displayBoxes);
    }
    if (invalidatedLine)
        return updateInlineDamage(*invalidatedLine, !layoutBox.nextInFlowSibling() ? InlineDamage::Reason::Append : InlineDamage::Reason::Insert);

    m_inlineDamage.resetLayoutPosition();
    return false;
}

bool InlineInvalidation::inlineLevelBoxWillBeRemoved(const Box& layoutBox)
{
    m_inlineDamage.setInlineItemListDirty();

    if (setFullLayoutIfNeeded(layoutBox))
        return false;

    auto invalidatedLine = invalidatedLineByDamagedBox({ layoutBox, { }, DamagedContent::Type::Removal }, m_inlineItemList, displayBoxes());
    if (invalidatedLine && !startsAtRemovedBox(*invalidatedLine, layoutBox, m_inlineItemList))
        return updateInlineDamage(*invalidatedLine, InlineDamage::Reason::Remove);

    m_inlineDamage.resetLayoutPosition();
    return false;
}

bool InlineInvalidation::restartForPagination(size_t lineIndex, LayoutUnit pageTopAdjustment)
{
    auto leadingContentDisplayBoxOnDamagedLine = leadingContentDisplayForLineIndex(lineIndex, displayBoxes());
    if (!leadingContentDisplayBoxOnDamagedLine)
        return false;
    auto inlineItemPositionForLeadingDisplayBox = inlineItemPositionForDisplayBox(*leadingContentDisplayBoxOnDamagedLine, m_inlineItemList);
    if (!inlineItemPositionForLeadingDisplayBox || !*inlineItemPositionForLeadingDisplayBox)
        return false;

    return updateInlineDamage({ lineIndex, *inlineItemPositionForLeadingDisplayBox, lineIndex }, InlineDamage::Reason::Pagination, pageTopAdjustment);
}

void InlineInvalidation::resetInlineDamage(InlineDamage& inlineDamage)
{
    inlineDamage.setInlineItemListDirty();
    inlineDamage.resetLayoutPosition();
}

void InlineInvalidation::inlineItemListWillChange(InlineDamage& inlineDamage)
{
    inlineDamage.setInlineItemListDirty();
}

bool InlineInvalidation::isSafeToRemoveWithoutFullInvalidation(const Box& layoutBox)
{
    // Intrinsic width computation may have built state for content that was never laid out. For text and line breaks
    // that is only inline items. Anything else (floats, list markers, nested inline layout) may have left more behind.
    return is<InlineTextBox>(layoutBox) || layoutBox.isLineBreakBox();
}

}
