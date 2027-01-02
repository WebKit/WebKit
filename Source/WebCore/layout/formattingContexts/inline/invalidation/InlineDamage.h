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

    // How a line ended in the previous layout. Partial layout stops at a line that ends the same way.
    struct TrailingContent {
        InlineDisplay::Box displayBox;
        FloatRect lineBoxLogicalRect;
    };
    using TrailingContentList = Vector<TrailingContent>;
    std::optional<TrailingContent> trailingContentForLine(size_t lineIndex) const;

    bool isInlineItemListDirty() const { return m_isInlineItemListDirty; }
    void setInlineItemListClean() { m_isInlineItemListDirty = false; }

    // Removing laid out content truncates the display content at the damaged line. The next layout appends the new lines.
    void setDisplayContentTruncated(const FloatRect& truncatedContentInkOverflow);
    bool hasTruncatedDisplayContent() const { return m_hasTruncatedDisplayContent; }
    FloatRect truncatedContentInkOverflow() const { return m_truncatedContentInkOverflow; }

    bool hasTrailingContent() const { return !m_trailingContentList.isEmpty(); }
    // The number of display boxes on the lines before the layout start position, for partial layout to estimate the size of its result.
    void setPrecedingDisplayBoxCount(size_t precedingDisplayBoxCount) { m_precedingDisplayBoxCount = precedingDisplayBoxCount; }
    size_t precedingDisplayBoxCount() const { return m_precedingDisplayBoxCount; }

private:
    friend class InlineInvalidation;

    void setDamageReason(Reason reason) { m_damageReasons.add(reason); }
    void setLayoutStartPosition(LayoutPosition position) { m_layoutStartPosition = position; }
    void resetLayoutPosition();
    void setTrailingContentList(TrailingContentList&& trailingContentList) { m_trailingContentList = WTF::move(trailingContentList); }
    void setInlineItemListDirty() { m_isInlineItemListDirty = true; }

    EnumSet<Reason> m_damageReasons;
    bool m_isInlineItemListDirty { false };
    bool m_hasTruncatedDisplayContent { false };
    std::optional<LayoutPosition> m_layoutStartPosition;
    TrailingContentList m_trailingContentList;
    size_t m_precedingDisplayBoxCount { 0 };
    FloatRect m_truncatedContentInkOverflow;
};

inline std::optional<InlineDamage::TrailingContent> InlineDamage::trailingContentForLine(size_t lineIndex) const
{
    if (m_trailingContentList.isEmpty()) {
        // Couldn't compute trailing positions for damaged lines.
        return { };
    }
    auto firstLineIndex = m_trailingContentList.first().displayBox.lineIndex();
    if (lineIndex < firstLineIndex) {
        // Lines up to the damaged line never match their previous layout.
        return { };
    }
    auto relativeLineIndex = lineIndex - firstLineIndex;
    if (relativeLineIndex >= m_trailingContentList.size()) {
        // At the time of the damage, we didn't have this line yet -e.g content insert at a new line.
        return { };
    }
    return { m_trailingContentList[relativeLineIndex] };
}

inline void InlineDamage::setDisplayContentTruncated(const FloatRect& truncatedContentInkOverflow)
{
    m_hasTruncatedDisplayContent = true;
    m_truncatedContentInkOverflow.unite(truncatedContentInkOverflow);
    // The lines these would be compared against are gone.
    m_trailingContentList.clear();
}

inline void InlineDamage::resetLayoutPosition()
{
    m_layoutStartPosition = { };
    m_trailingContentList.clear();
    m_precedingDisplayBoxCount = 0;
    // Never reset m_hasTruncatedDisplayContent. The display content stays truncated until the next layout.
}

}
