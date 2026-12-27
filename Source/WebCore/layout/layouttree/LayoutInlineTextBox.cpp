/*
 * Copyright (C) 2020-2026 Apple Inc. All rights reserved.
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
#include "LayoutInlineTextBox.h"

#include "RenderStyleConstants.h"
#include "StyleComputedStyle.h"
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>

namespace WebCore::Layout {

// Combined text is rare.
static HashMap<const InlineTextBox*, std::unique_ptr<InlineTextBox::CombinedText>>& combinedTextMap()
{
    static NeverDestroyed<HashMap<const InlineTextBox*, std::unique_ptr<InlineTextBox::CombinedText>>> map;
    return map;
}

static_assert(std::to_underlying(InlineTextBox::ContentCharacteristic::HighestEnumValue) < 2, "Content characteristics must fit in Box::m_textContentCharacteristics");
static_assert(TextAnalysis::bitCount <= 4, "Text analysis must fit in Box::m_textAnalysis");
static_assert(std::to_underlying(SynthesizedGlyph::PickerDown) + 1 < 4, "Content glyph must fit in Box::m_textContentGlyph");

InlineTextBox::InlineTextBox(const Style::ComputedStyle& style, std::optional<SynthesizedGlyph> contentGlyph)
    : Box(style, { NodeType::Text, IsAnonymous::Yes, FormControlKind::None }, Box::InlineTextBoxFlag)
{
    m_textContentGlyph = contentGlyph ? std::to_underlying(*contentGlyph) + 1 : 0;
}

InlineTextBox::~InlineTextBox()
{
    if (m_isCombinedText)
        combinedTextMap().remove(this);
}

const InlineTextBox::CombinedText& InlineTextBox::combinedText() const
{
    ASSERT(m_isCombinedText);
    return *combinedTextMap().get(this);
}

void InlineTextBox::setCombinedText(std::unique_ptr<CombinedText>&& combinedText)
{
    if (combinedText) {
        m_isCombinedText = true;
        combinedTextMap().set(this, WTF::move(combinedText));
        return;
    }
    if (!m_isCombinedText)
        return;
    m_isCombinedText = false;
    combinedTextMap().remove(this);
}

}
