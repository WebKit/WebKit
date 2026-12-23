/*
 * Copyright (C) 2019-2021 Apple Inc. All rights reserved.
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
#include "InlineIteratorTextBox.h"

#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorLineBox.h"
#include "LayoutIntegrationLineLayout.h"
#include "RenderBoxInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleTabSize.h"

namespace WebCore::InlineIterator {

static_assert(std::ranges::bidirectional_range<TextBoxRange> && std::ranges::common_range<TextBoxRange> && std::ranges::view<TextBoxRange> && std::ranges::borrowed_range<TextBoxRange>);

TextRun TextBox::textRun(TextRunMode mode) const
{
    CheckedRef style = displayBox().style();
    auto expansion = displayBox().expansion();
    auto logicalLeft = [&] {
        // Offset from the formatting context's content box, with the text-align offset removed.
        // text-align shifts the root inline box within the line (contentLogicalLeft), but tab stops
        // are measured from the containing block's content box edge regardless of alignment.
        //
        //   containing block's content box
        //   |                                                  |
        //   |               text-align: center                 |
        //   |               |<- content ->|                    |
        //   |               |X         X  |                    |
        //   |                                                  |
        //   logicalLeft = 0 (not the visual position)
        CheckedRef root = formattingContextRoot();
        auto positionRelativeToContentBox = [&] {
            if (style->writingMode().isBidiLTR())
                return blockStartRelativePhysicalRect().x() - root->borderAndPaddingStart();
            return root->contentBoxWidth() - blockStartRelativePhysicalRect().maxX();
        }();
        return positionRelativeToContentBox - line().contentLogicalLeft();
    };
    return TextRun { mode == TextRunMode::Editing ? originalText() : displayBox().text().renderedContent(), {
        .direction = direction(),
        .directionalOverride = style->rtlOrdering() == Order::Visual,
        .characterScanForCodePath = isText() && !renderer().canUseSimpleFontCodePath(),
        .spacing = {
            .xPos = logicalLeft(),
            .tabSize = style->collapseWhiteSpace() ? std::nullopt : std::make_optional(Style::toPlatform(style->tabSize(), style->usedZoomForLength())),
            .expansion = expansion.horizontalExpansion,
            .expansionBehavior = expansion.behavior,
        },
    } };
}

auto TextBox::visibleContent(TextRunMode mode) const -> VisibleContent
{
    auto& textContent = displayBox().text();
    auto logicalRect = logicalRectIgnoringInlineDirection();
    if (!textContent.isPartiallyVisible())
        return { textRun(mode), selectableRange(), logicalRect };

    // The visible part of truncated text, which has no hyphen, is at the line-start edge of the box (see InlineDisplayLineBuilder's truncateOverflowingDisplayBoxes()).
    // The line starts at the bottom in left-to-right sideways-lr.
    auto visibleWidth = textContent.visibleContentWidth();
    if (line().isLeftToRightInlineDirection() != writingMode().isLogicalLeftLineLeft())
        logicalRect.shiftXEdgeTo(logicalRect.maxX() - visibleWidth);
    logicalRect.setWidth(visibleWidth);
    return { textRun(TextRunMode::Painting), selectableRange(), logicalRect };
}

TextBoxIterator TextBox::nextTextBox() const
{
    return std::ranges::next(TextBoxIterator { *this });
}

const FontCascade& TextBox::fontCascade() const
{
    if (auto& inlineTextBox = downcast<Layout::InlineTextBox>(displayBox().layoutBox()); inlineTextBox.isCombined())
        return inlineTextBox.combinedText().font;

    return style()->fontCascade();
}

TextBoxIterator lineLeftmostTextBoxFor(const RenderText& text)
{
    if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(text))
        return lineLayout->textBoxesFor(text);

    // During teardown we may hit this codepath _after_ the display content is destroyed (e.g. calling repaint on RenderText).
    return { };
}

TextBox textBoxFor(const LayoutIntegration::InlineContent& content, const InlineDisplay::Box& box)
{
    return textBoxFor(content, content.indexForBox(box));
}

TextBox textBoxFor(const LayoutIntegration::InlineContent& content, size_t boxIndex)
{
    ASSERT(content.displayContent().boxes[boxIndex].isTextOrSoftLineBreak());
    return { content, boxIndex };
}

TextBoxRange textBoxesFor(const RenderText& text)
{
    return { lineLeftmostTextBoxFor(text) };
}

}
