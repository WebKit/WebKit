/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#include "InlineFormattingConstraints.h"
#include "InlineFormattingUtils.h"
#include "IntrinsicWidthHandler.h"
#include <WebCore/InlineDisplayContent.h>
#include <WebCore/InlineLayoutState.h>
#include <WebCore/InlineQuirks.h>
#include <WebCore/LayoutIntegrationUtils.h>
#include <WebCore/LayoutState.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore::Layout {

class InlineDamage;
class InlineContentCache;
class LineBox;

struct InlineLayoutResult {
    InlineDisplay::Content displayContent;
    enum class Range : uint8_t {
        Full, // Display content represents the complete inline content -result of full layout
        FromBreak, // Display content continues the display content of the fragmentainers before, from the line a break token starts at
        FullFromDamage, // Display content represents part of the inline content starting from damaged line until the end of inline content -result of partial layout with continuous damage all the way to the end of the inline content
        PartialFromDamage // Display content represents part of the inline content starting from damaged line until damage stops -result of partial layout with damage that does not cover the entire inline content
    };
    Range range { Range::Full };
    // The display content is the line built while computing the maximum intrinsic width (see createDisplayContentForLineFromCachedContent).
    bool isFromMaximumIntrinsicWidthLine { false };
    struct LineClamp {
        bool didDiscardContent { false };
        bool contentFitsWithinMaximumLines { false }; // Without the (eagerly placed) block ellipsis, this inline content would fit within max-lines lines.
    };
    LineClamp lineClamp;
    // The content continues in the next fragmentainer from here.
    std::optional<InlineBreakToken> breakToken;
    // The out-of-flow boxes whose static position is on a line of the display content (InlineDisplayContentBuilder::setGeometryForOutOfFlowBoxes),
    // and the index of that line, which a fragmentainer may move them with.
    struct OutOfFlowBoxLine {
        CheckedRef<const Box> box;
        size_t lineIndex { 0 };
    };
    Vector<OutOfFlowBoxLine> outOfFlowBoxLines;

    WTF_MAKE_TZONE_ALLOCATED(InlineLayoutResult);
};

// This class implements the layout logic for inline formatting context.
// https://www.w3.org/TR/CSS22/visuren.html#inline-formatting
class InlineFormattingContext {
    WTF_MAKE_TZONE_ALLOCATED(InlineFormattingContext);
public:
    InlineFormattingContext(const ElementBox& formattingContextRoot, LayoutState&, const BlockLayoutState& parentBlockLayoutState, PlacedFloats&);
    // The block formatting context the content is in lays out the block-level boxes in it, and adds them to the result it is building.
    InlineFormattingContext(const ElementBox& formattingContextRoot, LayoutState&, const BlockLayoutState& parentBlockLayoutState, PlacedFloats&, BlockFormattingContext&, BlockLayoutResult&);

    // Nullptr signals that there was no actual inline content to lay out and no lines were generated.
    // From where the content stopped in the fragmentainer before, when there is a break token.
    std::unique_ptr<InlineLayoutResult> layout(const ConstraintsForInlineContent&, InlineDamage* = nullptr, const InlineBreakToken* = nullptr);

    std::pair<LayoutUnit, LayoutUnit> minimumMaximumContentSize(InlineDamage* = nullptr);
    LayoutUnit minimumContentSize(InlineDamage* = nullptr);
    LayoutUnit maximumContentSize(InlineDamage* = nullptr);

    const ElementBox& root() const { return m_rootBlockContainer; }
    const InlineFormattingUtils& formattingUtils() const LIFETIME_BOUND { return m_inlineFormattingUtils; }
    const InlineQuirks& quirks() const LIFETIME_BOUND { return m_inlineQuirks; }
    const FloatingContext& floatingContext() const LIFETIME_BOUND { return m_floatingContext; }

    InlineLayoutState& layoutState() LIFETIME_BOUND { return m_inlineLayoutState; }
    const InlineLayoutState& layoutState() const LIFETIME_BOUND { return m_inlineLayoutState; }

    enum class EscapeReason {
        InkOverflowNeedsInitialContiningBlockForStrokeWidth
    };
    const BoxGeometry& geometryForBox(const Box&, std::optional<EscapeReason> = std::nullopt) const LIFETIME_BOUND;
    BoxGeometry& geometryForBox(const Box&) LIFETIME_BOUND;

    const IntegrationUtils& integrationUtils() const LIFETIME_BOUND { return m_integrationUtils; }

    // A float that does not fit in the fragmentainer goes to the start of the next one, and so do the floats after it, while the lines go
    // on: floats break apart from the content beside them (css-break-3 §2.1).
    bool pushesFloat(const Box&, const BoxGeometry&, std::optional<bool> isBreakBeforeFloatContent) const;
    void pushFloat(PlacedFloats::Item&& floatItem) { m_pushedFloats.append(WTF::move(floatItem)); }
    PlacedFloats::List takePushedFloats() { return std::exchange(m_pushedFloats, { }); }

private:
    InlineFormattingContext(const ElementBox& formattingContextRoot, LayoutState&, const BlockLayoutState& parentBlockLayoutState, PlacedFloats&, IntegrationUtils&&);

    UniqueRef<InlineLayoutResult> lineLayout(AbstractLineBuilder&, const InlineItemList&, InlineItemRange, std::optional<PreviousLine>, const ConstraintsForInlineContent&, const InlineDamage*, bool mayUseSimplifiedDisplayContentBuild = false, bool isResumingAfterBreak = false);
    void layoutFloatContentOnly(const ConstraintsForInlineContent&);

    void collectContentIfNeeded();
    InlineRect createDisplayContentForInlineContent(const LineBox&, const LineLayoutResult&, const ConstraintsForInlineContent&, InlineDisplay::Content&, bool canUseSimplifiedDisplayContentBuild = false);
    void updateLayoutStateWithLineLayoutResult(const LineLayoutResult&, const InlineRect& lineLogicalRect, const FloatingContext&);
    void updateBoxGeometryForPlacedFloats(const LineLayoutResult::PlacedFloatList&);
    void moveFirstLetterWithFirstLine(const LineLayoutResult& firstLineLayoutResult);
    void resetBoxGeometriesForDiscardedContent(const InlineItemRange& discardedRange, const LineLayoutResult::SuspendedFloatList& suspendedFloats);
    bool createDisplayContentForLineFromCachedContent(const ConstraintsForInlineContent&, InlineLayoutResult&, bool mayUseSimplifiedDisplayContentBuild);
    bool createDisplayContentForEmptyInlineContent(const ConstraintsForInlineContent&, const InlineItemList&, InlineLayoutResult&);
    NODELETE void initializeInlineLayoutState(const LayoutState&);
    void rebuildInlineItemListIfNeeded(InlineDamage*);

    InlineContentCache& inlineContentCache() LIFETIME_BOUND { return m_inlineContentCache; }

private:
    const CheckedRef<const ElementBox> m_rootBlockContainer;
    const CheckedRef<LayoutState> m_globalLayoutState;
    const FloatingContext m_floatingContext;
    const InlineFormattingUtils m_inlineFormattingUtils;
    const InlineQuirks m_inlineQuirks;
    const IntegrationUtils m_integrationUtils;
    InlineContentCache& m_inlineContentCache;
    InlineLayoutState m_inlineLayoutState;
    std::optional<ConstraintsForInlineContent::FragmentainerEnd> m_fragmentainerEnd;
    PlacedFloats::List m_pushedFloats;
};

}
