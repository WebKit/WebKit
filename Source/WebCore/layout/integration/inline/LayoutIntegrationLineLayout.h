/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "BlockFormattingState.h"
#include "InlineDamage.h"
#include "InlineFormattingConstraints.h"
#include "InlineFormattingContext.h"
#include "InlineIteratorInlineBox.h"
#include "LayoutIntegrationBoxGeometryUpdater.h"
#include "LayoutIntegrationBoxTreeUpdater.h"
#include <WebCore/FloatRect.h>
#include <WebCore/InlineIteratorLineBox.h>
#include <WebCore/InlineIteratorTextBox.h>
#include <WebCore/LayoutPoint.h>
#include <WebCore/LayoutState.h>
#include <WebCore/RenderObjectEnums.h>
#include <wtf/CheckedPtr.h>

namespace WebCore {

class HitTestLocation;
class HitTestRequest;
class HitTestResult;
class RenderBlockFlow;
class RenderBox;
class RenderBoxModelObject;
class RenderListItem;
struct PaintInfo;
struct SVGTextFragment;

namespace Layout {
class BlockFormattingContext;
class InlineDamage;
struct BlockLayoutResult;
}

namespace LayoutIntegration {

class InlineContent;
struct LineAdjustment;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(LayoutIntegration_LineLayout);

class LineLayout final : public CanMakeCheckedPtr<LineLayout> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(LineLayout, LayoutIntegration_LineLayout);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(LineLayout);
public:
    LineLayout(RenderBlockFlow&);
    ~LineLayout();

    NODELETE static RenderBlockFlow* blockContainer(const RenderObject&);
    static LineLayout* containing(RenderObject&);
    static const LineLayout* containing(const RenderObject&);

    static bool shouldInvalidateLineLayoutAfterContentChange(const RenderBlockFlow& parent, const RenderObject& rendererWithNewContent, const LineLayout&);
    static bool shouldInvalidateLineLayoutAfterTreeMutation(const RenderBlockFlow& parent, const RenderObject& renderer, const LineLayout&, bool isRemoval);

    void updateFormattingContextGeometries(LayoutUnit availableLogicalWidth);
    // Block formatting context integration: the block formatting context computes the root's geometry and constraints.
    // FIXME: Temporary, until the inline formatting context drops layout boxes and block layout runs it directly.
    void updateFormattingContextGeometries(const Layout::ConstraintsForInlineContent&, const Layout::BoxGeometry& rootGeometry);

    std::optional<LayoutRect> updateOverflow();

    // Partial invalidation.
    bool insertedIntoTree(RenderObject& child);
    bool removedFromTree(RenderObject& child);
    bool updateTextContent(RenderText&, std::optional<size_t> offset, size_t oldLength);
    bool rootStyleWillChange(const RenderBlockFlow&, const Style::ComputedStyle& newStyle);
    bool styleWillChange(const RenderElement&, const Style::ComputedStyle& newStyle, Style::Difference);
    bool boxContentWillChange(const RenderBox&);

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicWidthConstraints();
    void resetIntrinsicWidthConstraints();

    enum class ForceFullLayout : bool { No, Yes };
    struct LayoutResult {
        // The area to repaint, or none for all of it.
        std::optional<LayoutRect> repaintRect;
        // What is left of the margins after the content.
        Layout::BlockLayoutState::MarginState marginState;
        // Where the content continues in the next fragmentainer.
        std::optional<Layout::InlineBreakToken> breakToken { };
        // The floats that go to the start of the next fragmentainer, in the logical coordinates of the root's border box.
        Layout::PlacedFloats::List pushedFloats { };
    };
    // The block formatting context the inline content is in gives its state.
    LayoutResult layout(const Layout::BlockLayoutState&, ForceFullLayout = ForceFullLayout::No);
    // It also lays out the block-level boxes in the inline content, and adds them to the result it is building, and gives the floats that
    // intrude into the content, in the logical coordinates of the root's border box.
    // From where the content stopped in the fragmentainer before when there is a break token: its lines follow the ones laid out there.
    LayoutResult layout(const Layout::BlockLayoutState&, Layout::BlockFormattingContext&, Layout::BlockLayoutResult&, const Layout::PlacedFloats::List& intrudingFloats, ForceFullLayout, const Layout::InlineBreakToken* = nullptr);
    // The lines of each fragmentainer after the first move to where their fragmentainer is in the render tree's strip of fragmentainers.
    void moveLinesInBlockDirection(const Vector<LineAdjustment>&);
    // The floats in the inline content, as its last layout placed them, and those it was laid out with as intruding into it, in the logical
    // coordinates of the root's border box.
    Layout::PlacedFloats::List floatsInContent() const;
    // The content placed floats, or sent them to the next fragmentainer, in the fragmentainers of its last layout too.
    bool hasFloatsInContent() const { return m_hasFloatsInContent; }
    const Layout::PlacedFloats::List& intrudingFloats() const LIFETIME_BOUND { return m_intrudingFloats; }
    // The text-box-trim the content was last laid out with, which depends on where the content is in its formatting context.
    Layout::BlockLayoutState::TextBoxTrim textBoxTrim() const { return m_textBoxTrim; }
    const Style::TextBoxEdge& textBoxEdge() const LIFETIME_BOUND { return m_textBoxEdge; }
    // The block-level box on the last line with content, whose margins after it stay open for the margins after the content.
    RenderBox* blockLevelBoxAtEnd() const;
    const std::optional<Layout::ConstraintsForInlineContent>& inlineContentConstraints() const LIFETIME_BOUND { return m_inlineContentConstraints; }
    // Builds the display content without line layout. Returns false when the content needs the full layout.
    bool layoutSVGText();
    void paint(PaintInfo&, const LayoutPoint& paintOffset, const RenderBoxModelObject* layerRenderer = nullptr);
    bool hitTest(const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& accumulatedOffset, HitTestAction, const RenderBoxModelObject* layerRenderer = nullptr);

    void collectOverflow();
    LayoutRect inkOverflowBoundingBoxRectFor(const RenderBoxModelObject&) const;
    Vector<FloatRect> collectInlineBoxRects(const RenderBoxModelObject&) const;

    NODELETE LayoutUnit contentLogicalHeight() const;
    NODELETE LayoutUnit lastLineLogicalBottom() const;
    NODELETE LayoutUnit tallestLinesBlockSize(size_t firstLineIndex, size_t lineCountKeptTogether) const;
    std::optional<LayoutUnit> clampedContentLogicalHeight() const;
    NODELETE bool hasEllipsisInBlockDirectionOnLastFormattedLine() const;
    bool contentFitsWithinMaximumLines() const { return m_inlineContent && m_inlineContent->contentFitsWithinMaximumLines(); }
    bool contains(const RenderElement& renderer) const;

    NODELETE size_t lineCount() const;
    NODELETE size_t lineCountIgnoringBlockLevelBoxes() const;
    // Lines with contentful inline content (block-in-inline and empty lines don't count) ending within logicalHeight from the border box top, and whether any ends past it.
    NODELETE std::pair<size_t, bool> lineCountForHeight(LayoutUnit logicalHeight) const;
    bool hasContent() const { return !!m_inlineContent; }
    NODELETE bool hasContentfulInlineOrBlockLine() const;
    NODELETE bool hasContentfulInlineLine() const;
    bool isSelfCollapsingContent() const;
    NODELETE bool hasInkOverflow() const;
    // The scrollable overflow of the lines, physical, relative to the border box of the root (collectOverflow).
    NODELETE FloatRect scrollableOverflow() const;
    std::optional<LayoutUnit> firstLineBaseline() const;
    // The last baseline of a block-level box on the last line comes from blockLevelBoxLastBaseline, when it has one for it, like from the
    // geometry the block formatting context gave the box before its renderer has it.
    std::optional<LayoutUnit> lastLineBaseline(const Function<std::optional<LayoutUnit>(const RenderBox&)>& blockLevelBoxLastBaseline = { }) const;
    LayoutRect firstInlineBoxRect(const RenderBoxModelObject&) const;
    LayoutRect blockStartRelativeFirstInlineBoxRect(const RenderBoxModelObject&) const;
    LayoutRect enclosingBorderBoxRectFor(const RenderBoxModelObject&) const;
    // Where the content put an atomic inline-level box, from the block-start edge of the root's border box, like its renderer has it
    // (updateRenderTreePositions).
    std::optional<LayoutPoint> blockStartRelativeAtomicInlineBoxLocation(const RenderBox&) const;

    InlineIterator::TextBoxIterator textBoxesFor(const RenderText&) const;
    InlineIterator::LeafBoxIterator boxFor(const RenderElement&) const;
    InlineIterator::InlineBoxIterator firstInlineBoxFor(const RenderBoxModelObject&) const;
    InlineIterator::InlineBoxIterator firstRootInlineBox() const;
    InlineIterator::BoxIterator lastBox() const;
    NODELETE InlineIterator::LineBoxIterator firstLineBox() const;
    NODELETE InlineIterator::LineBoxIterator lastLineBox() const;

    const RenderBlockFlow& flow() const { return downcast<RenderBlockFlow>(*m_rootLayoutBox->rendererForIntegration()); }
    RenderBlockFlow& flow() { return downcast<RenderBlockFlow>(*m_rootLayoutBox->rendererForIntegration()); }

    static void releaseCaches(RenderView&);

#if ENABLE(TREE_DEBUGGING)
    void outputLineTree(WTF::TextStream&, size_t depth) const;
#endif

    // This is temporary, required by partial bailout check.
    NODELETE bool contentNeedsVisualReordering() const;
    bool isDamaged() const { return !!m_lineDamage; }
    const Layout::InlineDamage* damage() const LIFETIME_BOUND { return m_lineDamage.get(); }
#ifndef NDEBUG
    bool hasTruncatedDisplayContent() const { return m_lineDamage && m_lineDamage->hasTruncatedDisplayContent(); }
#endif

    struct SVGTextFragmentsForBoxes {
        const InlineDisplay::Boxes& boxes;
        Vector<Vector<SVGTextFragment>>& fragments;
    };
    // Empties the per box SVG text fragments for SVGTextLayoutAlgorithm to fill in.
    SVGTextFragmentsForBoxes resetSVGTextFragments() LIFETIME_BOUND;
    // Sets the box rects from the SVG text fragments.
    FloatRect applySVGTextFragments();

    NODELETE bool hasBlocks() const;
    // Whether this inline content places floats of its own (not ones intruding from outside).
    NODELETE bool hasFloats() const;
    // The floats and the block-level boxes of this inline content, in tree order, which the Float paint phase and hit test action visit.
    Vector<CheckedRef<RenderBox>> floatsAndBlockLevelBoxesInTreeOrder() const;

    // The last layout() pass. A pagination restart runs a second pass from inside layout().
    struct LayoutInfoForTesting {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(LayoutInfoForTesting);
        // Increases with every inline layout of any block container.
        uint64_t sequenceNumber { 0 };
        Layout::InlineLayoutResult::Range range { Layout::InlineLayoutResult::Range::Full };
        bool isFromMaximumIntrinsicWidthLine { false };
        size_t laidOutLineCount { 0 };
        // Lines kept from the previous layout.
        size_t reusedLineCount { 0 };
    };
    NODELETE WEBCORE_EXPORT static void setCollectsLayoutInfoForTesting(bool);
    const LayoutInfoForTesting* layoutInfoForTesting() const { return m_layoutInfoForTesting.get(); }

private:
    LayoutResult layoutInlineContent(const Layout::BlockLayoutState&, ForceFullLayout, Layout::BlockFormattingContext*, Layout::BlockLayoutResult*, const Layout::PlacedFloats::List* intrudingFloats, const Layout::InlineBreakToken* = nullptr);
    void preparePlacedFloats();
    void preparePlacedFloats(const Layout::PlacedFloats::List& intrudingFloats);
    FloatRect constructContent(const Layout::InlineLayoutState&, std::unique_ptr<Layout::InlineLayoutResult>&&);
    static std::unique_ptr<LayoutInfoForTesting> collectLayoutInfoForTesting(const Layout::InlineLayoutResult*);
    void setLayoutInfoForTesting(std::unique_ptr<LayoutInfoForTesting>&&);
    void updateRenderTreePositions(const Vector<LineAdjustment>&, bool didDiscardContent);

    InlineContent& ensureInlineContent() LIFETIME_BOUND;
    Layout::BlockFormattingState& ensureBlockFormattingState() LIFETIME_BOUND;
    Layout::InlineContentCache& ensureInlineContentCache() LIFETIME_BOUND;
    NODELETE const Layout::InlineItemList& inlineItemsForInvalidation() const LIFETIME_BOUND;

    Layout::LayoutState& layoutState() LIFETIME_BOUND { return *m_layoutState; }
    const Layout::LayoutState& layoutState() const LIFETIME_BOUND { return *m_layoutState; }

    Layout::InlineDamage& ensureLineDamage() LIFETIME_BOUND;
    void removeLayoutBox(RenderObject& child);
    void releaseContentRebuiltFromDamage();

    const Layout::ElementBox& rootLayoutBox() const { return *m_rootLayoutBox; }
    Layout::ElementBox& rootLayoutBox() { return *m_rootLayoutBox; }
    void clearInlineContent();
    void releaseCachesAndResetDamage();

    NODELETE LayoutUnit baselineForLine(const InlineDisplay::Line&) const;

    NODELETE bool isContentConsideredStale() const;

    // The list items whose outside marker aligns with our first formatted line.
    using OutsideMarkerList = Vector<CheckedPtr<RenderListItem>>;
    OutsideMarkerList outsideMarkersForFirstFormattedLine(Layout::InlineLayoutState&);
    void setOutsideMarkerPositions(const OutsideMarkerList&);

private:
    CheckedPtr<Layout::ElementBox> m_rootLayoutBox;
    CheckedPtr<Document> m_document;
    WeakPtr<Layout::LayoutState> m_layoutState;
    // Inline formatting context state, created on first use. The SVG text fast path does not need it.
    // The floats of the root's own block formatting context when it lays its content out without one around it.
    std::unique_ptr<Layout::PlacedFloats> m_placedFloats;
    std::unique_ptr<Layout::BlockFormattingState> m_blockFormattingState;
    Layout::InlineContentCache* m_inlineContentCache { nullptr };
    std::optional<Layout::ConstraintsForInlineContent> m_inlineContentConstraints;
    Layout::PlacedFloats::List m_intrudingFloats;
    Layout::BlockLayoutState::TextBoxTrim m_textBoxTrim;
    Style::TextBoxEdge m_textBoxEdge { CSS::Keyword::Auto { } };
    // The line that placed each float of the content, in the fragmentainers its lines are in too.
    HashMap<CheckedRef<const Layout::Box>, size_t> m_floatLineIndexes;
    // The line the static position of each out-of-flow box of the content is on.
    HashMap<CheckedRef<const Layout::Box>, size_t> m_outOfFlowBoxLineIndexes;
    bool m_hasFloatsInContent { false };
    // FIXME: This should be part of LayoutState.
    std::unique_ptr<Layout::InlineDamage> m_lineDamage;
    std::unique_ptr<InlineContent> m_inlineContent;
    BoxGeometryUpdater m_boxGeometryUpdater;
    std::unique_ptr<LayoutInfoForTesting> m_layoutInfoForTesting;
};

}
}

