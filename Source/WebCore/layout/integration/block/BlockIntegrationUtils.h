/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "RenderLayoutState.h"
#include <WebCore/AdjoiningMargins.h>
#include <WebCore/BlockLayoutState.h>
#include <WebCore/InlineLineTypes.h>
#include <WebCore/LayoutBoxGeometry.h>
#include <WebCore/LayoutRect.h>
#include <WebCore/LayoutUnit.h>
#include <WebCore/PlacedFloats.h>
#include <WebCore/SubtreeScrollbarChangesState.h>
#include <wtf/CheckedRef.h>
#include <wtf/Function.h>
#include <wtf/WeakHashMap.h>

namespace WebCore {

class RenderBlockFlow;
class RenderBox;
class RenderListItem;

namespace Style {
struct WebkitLineGrid;
}

namespace Layout {
class BlockFormattingContext;
class BlockLayoutState;
class BoxGeometry;
struct BlockLayoutResult;
struct ConstraintsForBlockContent;
struct ConstraintsForIndependentFormattingContext;
struct ConstraintsForInlineContent;
struct IntrinsicWidthConstraints;
}

namespace LayoutIntegration {

class LineLayout;

class PaintInvalidation {
    WTF_MAKE_NONCOPYABLE(PaintInvalidation);
public:
    PaintInvalidation() = default;

    class InlineContentScope {
        WTF_MAKE_NONCOPYABLE(InlineContentScope);
    public:
        InlineContentScope(PaintInvalidation&, RenderBlockFlow&, bool isFullLayout);
        ~InlineContentScope();

        void setDamagedRect(std::optional<LayoutRect> damagedRect) { m_damagedRect = damagedRect; }

    private:
        PaintInvalidation& m_paintInvalidation;
        CheckedRef<RenderBlockFlow> m_blockContainer;
        bool m_isFullLayout { false };
        std::pair<float, float> m_contentTopAndBottomBeforeLayout;
        std::optional<LayoutRect> m_damagedRect;
    };

    struct LogicalTopAndBottom {
        LayoutUnit logicalTop;
        LayoutUnit logicalBottom;
    };
    std::optional<LogicalTopAndBottom> damagedInlineContentLogicalTopAndBottom(RenderBlockFlow&, LayoutUnit borderBoxBlockSizeFromContent);

private:
    struct InlineContent {
        bool isFullLayout { false };
        std::optional<LayoutRect> damagedRect;
        std::pair<float, float> contentTopAndBottomBeforeLayout;
    };
    SingleThreadWeakHashMap<RenderBlockFlow, InlineContent> m_inlineContent;
};

class BlockIntegrationUtils {
public:
    explicit BlockIntegrationUtils(PaintInvalidation&);

    PaintInvalidation& paintInvalidation() const { return m_paintInvalidation; }

    struct InlineContentLayoutResult {
        // From the content box top to the bottom of the last line box (CSS 2.2 §10.6.3).
        LayoutUnit contentBlockSize;
        // Only line boxes separate margins: content whose line boxes are all phantom does not (CSS 2.2 §8.3.1, css-inline-3).
        bool hasLineBoxes { false };
        // The last line with content holds a block-level box, whose block formatting context keeps the margins after it open.
        bool endsWithBlockLevelBox { false };
        // Lines kept from their last layout with the block-level boxes in them, which keep the margins it gave them: those that collapsed with
        // the block container's block-start margin, and those still open after the box the content ends with, at its bottom border edge.
        struct MarginsOfKeptBlockLevelBoxes {
            Layout::AdjoiningMargins before;
            Layout::AdjoiningMargins after;
            bool afterAreQuirky { false };
        };
        std::optional<MarginsOfKeptBlockLevelBoxes> marginsOfKeptBlockLevelBoxes { };
        // The lines with content, which count towards the line-clamp budget (RenderBlockFlow::lineCount).
        size_t lineCount { 0 };
        // The floats in the content, in the logical coordinates of the block container's border box.
        Layout::PlacedFloats::List floats { };
        // Where the content continues in the next fragmentainer, and the first of the lines this fragmentainer took, which follow those of
        // the fragmentainers before.
        std::optional<Layout::InlineBreakToken> breakToken { };
        size_t firstLineIndex { 0 };
        // The floats in the content that go to the start of the next fragmentainer, in the logical coordinates of the block container's border box.
        Layout::PlacedFloats::List pushedFloats { };
        // The block size of the tallest lines that cannot break in a fragmentainer, which column balancing makes the columns no shorter than
        // (RenderMultiColumnSet::updateMinimumColumnHeight).
        LayoutUnit unbreakableLinesBlockSize;
    };
    // The content box block size is the percentage basis of the atomic inline-level boxes in it, and with the available block sizes what their
    // content reads past them (LocalFrameViewLayoutContext::ContainingBlockBlockSizes). Relayout children lays the lines out from
    // scratch, like when the inline size, border or padding of the block container changed. The block formatting context lays out the
    // block-level boxes in the content when the inline formatting context reaches them, and adds them to the result it is building.
    // The floats that intrude into the content are in the logical coordinates of the block container's border box.
    // In a fragmentainer, the lines stop at its end (ConstraintsForInlineContent::fragmentainerEnd), and continue from where the fragmentainer
    // before stopped with its break token.
    InlineContentLayoutResult layoutInlineContent(const RenderBlockFlow&, const Layout::ConstraintsForInlineContent&, const Layout::BoxGeometry&, std::optional<LayoutUnit> contentBoxBlockSize, LayoutUnit fillAvailableBlockSize, LayoutUnit replacedElementAvailableBlockSize, LayoutUnit orthogonalFlowAvailableInlineSpace, bool relayoutChildren, const Layout::BlockLayoutState&, const Layout::PlacedFloats::List& intrudingFloats, const std::optional<Layout::LineGridInLayoutState>& contentLineGrid, Layout::BlockFormattingContext&, Layout::BlockLayoutResult&, const Layout::InlineBreakToken* = nullptr);
    // Whether the inline content of a block container has floats, outside of the boxes in it that establish formatting contexts.
    static bool inlineContentHasFloats(const RenderBlockFlow&);
    // Whether the inline content of a block container makes line boxes before its first block-level box, which separate its block-start margin
    // from what follows (CSS 2.2 §8.3.1), before the inline formatting context lays it out: text other than collapsible white space, a forced
    // line break, an atomic inline-level box, or an inline box with an inline-axis margin, border or padding (CSS 2.2 §9.4.2). Floats and
    // out-of-flow boxes do not.
    static bool inlineContentMakesLineBoxesBeforeBlockLevelBoxes(const RenderBlockFlow&);
    // Or a block-level box comes first.
    static bool inlineContentStartsWithBlockLevelBox(const RenderBlockFlow&);
    // The geometry its parent formatting context gave a block formatting context root, which its renderer has before its content is laid out.
    static Layout::BoxGeometry rootGeometry(const RenderBlockFlow&);
    // The min-content and max-content inline sizes of the inline content of a block container (css-sizing-3 §5.1), from the inline formatting
    // context's own layout (LineLayout::computeIntrinsicWidthConstraints), with the contributions of the replaced elements in it from the block
    // formatting context, where percentage block sizes resolve against the given basis, and those of the block containers orthogonal to it
    // that the block formatting context measures.
    static Layout::IntrinsicWidthConstraints inlineContentIntrinsicInlineSizes(const RenderBlockFlow&, std::optional<LayoutUnit> percentageBasis, NOESCAPE const Function<std::optional<LayoutUnit>(const RenderBox&)>& orthogonalBlockContainerBlockSize);

    struct IndependentFormattingContextLayoutResult {
        LayoutUnit borderBoxInlineSize;
        LayoutUnit borderBoxBlockSize;
        // In the writing mode of the containing block, the block formatting context's.
        Layout::BoxGeometry::Edges border;
        Layout::BoxGeometry::Edges padding;
        // What a fieldset's own layout adds to the block-start margin of its style: its legend's (RenderBlock::marginBefore).
        LayoutUnit legendMarginBefore;
    };
    // An independent formatting context root the block formatting context does not lay out itself, such as a table or a flex container,
    // laid out by its own formatting context through the render tree (RenderElement::layoutIfNeeded). Its position and margins are the block
    // formatting context's, which BlockLayout::updateRenderers writes.
    IndependentFormattingContextLayoutResult layoutIndependentFormattingContext(const RenderBox&, const Layout::ConstraintsForIndependentFormattingContext&, const std::optional<Layout::LineGridInLayoutState>&);
    // An out-of-flow replaced element or flex container, laid out by its own formatting context through the render tree once its containing
    // block has its size, at the border box size the block formatting context gives it: none for a replaced element, which sizes itself, and
    // no block size when it comes from the content. The border box size it gets; its position and margins are the block formatting context's,
    // except for a box that moves itself during its layout, which starts from the inline position of its border box in its containing block.
    LayoutSize layoutOutOfFlowIndependentFormattingContext(const RenderBox&, std::optional<LayoutUnit> borderBoxInlineSize = { }, std::optional<LayoutUnit> borderBoxBlockSize = { }, std::optional<LayoutUnit> borderBoxInlinePosition = { }, const std::optional<Layout::LineGridInLayoutState>& = { }, std::optional<LayoutUnit> borderBoxStripLogicalTop = { });
    // Where its own layout left a box laid out through the render tree: the location of its border box in the logical coordinates of its
    // containing block, from the inline start (the other way BlockLayout::updateRenderers maps them).
    static LayoutPoint borderBoxLogicalLocation(const RenderBox&);
    // A WebVTT cue box, at the block position the block formatting context gives it, from which it positions itself (RenderVTTCue::positionCueBox).
    static void positionWebVTTCueBox(const RenderBox&, LayoutUnit borderBoxBlockPosition);
    // The min-content and max-content inline sizes of the content box of a box whose own formatting context measures it through the render
    // tree (RenderBox::minContentLogicalWidthContribution).
    static Layout::IntrinsicWidthConstraints independentFormattingContextIntrinsicInlineSizes(const RenderBox&, LayoutUnit borderAndPadding);
    // The min-content and max-content contributions of the border box of such a box to the inline size of its containing block, its size
    // properties included, a replaced element's from the block formatting context (ReplacedGeometry).
    static Layout::IntrinsicWidthConstraints independentFormattingContextIntrinsicInlineSizeContributions(const RenderBox&, std::optional<LayoutUnit> percentageBasis);
    // Whether the content box inline size, border or padding of a box differ from its last layout, which its renderer still has
    // (RenderBlock::recomputeLogicalWidth).
    static bool contentBoxInlineSizeChanged(const RenderBox&, LayoutUnit contentBoxInlineSize);
    // Like RenderBlockFlow::layoutBlock: the boxes laid out through the render tree that resolve a percentage block size against the block
    // container are laid out again when the basis differs from the one they were last laid out with, given the one the content is laid out
    // with now (RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged). Returns whether it marked any.
    static bool markPercentageHeightDescendantsForLayout(const RenderBlockFlow&, std::optional<LayoutUnit> percentageBasis);
    // Where the inline content of a block container put an atomic inline-level box in it, from the block-start edge of its border box.
    static std::optional<LayoutPoint> atomicInlineBoxLocation(const RenderBlockFlow&, const RenderBox&);
    // A replaced element the block formatting context sizes registers on the containing blocks its percentage block sizes resolve against,
    // and on the view for stretch, which mark it for layout when those change (RenderReplaced::computeReplacedLogicalHeightUsingGeneric).
    static void registerPercentageBlockSizeReplacedElement(const RenderBox&);
    // The available inline space of an orthogonal box can be the size of the initial containing block, which the view lays the box out again
    // for when it changes, like RenderBox::perpendicularContainingBlockLogicalHeight registers it.
    static void registerOrthogonalBoxForLayout(const RenderBox&);
    // What the render tree does once it laid out the outside marker of a list item, which the block formatting context laid out at that block size.
    static void updateOutsideListMarkerLayoutBounds(const RenderBox& listItem, LayoutUnit markerBlockSize);
    // What RenderBlock::layoutExcludedChildren flags: a fieldset's rendered legend is out of its normal flow, its other legends in it.
    static void excludeRenderedLegendFromNormalLayout(const RenderBlockFlow& fieldset);
    static void placeOutsideListMarker(const RenderBox& listItem);
    // The line of its own a list item's marker gets above its block children in quirks mode (RenderListItem::layoutExcludedChildren).
    static LayoutUnit outsideListMarkerOwnLineBlockSize(const RenderBox&);
    // The list items with an outside marker among the block containers, from the outermost one, that the layout context does not list yet.
    static Vector<CheckedRef<RenderListItem>> listItemsWithOutsideMarker(const Vector<Layout::ContainingBlockState>&);
    static void invalidateContentInlineSizesBeforeLayout(const RenderBox&, bool relayoutChildren);
    // An anonymous block whose first line has no content, which takes no part in the first and last formatted lines (TextBoxTrimmer).
    static bool isAnonymousBlockWithoutContentfulFirstLine(const RenderBlockFlow&);
    // A box that followed the clamp point of a line-clamp container the last time it was laid out, and which is visible again.
    static void showBoxHiddenByLineClamp(const RenderBox&);
    static void setFloatClippedByLineClamp(const RenderBox&, bool);
    // The shape the lines beside a float whose content the block formatting context lays out wrap around, from the geometry it gives the float.
    static void setShapeOutside(const RenderBox& floatBox, const Layout::BoxGeometry&, WritingMode containingBlockWritingMode, LayoutUnit containingBlockContentInlineSize);
    // -webkit-line-clamp: the -webkit-box counts the lines of its content in the layout state (LegacyLineClampUpdater), where the boxes the
    // render tree lays out in it count theirs too. The inline content of a block container gets the lines left of the count, and once laid out
    // adds its own lines. The block container whose lines reach the count is the one the -webkit-box clamps at, and its content box ends at
    // the clamp point.
    static std::optional<size_t> legacyLineClampMaximumLines(const RenderBlockFlow&);
    static std::optional<LayoutUnit> updateLegacyLineClampAfterInlineContent(const RenderBlockFlow&, size_t lineCountBeforeBreak = 0, LayoutUnit consumedContentBlockSize = { });
    // Content laid out again starts from the count it started from the first time.
    static std::optional<RenderLayoutState::LegacyLineClamp> legacyLineClamp(const RenderBox&);
    static void restoreLegacyLineClamp(const RenderBox&, const std::optional<RenderLayoutState::LegacyLineClamp>&);
    // The line grid around the root, which the render tree layout state of the root has (RenderLayoutState::lineGrid), and the nearest one
    // with a name around it, past the line grid a box in its content snaps to.
    static Layout::RootLineGrid lineGridForRoot(const RenderBlockFlow& root);
    static std::optional<Layout::ContainingBlockState::LineGrid> lineGridOutsideRoot(const RenderBlockFlow& root, const Style::WebkitLineGrid& name, const RenderBlockFlow& rootGridContainer);
    // A box whose own formatting context lays it out, like a table, a flex or grid container, a float or an inline-block, unlike a block formatting
    // context root the block formatting context lays out as a nested root.
    static bool laysOutThroughRenderTree(const RenderBox&);
    // A query container whose content a style-interleaved layout does not lay out, since the style of its descendants is not resolved yet, which
    // keeps its size and its layout bits for the layout after style resolution (RenderBlock::layout).
    static bool skipsContentForInterleavedLayout(const RenderBlockFlow&);
    // A text control or a file input, whose own code gives it its intrinsic inline sizes (RenderTextControl::computeIntrinsicLogicalWidths,
    // RenderFileUploadControl::computeIntrinsicLogicalWidths), and a text control the block size its content box has with an auto block size
    // (RenderTextControl::intrinsicContentLogicalHeight).
    static bool hasIntrinsicInlineSizesOfItsOwn(const RenderBox&);
    static bool isTextControl(const RenderBox&);
    // Or a list box, whose rows give it that block size (RenderListBox::intrinsicContentLogicalHeight), with size containment too.
    static std::optional<LayoutUnit> formControlIntrinsicContentBlockSize(const RenderBox&);
    // The inner text of a single-line text control, and its placeholder, which its parent lays out apart from its normal flow
    // (RenderTextControl::layoutExcludedChildren).
    static const RenderBlockFlow* textControlInnerText(const RenderBlockFlow&);
    static const RenderBox* textControlPlaceholder(const RenderBlockFlow&);
    static const RenderBox* excludeTextControlPlaceholderFromNormalLayout(const RenderBlockFlow&);
    // The container of the inner text and the decorations of a single-line text control, a flex container, which the text control gives a
    // block size once it is laid out (RenderTextControlSingleLine::layout). The block size a layout before gave it goes.
    static const RenderBox* textControlInnerContainer(const RenderBlockFlow&);
    static void clearTextControlInnerContainerBlockSize(const RenderBlockFlow&);
    // The inner text, taller than the border box, takes the block size of the content box in the container (RenderTextControlSingleLine::layout).
    static bool shrinkTextControlInnerText(const RenderBlockFlow&, LayoutUnit contentBoxBlockSize, LayoutUnit borderBoxBlockSize);
    // Where the inner text is in the container, in its writing mode, and its size, which the container's own formatting context gave it.
    static LayoutRect textControlInnerTextRectInInnerContainer(const RenderBlockFlow&);
    // The block size of the container of a text control with a strong password button: that of the inner text, and of the button when it
    // is beside the inner text in the container, where the container's own formatting context put them (RenderTextControlSingleLine::layout).
    static std::optional<LayoutUnit> textControlStrongPasswordContainerBlockSize(const RenderBlockFlow&, std::optional<LayoutUnit> innerTextBlockSize);
    // The border box size the theme gives a meter or a progress element for the one its formatting context gives it (RenderMeter::updateLogicalWidth,
    // RenderMeter::computeLogicalHeight, RenderProgress::computeLogicalHeight), from where its renderer is.
    static LayoutUnit themeAdjustedBorderBoxInlineSize(const RenderBox&, LayoutUnit borderBoxInlineSize);
    static LayoutUnit themeAdjustedBorderBoxBlockSize(const RenderBox&, LayoutUnit borderBoxInlineSize, LayoutUnit borderBoxBlockSize);
    // The block size of the first line box of a block container laid out with its inline content, its content included.
    static std::optional<LayoutUnit> firstLineBoxBlockSize(const RenderBlockFlow&);

    // Lays the content of a block formatting context root out one fragmentainer at a time, from where its border box starts in the strip of
    // the root whose content breaks into fragmentainers, and merges the fragments (BlockLayout::layoutAcrossFragmentainers), while that root
    // lays out its content.
    using FragmentedContentLayout = Function<Layout::BlockLayoutResult(const RenderBlockFlow&, const Layout::BlockLayoutState&, const Layout::ConstraintsForBlockContent&, const Layout::BoxGeometry&, const Layout::RootLineGrid&, LayoutUnit borderBoxStripLogicalTop, bool appliesForcedBreaks)>;
    const FragmentedContentLayout* fragmentedContentLayout() const { return m_fragmentedContentLayout; }
    void setFragmentedContentLayout(const FragmentedContentLayout* fragmentedContentLayout) { m_fragmentedContentLayout = fragmentedContentLayout; }

    // Lays out the multi-column flow of a multi-column container in its columns and the container's content with layoutContent, as many times
    // as balancing the columns takes, and adds the flow and its content to the result (BlockLayout::layoutMultiColumnContainerContent), while
    // the root lays out its content, with the block layout state and the line grid the flow's content starts with.
    using MultiColumnContainerLayout = Function<Layout::BlockLayoutResult(const RenderBlockFlow& container, const Layout::ConstraintsForBlockContent&, const Layout::BlockLayoutState& flowBlockLayoutState, const Layout::RootLineGrid&, const Function<Layout::BlockLayoutResult()>& layoutContent)>;
    const MultiColumnContainerLayout* multiColumnContainerLayout() const { return m_multiColumnContainerLayout; }
    void setMultiColumnContainerLayout(const MultiColumnContainerLayout* multiColumnContainerLayout) { m_multiColumnContainerLayout = multiColumnContainerLayout; }

    // The root whose layout lays it out again when scrollbars that come or go in its content change the size the block formatting context gave
    // a box from its content.
    void setRootForScrollbarChanges(RenderBlockFlow& root) { m_rootForScrollbarChanges = &root; }
    void trackScrollbarChangesForContentSizes();
    Vector<RendererScrollbarChange> takeScrollbarChangesForContentSizes();
    // The inline content of a block container that the next layout of its content lays out from scratch, where the block formatting context
    // would keep it as it is otherwise (layoutInlineContent).
    void layOutInlineContentAgain(const RenderBlockFlow& blockContainer) { m_inlineContentRootsToLayOutAgain.add(blockContainer); }
    // The boxes laid out through the render tree in the content of a box that breaks into fragmentainers, which the next layout of its content
    // lays out again wherever they go, like a layout of its own would, once the fragmentainers changed their block size, or keeps as the layout
    // before left them, but where the block formatting context moves them, when it has the fragmentainers of that layout.
    void layOutBoxesInFragmentainersAgain(const RenderElement& box);
    void keepBoxesInFragmentainers(const RenderElement& box) { m_boxesWithContentKeptInFragmentainers.add(box); }
    // A box laid out through the render tree whose content the next layout breaks again from where it goes, also where a layout before broke it
    // from, like in each pass of column balancing, whose columns change their block sizes.
    void layOutContentInFragmentainersAgain(const RenderBox& box) { m_fragmentainerOffsetsOfLaidOutBoxes.set(box, std::nullopt); }

private:
    static std::optional<InlineContentLayoutResult> keptInlineContentWithBlockLevelBoxesLayoutResult(const RenderBlockFlow&, const LineLayout&);
    PaintInvalidation& m_paintInvalidation;
    const FragmentedContentLayout* m_fragmentedContentLayout { nullptr };
    const MultiColumnContainerLayout* m_multiColumnContainerLayout { nullptr };
    // Where the boxes laid out through the render tree in content that breaks into fragmentainers went in the strip, when the render tree broke
    // their content there, the last time this layout laid them out.
    SingleThreadWeakHashMap<RenderBox, std::optional<LayoutUnit>> m_fragmentainerOffsetsOfLaidOutBoxes;
    SingleThreadWeakHashSet<RenderElement> m_boxesWithContentKeptInFragmentainers;
    // Where the line grids around the boxes laid out through the render tree in them were in the block axis from their border boxes, the last
    // time this layout laid them out.
    SingleThreadWeakHashMap<RenderBox, Vector<LayoutUnit>> m_lineGridOffsetsOfLaidOutBoxes;
    CheckedPtr<RenderBlockFlow> m_rootForScrollbarChanges;
    std::optional<SubtreeScrollbarChangesStateScope> m_scrollbarChangesForContentSizes;
    SingleThreadWeakHashSet<RenderBlockFlow> m_inlineContentRootsToLayOutAgain;
};

} // namespace LayoutIntegration
} // namespace WebCore
