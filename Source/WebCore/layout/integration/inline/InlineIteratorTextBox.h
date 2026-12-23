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

#pragma once

#include <WebCore/InlineIteratorBox.h>
#include <WebCore/RenderText.h>
#include <WebCore/TextRun.h>

namespace WebCore::InlineIterator {

class TextBoxIterator;

enum class TextRunMode { Painting, Editing };

class TextBox : public Box {
public:
    TextBox(const LayoutIntegration::InlineContent&, size_t boxIndex);

    bool hasHyphen() const;
    StringView originalText() const;

    unsigned start() const;
    unsigned end() const;
    unsigned length() const;

    TextBoxSelectableRange selectableRange() const;
    // The part of truncated text (see text-overflow) that is hidden.
    std::optional<TextBoxSelectableRange> hiddenRange() const;

    NODELETE const FontCascade& fontCascade() const;

    TextRun textRun(TextRunMode = TextRunMode::Painting) const;

    // The content that is visible, with the run, the selectable range and the rect that measure it together: all of it,
    // or only the visible part of truncated text (see text-overflow). In editing mode, the run leaves out the hyphen.
    struct VisibleContent {
        TextRun textRun;
        TextBoxSelectableRange selectableRange;
        FloatRect logicalRect; // Ignoring inline direction, like logicalRectIgnoringInlineDirection().
    };
    VisibleContent visibleContent(TextRunMode = TextRunMode::Painting) const;

    const RenderText& renderer() const { return downcast<RenderText>(Box::renderer()); }

    // This returns the next text box generated for the same RenderText/Layout::InlineTextBox.
    NODELETE TextBoxIterator nextTextBox() const;
};

// Text boxes generated for one RenderText, in display order.
class TextBoxIterator : public BasicBoxIterator<TextBoxIterator, TextBox, BoxFilter::SameLayoutBox> {
public:
    using BasicBoxIterator::BasicBoxIterator;

    TextBoxIterator& traverseNextTextBox() { return ++*this; }
};

using TextBoxRange = BoxRange<TextBoxIterator>;

TextBoxIterator lineLeftmostTextBoxFor(const RenderText&);
TextBox textBoxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);
TextBox textBoxFor(const LayoutIntegration::InlineContent&, size_t boxIndex);

TextBoxRange textBoxesFor(const RenderText&);

inline TextBox::TextBox(const LayoutIntegration::InlineContent& inlineContent, size_t boxIndex)
    : Box(inlineContent, boxIndex)
{
}

inline bool TextBox::hasHyphen() const
{
    return displayBox().text().hasHyphen();
}

inline StringView TextBox::originalText() const
{
    return displayBox().text().originalContent();
}

inline unsigned TextBox::start() const
{
    return displayBox().text().start();
}

inline unsigned TextBox::end() const
{
    return displayBox().text().end();
}

inline unsigned TextBox::length() const
{
    return displayBox().text().length();
}

inline TextBoxSelectableRange TextBox::selectableRange() const
{
    auto& box = displayBox();
    auto& textContent = box.text();
    // Truncated text is rendered (and selected) as its visible part, without the hyphen, which is at the end of the content.
    if (textContent.isPartiallyVisible())
        return { start() + static_cast<unsigned>(textContent.visibleContentStart()), static_cast<unsigned>(textContent.visibleContentLength()) };
    auto extraTrailingLength = [&] -> unsigned {
        if (textContent.hasHyphen())
            return protect(box.style())->hyphenString().length();
        return 0;
    };
    return {
        start(),
        length(),
        extraTrailingLength(),
        box.isLineBreak()
    };
}

inline std::optional<TextBoxSelectableRange> TextBox::hiddenRange() const
{
    auto& textContent = displayBox().text();
    if (!textContent.isPartiallyVisible())
        return { };
    auto hiddenLength = length() - static_cast<unsigned>(textContent.visibleContentLength());
    if (textContent.visibleContentStart())
        return TextBoxSelectableRange { start(), hiddenLength };
    return TextBoxSelectableRange { end() - hiddenLength, hiddenLength };
}

}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::InlineIterator::TextBox)
static bool isType(const WebCore::InlineIterator::Box& box) { return box.isText(); }
SPECIALIZE_TYPE_TRAITS_END()

