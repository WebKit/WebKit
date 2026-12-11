/**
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

#include "config.h"
#include "LineClampUpdater.h"

#include "LayoutIntegrationLineLayout.h"
#include "LocalFrameView.h"
#include "LocalFrameViewInlines.h"
#include "RenderBlockFlow.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderButton.h"
#include "RenderChildIterator.h"
#include "RenderMultiColumnFlow.h"
#include "RenderObjectInlines.h"
#include "RenderTextControl.h"
#include "RenderView.h"
#include "StyleDisplay.h"
#include "StyleMaximumLines.h"

namespace WebCore {

static bool hasTextBoxTrimEnd(const RenderBlock& blockContainer)
{
    auto textBoxTrim = blockContainer.style().textBoxTrim();
    return textBoxTrim == TextBoxTrim::TrimEnd || textBoxTrim == TextBoxTrim::TrimBoth;
}

// Whether the last line before the clamp point gets its block end trimmed when it is inside this block, given whether it would when
// it is inside the parent.
static bool shouldTrimEndAtClampPoint(const RenderBlock& blockContainer, bool parentShouldTrimEnd)
{
    // "trim-end: For block containers and column boxes: trim the block-end side of the last formatted line to the specified metric
    // of its root inline box. If there is no such line, or if there is intervening non-zero padding or borders, there is no effect."
    // https://drafts.csswg.org/css-inline-3/#valdef-text-box-trim-trim-end
    // The block-end padding and border of this block are between the line and the block end of its ancestors, but not of this block.
    return hasTextBoxTrimEnd(blockContainer) || (parentShouldTrimEnd && !blockContainer.borderAndPaddingAfter());
}

static bool canBeLineClampContainer(const RenderBlock& blockContainer)
{
    // A text control's inner editor is how WebKit renders the control, not block content of the box: line-clamp on a <textarea> or
    // <input> leaves its rows as they are.
    if (is<RenderTextControl>(blockContainer))
        return false;
    // A fieldset's content goes in its anonymous fieldset content box, which is flow-root (or flex or grid), so the fieldset has no
    // lines of its own to clamp. WebKit lays out that content in the fieldset itself.
    // https://html.spec.whatwg.org/multipage/rendering.html#the-fieldset-and-legend-elements
    if (blockContainer.isFieldset())
        return false;
    if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(blockContainer)) {
        // "If the box is a multicol container, the behavior is the same as continue: auto."
        // https://drafts.csswg.org/css-overflow-4/#continue
        return !blockFlow->multiColumnFlow();
    }
    // "max-lines applies to block containers" (https://drafts.csswg.org/css-overflow-4/#max-lines), and a flex container is none.
    // A button is, though, unless its display is flex or grid: it is expected to "behave as 'inline-block'" or "'flow-root'"
    // (https://html.spec.whatwg.org/multipage/rendering.html#button-layout). RenderButton is a flex box that lays out the content
    // of a button that way. <button> only gets a RenderButton when its display is not flex or grid, but <input type=button> (and
    // submit and reset) always does, so the display has to be checked.
    return is<RenderButton>(blockContainer) && !blockContainer.style().display().isFlexibleOrGridFormattingContextBox();
}

bool LineClampUpdater::shouldDiscardOverflow(const RenderBlock& blockContainer)
{
    // FIXME: continue: discard should turn the box into a fragmentation container instead (https://drafts.csswg.org/css-overflow-4/#valdef-continue-discard).
    auto overflowContinue = blockContainer.style().overflowContinue();
    return overflowContinue == OverflowContinue::Discard || overflowContinue == OverflowContinue::Collapse;
}

static bool isSkippedOverWhileCountingLineBoxes(const RenderBlock& block)
{
    // "Only line boxes in the same block formatting context are counted: the contents of descendants that establish independent formatting contexts are skipped over while counting line boxes."
    // https://drafts.csswg.org/css-overflow-4/#max-lines
    if (block.establishesIndependentFormattingContext())
        return true;
    // An inline-block "establishes a new formatting context", and "unless otherwise specified, however, establishing a new formatting
    // context creates an independent formatting context." Its line box is counted, not its lines.
    // https://drafts.csswg.org/css-display-3/#independent-formatting-context
    if (block.isNonReplacedAtomicInlineLevelBox())
        return true;
    // So are the contents of flex containers (e.g. a <button>), table cells and table captions. A flex container with its own line-clamp is a line-clamp container, so its flex items still get its line clamp, just not the one of a line-clamp container around it.
    if (block.isRenderFlexibleBox() || block.isRenderTableCell() || block.isRenderTableCaption())
        return true;
    // A ruby annotation belongs to the line of its base: it is clamped with that line, not line by line on its own.
    return block.style().display() == Style::DisplayType::RubyText;
}

// The line boxes of the block formatting context of formattingContextRoot in the subtree of the box, and the ones of them that end within the
// block size limit (all of them without one).
static std::pair<size_t, size_t> lineCountInBlockFormattingContext(const RenderBox& root, const RenderBlock& formattingContextRoot, std::optional<LayoutUnit> blockSizeLimit = { })
{
    size_t lineCount = 0;
    size_t fittingLineCount = 0;
    for (CheckedPtr<const RenderObject> descendant = &root; descendant;) {
        CheckedPtr block = dynamicDowncast<RenderBlock>(*descendant);
        auto isSkippedOver = descendant != &formattingContextRoot && (descendant->isFloatingOrOutOfFlowPositioned() || (block && isSkippedOverWhileCountingLineBoxes(*block)));
        if (isSkippedOver) {
            descendant = descendant->nextInPreOrderAfterChildren(&root);
            continue;
        }
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*descendant); blockFlow && blockFlow->inlineLayout()) {
            auto blockLineCount = blockFlow->inlineLayout()->lineCountForHeight(LayoutUnit::max()).first;
            lineCount += blockLineCount;
            if (!blockSizeLimit)
                fittingLineCount += blockLineCount;
            else {
                // The block size limit in this block's coordinates, less the border and padding (of the block and its ancestors) still following its lines.
                auto availableHeightForLines = *blockSizeLimit;
                for (CheckedPtr<const RenderBlock> ancestor = blockFlow; ancestor && ancestor != &formattingContextRoot; ancestor = ancestor->containingBlock())
                    availableHeightForLines -= ancestor->logicalTop() + ancestor->borderAndPaddingAfter();
                fittingLineCount += blockFlow->inlineLayout()->lineCountForHeight(availableHeightForLines).first;
            }
        }
        descendant = descendant->nextInPreOrder(&root);
    }
    return { lineCount, fittingLineCount };
}

LineClampUpdater::LineClampUpdater(const RenderBlock& blockContainer)
    : m_blockContainer(blockContainer)
{
    auto* layoutState = m_blockContainer->view().frameView().layoutContext().layoutState();
    if (!layoutState)
        return;

    m_previousLineClamp = layoutState->lineClamp();
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(blockContainer); multiColumnFlow && multiColumnFlow->blockEllipsisLineCount()) {
        // The line before the discarded overflow columns gets the block ellipsis like the last line before a clamp point, but the multi-column
        // container discards the content after it.
        layoutState->setLineClamp(RenderLayoutState::LineClamp { *multiColumnFlow->blockEllipsisLineCount(), false, { }, false, false, false });
        return;
    }
    auto maximumLinesForBlockContainer = m_blockContainer->style().maxLines().tryValue();
    if (!canBeLineClampContainer(blockContainer))
        maximumLinesForBlockContainer = { };
    if (blockContainer.isFieldset() || (layoutState->legacyLineClamp() && blockContainer.isNonReplacedAtomicInlineLevelBox()) || blockContainer.isFloatingOrOutOfFlowPositioned()) {
        // Legacy line clamp does not cross into the interior of an atomic inline-level box.
        layoutState->setLineClamp({ });

        m_skippedLegacyLineClampToRestore = layoutState->legacyLineClamp();
        layoutState->setLegacyLineClamp({ });
        // The box may still clamp its own content.
        if (!maximumLinesForBlockContainer && !isAutoLineClampRoot())
            return;
    }

    if (maximumLinesForBlockContainer) {
        // Ignore top level legacy line clamp for now.
        if (m_blockContainer->style().overflowContinue() == OverflowContinue::WebkitLegacy)
            return;
        // New, top level line clamp.
        m_isLineClampRoot = true;
        layoutState->setLineClamp(RenderLayoutState::LineClamp { static_cast<size_t>(maximumLinesForBlockContainer->value), shouldDiscardOverflow(m_blockContainer), { }, false, false, hasTextBoxTrimEnd(m_blockContainer) });
        return;
    }

    if (isAutoLineClampRoot()) {
        // Until layout finds the auto clamp point (see autoClampPoint), content is laid out as before the clamp point of a line-clamp container.
        m_isLineClampRoot = true;
        layoutState->setLineClamp(RenderLayoutState::LineClamp { std::numeric_limits<size_t>::max(), true, { }, true, false, hasTextBoxTrimEnd(m_blockContainer) });
        return;
    }

    if (m_previousLineClamp) {
        // Propagated line clamp.
        auto shouldIgnoreLineClamp = [&] {
            if (isSkippedOverWhileCountingLineBoxes(blockContainer))
                return true;
            // The list item's line clamp does not reach into its outside marker, whose own line would otherwise use up the list item's lines.
            return blockContainer.isOutsideListMarker();
        };
        if (shouldIgnoreLineClamp()) {
            layoutState->setLineClamp({ });
            return;
        }
        auto effectiveShouldDiscard = m_previousLineClamp->shouldDiscardOverflow || shouldDiscardOverflow(m_blockContainer);
        // The box to clamp after may be nested in this one (see autoClampPoints). Trim-end on the line-clamp container or on a block
        // between it and this one applies to the last line before the clamp point, which may be in this block, unless block-end padding or
        // border is in between (see shouldTrimEndAtClampPoint). This block's own trim-end only covers its content: the destructor restores
        // the parent's state. Without discarding, the clamp point is the region break before the overflow columns of a multi-column container
        // (see RenderMultiColumnFlow::updateBlockEllipsisLineCount): the block goes on after it, so the line before it is not trimmed.
        auto shouldTrimEnd = effectiveShouldDiscard && shouldTrimEndAtClampPoint(m_blockContainer, m_previousLineClamp->shouldTrimEndAtClampPoint);
        layoutState->setLineClamp(RenderLayoutState::LineClamp { m_previousLineClamp->maximumLines, effectiveShouldDiscard, m_previousLineClamp->clampAfterBox, m_previousLineClamp->isStableTextWrap, false, shouldTrimEnd });
        return;
    }
}

LineClampUpdater::~LineClampUpdater()
{
    auto* layoutState = m_blockContainer->view().frameView().layoutContext().layoutState();
    if (!layoutState)
        return;

    if (m_skippedLegacyLineClampToRestore)
        layoutState->setLegacyLineClamp(m_skippedLegacyLineClampToRestore);

    if (!m_previousLineClamp) {
        layoutState->setLineClamp({ });
        return;
    }

    auto lineClamp = layoutState->lineClamp();
    if (!lineClamp || m_blockContainer->establishesIndependentFormattingContext()) {
        // "Only line boxes in the same block formatting context are counted: the contents of descendants
        // that establish independent formatting contexts are skipped over while counting line boxes."
        // https://drafts.csswg.org/css-overflow-4/#max-lines
        layoutState->setLineClamp(m_previousLineClamp);
        return;
    }

    size_t lineCount = m_isLineClampRoot ? 0 : m_previousLineClamp->maximumLines - std::min(m_previousLineClamp->maximumLines, lineClamp->maximumLines);
    if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(m_blockContainer); blockFlow && blockFlow->childrenInline())
        lineCount = blockFlow->lineCount();
    auto hasConstrainedTextWrapContent = m_previousLineClamp->hasConstrainedTextWrapContent || lineClamp->hasConstrainedTextWrapContent;
    layoutState->setLineClamp(RenderLayoutState::LineClamp { m_previousLineClamp->maximumLines - std::min(m_previousLineClamp->maximumLines, lineCount), m_previousLineClamp->shouldDiscardOverflow, m_previousLineClamp->clampAfterBox, m_previousLineClamp->isStableTextWrap, hasConstrainedTextWrapContent, m_previousLineClamp->shouldTrimEndAtClampPoint });
}

bool LineClampUpdater::isAutoLineClampRoot() const
{
    // line-clamp: auto (or just a block-ellipsis value) leaves max-lines at auto on a line-clamp container.
    auto& style = m_blockContainer->style();
    return style.maxLines().isAuto() && shouldDiscardOverflow(m_blockContainer) && canBeLineClampContainer(m_blockContainer);
}

void LineClampUpdater::setMaximumLines(size_t maximumLines)
{
    auto* layoutState = m_blockContainer->view().frameView().layoutContext().layoutState();
    if (!layoutState)
        return;
    m_isLineClampRoot = true;
    layoutState->setLineClamp(RenderLayoutState::LineClamp { maximumLines, shouldDiscardOverflow(m_blockContainer), { }, false, false, hasTextBoxTrimEnd(m_blockContainer) });
}

void LineClampUpdater::setClampAfterBox(const RenderBox& clampAfterBox)
{
    auto* layoutState = m_blockContainer->view().frameView().layoutContext().layoutState();
    if (!layoutState)
        return;
    m_isLineClampRoot = true;
    // Lines before the clamp point do not run out of the budget (and no line gets the block ellipsis).
    layoutState->setLineClamp(RenderLayoutState::LineClamp { std::numeric_limits<size_t>::max(), shouldDiscardOverflow(m_blockContainer), &clampAfterBox, false, false, hasTextBoxTrimEnd(m_blockContainer) });
}

// The content bottom of the box in its own coordinates, where its block-end padding (and scrollbar) starts.
static LayoutUnit contentLogicalBottom(const RenderBox& box)
{
    return box.logicalHeight() - box.borderAndPaddingAfter() - box.scrollbarLogicalHeight();
}

// "the block size the box would have if its automatic block size were infinite", from the line-clamp container's border box top edge.
static std::optional<LayoutUnit> autoClampBlockSizeLimit(const RenderBlock& lineClampContainer)
{
    auto maximumContentHeight = lineClampContainer.constrainContentBoxLogicalHeightByMinMax(lineClampContainer.computeContentLogicalHeight(lineClampContainer.style().logicalHeight(), std::nullopt).value_or(LayoutUnit::max()), std::nullopt);
    if (maximumContentHeight == LayoutUnit::max())
        return { };
    return lineClampContainer.borderAndPaddingBefore() + maximumContentHeight;
}

bool LineClampUpdater::fitsAutoClampBlockSizeLimit() const
{
    auto blockSizeLimit = autoClampBlockSizeLimit(m_blockContainer);
    return !blockSizeLimit || contentLogicalBottom(m_blockContainer) <= *blockSizeLimit;
}

Vector<LineClampUpdater::AutoClampPoint> LineClampUpdater::autoClampPoints() const
{
    if (!isAutoLineClampRoot() || fitsAutoClampBlockSizeLimit())
        return { };
    CheckedRef lineClampContainer = m_blockContainer;
    auto blockSizeLimit = *autoClampBlockSizeLimit(lineClampContainer);

    // "The auto clamp point will be set to the last possible clamp point such that, for it and all previous possible clamp points,
    // the line-clamp container's automatic block size (as determined below) is not greater than the block size the box would have
    // if its automatic block size were infinite."
    // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
    // These are the possible clamp points up to the last one whose content ends within that block size. Block-end margins are not taken
    // into account here: block layout collapses them once it lays out the content clamped (see RenderBlockFlow::layoutInFlowChildren).
    // "The start of the line-clamp container."
    auto clampPoints = Vector<AutoClampPoint> { AutoClampPoint { size_t { 0 } } };
    auto appendLineClampPoints = [&](size_t lineCountBefore, size_t lineCount) {
        for (size_t line = 1; line <= lineCount; ++line)
            clampPoints.append(lineCountBefore + line);
    };
    // The lines were measured untrimmed, but 'text-box-trim: trim-end' trims the last line before the clamp point, which may then fit.
    // The caller lays out each candidate clamp point from the last one on until the content fits.
    auto appendFittingLineClampPoints = [&](size_t lineCountBefore, size_t lineCount, size_t fittingLineCount, bool mayFitWhenTrimmed) {
        appendLineClampPoints(lineCountBefore, fittingLineCount);
        if (mayFitWhenTrimmed && fittingLineCount < lineCount)
            clampPoints.append(lineCountBefore + fittingLineCount + 1);
    };

    if (lineClampContainer->childrenInline()) {
        auto [lineCount, fittingLineCount] = lineCountInBlockFormattingContext(lineClampContainer, lineClampContainer, blockSizeLimit);
        appendFittingLineClampPoints(0, lineCount, fittingLineCount, hasTextBoxTrimEnd(lineClampContainer));
        return clampPoints;
    }

    // "A point between two in-flow block-level sibling boxes in the line-clamp container's block formatting context."
    // These sibling boxes may be nested in other block-level boxes of the same block formatting context, so this goes into the
    // children of such boxes. Clamping inside a box that fits does not make it any taller, so every clamp point inside it is
    // possible, even when its content overflows it (e.g. because of its max-height). It returns nothing once it found the box
    // that does not fit, which ends the clamp points, and otherwise whether the content of the parent ends with a line box.
    size_t lineCountBeforeChild = 0;
    // A line in the parent gets its block end trimmed at the clamp point when parentShouldTrimEnd (see shouldTrimEndAtClampPoint).
    auto appendClampPointsForChildren = [&](auto& appendClampPointsForChildren, const RenderBlock& parent, LayoutUnit parentLogicalTop, bool parentFits, bool parentShouldTrimEnd) -> std::optional<bool> {
        auto endsWithLineBox = false;
        for (CheckedPtr child = parent.firstInFlowChildBox(); child; child = child->nextInFlowSiblingBox()) {
            auto childLogicalTop = parentLogicalTop + child->logicalTop();
            auto overflows = !parentFits && childLogicalTop + child->logicalHeight() > blockSizeLimit;
            if (overflows) {
                // A block keeps its set height whatever its content, and its min-height keeps it at least that tall, so no clamp point inside it fits either.
                // A height that behaves as auto (e.g. an indefinite percentage, or min-content) is not a set height: it is the height of the content.
                CheckedRef childStyle = child->style();
                auto fixedMinimumHeight = childStyle->logicalMinHeight().tryFixed();
                auto minimumHeightOverflows = fixedMinimumHeight && childLogicalTop + LayoutUnit { fixedMinimumHeight->resolveZoom(childStyle->usedZoomForLength()) } > blockSizeLimit;
                if (!child->logicalHeightBehavesAsAuto() || minimumHeightOverflows) {
                    // Not even after the first line that only fits when trimmed (see appendFittingLineClampPoints): trimming does not make the block shorter.
                    return { };
                }
            }
            if (CheckedPtr childBlock = dynamicDowncast<RenderBlockFlow>(*child); childBlock && !childBlock->childrenInline() && !childBlock->establishesIndependentFormattingContext()) {
                auto childEndsWithLineBox = appendClampPointsForChildren(appendClampPointsForChildren, *childBlock, childLogicalTop, !overflows, shouldTrimEndAtClampPoint(*childBlock, parentShouldTrimEnd));
                if (!childEndsWithLineBox)
                    return { };
                endsWithLineBox = *childEndsWithLineBox;
            } else {
                auto [lineCount, fittingLineCount] = lineCountInBlockFormattingContext(*child, lineClampContainer, blockSizeLimit);
                if (overflows) {
                    appendFittingLineClampPoints(lineCountBeforeChild, lineCount, fittingLineCount, childBlock && shouldTrimEndAtClampPoint(*childBlock, parentShouldTrimEnd));
                    return { };
                }
                appendLineClampPoints(lineCountBeforeChild, lineCount);
                lineCountBeforeChild += lineCount;
                endsWithLineBox = lineCount;
            }
            // "Ignoring any intervening absolutely positioned elements or element closing boundaries" the last line box of this
            // child immediately precedes the clamp point after it and gets the block ellipsis: that is the clamp point after the line.
            // Without a line box, no line does, and the clamp point is between this child and its next in-flow sibling, if it has one.
            // https://drafts.csswg.org/css-overflow-4/#block-ellipsis
            if (!endsWithLineBox && child->nextInFlowSiblingBox())
                clampPoints.append(CheckedRef<const RenderBox> { *child });
        }
        return endsWithLineBox;
    };
    appendClampPointsForChildren(appendClampPointsForChildren, lineClampContainer, { }, false, hasTextBoxTrimEnd(lineClampContainer));
    return clampPoints;
}

std::optional<size_t> LineClampUpdater::lineCountBeforeRegionBreak(const RenderBlockFlow& blockContainer, LayoutUnit regionBreakLogicalTop)
{
    // The line box that immediately precedes the region break is the last line box or block-level box that starts before it, since closing
    // boundaries are ignored. Its block is found going into the last block-level box that starts before the break, level by level.
    size_t lineCountBefore = 0;
    CheckedPtr<const RenderBlockFlow> block = &blockContainer;
    auto blockLogicalTop = 0_lu;
    while (!block->childrenInline()) {
        CheckedPtr<const RenderBox> lastChildBeforeBreak;
        for (CheckedPtr child = block->firstInFlowChildBox(); child && blockLogicalTop + child->logicalTop() < regionBreakLogicalTop; child = child->nextInFlowSiblingBox()) {
            if (lastChildBeforeBreak)
                lineCountBefore += lineCountInBlockFormattingContext(*lastChildBeforeBreak, blockContainer).first;
            lastChildBeforeBreak = child;
        }
        if (!lastChildBeforeBreak)
            return { };
        block = dynamicDowncast<RenderBlockFlow>(*lastChildBeforeBreak);
        if (!block || isSkippedOverWhileCountingLineBoxes(*block))
            return { };
        blockLogicalTop += block->logicalTop();
    }
    CheckedPtr inlineLayout = block->inlineLayout();
    auto lineCount = inlineLayout ? inlineLayout->lineCountForHeight(regionBreakLogicalTop - blockLogicalTop).first : 0;
    if (!lineCount || block->style().blockEllipsis().isNone())
        return { };
    return lineCountBefore + lineCount;
}

bool LineClampUpdater::hasConstrainedTextWrapContent() const
{
    auto lineClamp = m_blockContainer->view().frameView().layoutContext().layoutState()->lineClamp();
    return lineClamp && lineClamp->hasConstrainedTextWrapContent;
}

void LineClampUpdater::setIsStableTextWrap(bool isStableTextWrap)
{
    auto* layoutState = m_blockContainer->view().frameView().layoutContext().layoutState();
    if (auto lineClamp = layoutState->lineClamp()) {
        lineClamp->isStableTextWrap = isStableTextWrap;
        lineClamp->hasConstrainedTextWrapContent = false;
        layoutState->setLineClamp(lineClamp);
    }
}

void LineClampUpdater::setAutoClampPoint(const AutoClampPoint& clampPoint)
{
    WTF::switchOn(clampPoint, [&](size_t maximumLines) {
        setMaximumLines(maximumLines);
    }, [&](const CheckedRef<const RenderBox>& clampAfterBox) {
        setClampAfterBox(clampAfterBox);
    });
}

// "Any absolutely positioned box which has an invisible box within its containing block chain, and all of its descendants."
static bool isInsideInvisibleBox(const RenderObject& renderer, const RenderElement& invisibleBox)
{
    if (!renderer.isOutOfFlowPositioned())
        return true;
    // The containing block may be an inline box (unlike containingBlock(), container() returns it).
    CheckedPtr containingBlock = renderer.container();
    return containingBlock && (containingBlock == &invisibleBox || containingBlock->isDescendantOf(&invisibleBox));
}

static void setIsForceHiddenByLineClamp(RenderElement& renderer, const RenderElement& invisibleBox, bool isHidden)
{
    renderer.setIsForceHiddenByLineClamp(isHidden);
    // Invisible boxes are not laid out (see skipLayoutForForcedHidden), so a box that becomes visible again needs layout.
    if (!isHidden)
        renderer.setNeedsLayout(MarkingBehavior::OnlyThis);
    for (CheckedRef child : childrenOfType<RenderElement>(renderer)) {
        if (isInsideInvisibleBox(child, invisibleBox))
            setIsForceHiddenByLineClamp(child, invisibleBox, isHidden);
    }
}

static void clearNeedsLayout(RenderObject& renderer, const RenderBox& invisibleBox)
{
    // Descendants first: a block expects the out-of-flow boxes it is the containing block for to be clean by the time it is.
    if (CheckedPtr element = dynamicDowncast<RenderElement>(renderer)) {
        for (CheckedRef child : childrenOfType<RenderObject>(*element)) {
            if (isInsideInvisibleBox(child, invisibleBox)) {
                clearNeedsLayout(child, invisibleBox);
                continue;
            }
            // An absolutely positioned box whose containing block is outside of the invisible box is visible, and it is laid out by its
            // containing block, which is an ancestor of the invisible box. Its parent is not laid out, so it is the one that has to tell
            // the containing block about it.
            if (CheckedPtr outOfFlowBox = dynamicDowncast<RenderBox>(child)) {
                if (CheckedPtr containingBlock = outOfFlowBox->containingBlock())
                    containingBlock->addOutOfFlowBox(*outOfFlowBox);
            }
        }
    }
    renderer.clearNeedsLayout();
}

void LineClampUpdater::skipLayoutForForcedHidden(RenderBox& renderer)
{
    // Like inline content after the clamp point (see InlineFormattingContext::resetBoxGeometriesForDiscardedContent), invisible boxes are not laid out,
    // and "its automatic block size will not take into account any invisible boxes".
    // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
    renderer.setBorderBoxInContainer({ });
    clearNeedsLayout(renderer, renderer);
}

bool LineClampUpdater::isAfterClampPoint(const RenderObject& renderer)
{
    // "Within a line-clamp container, the following boxes and line boxes become invisible boxes:
    // Any in-flow or floating boxes that follow the clamp point in the box tree."
    // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
    auto lineClamp = renderer.view().frameView().layoutContext().layoutState()->lineClamp();
    return lineClamp && lineClamp->shouldDiscardOverflow && !lineClamp->maximumLines;
}

bool LineClampUpdater::isInsideLineClampContainer(const RenderObject& renderer)
{
    auto lineClamp = renderer.view().frameView().layoutContext().layoutState()->lineClamp();
    return lineClamp && lineClamp->shouldDiscardOverflow;
}

std::optional<LayoutRect> LineClampUpdater::blockEndClipRect(const RenderBox& floatBox, const RenderElement& renderer)
{
    if (!floatBox.isClippedByLineClamp())
        return { };
    // The line-clamp container whose block formatting context the float is in.
    auto lineClampContainerForFloat = [&] -> CheckedPtr<const RenderBlockFlow> {
        CheckedPtr formattingContextRoot = floatBox.containingBlock();
        while (formattingContextRoot && !formattingContextRoot->createsNewFormattingContext())
            formattingContextRoot = formattingContextRoot->containingBlock();
        CheckedPtr lineClampContainer = dynamicDowncast<RenderBlockFlow>(formattingContextRoot.get());
        if (!lineClampContainer || !lineClampContainer->establishesLineClampContainer())
            return nullptr;
        return lineClampContainer;
    };
    CheckedPtr lineClampContainer = lineClampContainerForFloat();
    if (!lineClampContainer)
        return { };

    // Within a line-clamp container, floats "must be visually clipped to the unshaped block-end content edge of the line-clamp container".
    // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
    // The renderer may be inside the line-clamp container (e.g. the float itself) or outside of it, so this maps through absolute coordinates.
    auto contentBoxQuad = lineClampContainer->localToAbsoluteQuad(FloatQuad { FloatRect { lineClampContainer->contentBoxRect() } });
    auto contentBoxRect = LayoutRect { renderer.absoluteToLocalQuad(contentBoxQuad).boundingBox() };
    auto clipRect = LayoutRect::infiniteRect();
    switch (lineClampContainer->writingMode().blockDirection()) {
    case FlowDirection::TopToBottom:
        clipRect.shiftMaxYEdgeTo(contentBoxRect.maxY());
        break;
    case FlowDirection::BottomToTop:
        clipRect.shiftYEdgeTo(contentBoxRect.y());
        break;
    case FlowDirection::LeftToRight:
        clipRect.shiftMaxXEdgeTo(contentBoxRect.maxX());
        break;
    case FlowDirection::RightToLeft:
        clipRect.shiftXEdgeTo(contentBoxRect.x());
        break;
    }
    return clipRect;
}

void LineClampUpdater::setIsForcedHidden(RenderElement& renderer, bool isHidden)
{
    if (renderer.isForceHiddenByLineClamp() == isHidden)
        return;
    setIsForceHiddenByLineClamp(renderer, renderer, isHidden);
}


} // namespace WebCore
