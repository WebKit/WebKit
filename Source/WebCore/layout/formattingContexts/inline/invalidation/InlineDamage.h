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

#pragma once

#include <WebCore/FloatRect.h>
#include <WebCore/InlineDisplayContent.h>
#include <WebCore/InlineLineTypes.h>
#include <wtf/EnumSet.h>

namespace WebCore::Layout {

class Box;
class InlineInvalidation;

class InlineDamage {
    WTF_MAKE_TZONE_ALLOCATED(InlineDamage);
public:
    InlineDamage() = default;

    enum class Reason : uint8_t {
        Append,
        Insert,
        Remove,
        ContentChange,
        StyleChange,
        Pagination,
    };
    EnumSet<Reason> reasons() const { return m_damageReasons; }

    // FIXME: Add support for damage range with multiple, different damage types.
    struct LayoutPosition {
        size_t lineIndex { 0 };
        InlineItemPosition inlineItemPosition { };
        LayoutUnit partialContentTop;
    };
    std::optional<LayoutPosition> layoutStartPosition() const { return m_layoutStartPosition; }

    using TrailingDisplayBoxList = Vector<InlineDisplay::Box>;
    std::optional<InlineDisplay::Box> trailingContentForLine(size_t lineIndex) const;

    bool isInlineItemListDirty() const { return m_isInlineItemListDirty; }
    void setInlineItemListClean() { m_isInlineItemListDirty = false; }

    // Removing laid out content truncates the display content at the damaged line. The next layout appends the new lines.
    void setDisplayContentTruncated(const FloatRect& truncatedContentInkOverflow);
    bool hasTruncatedDisplayContent() const { return m_hasTruncatedDisplayContent; }
    FloatRect truncatedContentInkOverflow() const { return m_truncatedContentInkOverflow; }

    bool hasTrailingDisplayBoxes() const { return !m_trailingDisplayBoxes.isEmpty(); }
    // The number of display boxes on the lines before the layout start position, for partial layout to estimate the size of its result.
    void setPrecedingDisplayBoxCount(size_t precedingDisplayBoxCount) { m_precedingDisplayBoxCount = precedingDisplayBoxCount; }
    size_t precedingDisplayBoxCount() const { return m_precedingDisplayBoxCount; }
    // The number of lines in a row that end with a hyphen right before the layout start position, for hyphenate-limit-lines.
    void setPrecedingHyphenatedLineCount(size_t precedingHyphenatedLineCount) { m_precedingHyphenatedLineCount = precedingHyphenatedLineCount; }
    size_t precedingHyphenatedLineCount() const { return m_precedingHyphenatedLineCount; }
    // Whether the line right before the layout start position ends a paragraph, for text-indent each-line.
    void setPreviousLineEndsParagraph(bool previousLineEndsParagraph) { m_previousLineEndsParagraph = previousLineEndsParagraph; }
    bool previousLineEndsParagraph() const { return m_previousLineEndsParagraph; }

private:
    friend class InlineInvalidation;

    void setDamageReason(Reason reason) { m_damageReasons.add(reason); }
    void setLayoutStartPosition(LayoutPosition position) { m_layoutStartPosition = position; }
    void resetLayoutPosition();
    void setTrailingDisplayBoxes(TrailingDisplayBoxList&& trailingDisplayBoxes) { m_trailingDisplayBoxes = WTF::move(trailingDisplayBoxes); }
    void setInlineItemListDirty() { m_isInlineItemListDirty = true; }

    EnumSet<Reason> m_damageReasons;
    bool m_isInlineItemListDirty { false };
    bool m_hasTruncatedDisplayContent { false };
    std::optional<LayoutPosition> m_layoutStartPosition;
    TrailingDisplayBoxList m_trailingDisplayBoxes;
    size_t m_precedingDisplayBoxCount { 0 };
    size_t m_precedingHyphenatedLineCount { 0 };
    bool m_previousLineEndsParagraph { false };
    FloatRect m_truncatedContentInkOverflow;
};

inline std::optional<InlineDisplay::Box> InlineDamage::trailingContentForLine(size_t lineIndex) const
{
    if (m_trailingDisplayBoxes.isEmpty()) {
        // Couldn't compute trailing positions for damaged lines.
        return { };
    }
    if (!layoutStartPosition() || layoutStartPosition()->lineIndex > lineIndex) {
        ASSERT_NOT_REACHED();
        return { };
    }
    auto relativeLineIndex = lineIndex - layoutStartPosition()->lineIndex;
    if (relativeLineIndex >= m_trailingDisplayBoxes.size()) {
        // At the time of the damage, we didn't have this line yet -e.g content insert at a new line.
        return { };
    }
    return { m_trailingDisplayBoxes[relativeLineIndex] };
}

inline void InlineDamage::setDisplayContentTruncated(const FloatRect& truncatedContentInkOverflow)
{
    m_hasTruncatedDisplayContent = true;
    m_truncatedContentInkOverflow.unite(truncatedContentInkOverflow);
    // The lines these would be compared against are gone.
    m_trailingDisplayBoxes.clear();
}

inline void InlineDamage::resetLayoutPosition()
{
    m_layoutStartPosition = { };
    m_trailingDisplayBoxes.clear();
    m_precedingDisplayBoxCount = 0;
    m_precedingHyphenatedLineCount = 0;
    m_previousLineEndsParagraph = false;
    // Never reset m_hasTruncatedDisplayContent. The display content stays truncated until the next layout.
}

}
