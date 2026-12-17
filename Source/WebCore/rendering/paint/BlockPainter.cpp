/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2016 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "BlockPainter.h"

#include "AccessibilityRegionContext.h"
#include "BorderShapePainter.h"
#include "BoxDecorationPainter.h"
#include "DisplayIteratorBox.h"
#include "EventRegion.h"
#include "FormControlPainter.h"
#include "FrameSelection.h"
#include "GraphicsContext.h"
#include "HTMLTextFormControlElement.h"
#include "InlineWalker.h"
#include "LayoutIntegrationFlexLayout.h"
#include "LayoutIntegrationLineLayout.h"
#include "LineClampUpdater.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "Logging.h"
#include "MaskPainter.h"
#include "OutlinePainter.h"
#include "Page.h"
#include "PaintContentsClip.h"
#include "PaintDispatcher.h"
#include "PaintInfo.h"
#include "PaintInfoInlines.h"
#include "PaintOrderIterator.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderListItem.h"
#include "RenderMathMLOperator.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderObjectInlines.h"
#include "RenderSVGText.h"
#include "RenderTextControl.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace Paint {

bool BlockPainter::isExcludedFromNormalFlowPainting(const RenderBox& child)
{
    if (child.isExcludedAndPlacedInBorder() || child.isOutsideListMarker())
        return true;
    if (child.isSkippedContent()) {
        ASSERT(child.isColumnSpanner());
        return true;
    }
    return false;
}

bool BlockPainter::isNonPaintingTraversalPhase(PaintPhase phase)
{
    return phase == PaintPhase::Selection
        || phase == PaintPhase::TextClip
        || phase == PaintPhase::EventRegion
#if ENABLE(ADAPTIVE_DARK_MODE)
        || phase == PaintPhase::AXCustomColorComputeBackdrops
        || phase == PaintPhase::AXCustomColorCollectBackgrounds
#endif
        || phase == PaintPhase::Accessibility;
}

void BlockPainter::adjustPaintInfoForBlockChildren(const RenderBlock& block, PaintInfo& paintInfo)
{
    auto phaseForChildren = [&] {
        switch (paintInfo.phase) {
        case PaintPhase::ChildOutlines:
            return PaintPhase::Outline;
        case PaintPhase::ChildBlockBackgrounds:
            return PaintPhase::ChildBlockBackground;
        default:
            return paintInfo.phase;
        }
    };

    paintInfo.phase = phaseForChildren();
    paintInfo.updateSubtreePaintRootForChildren(&block);

    if (paintInfo.eventRegionContext())
        paintInfo.paintBehavior.add(PaintBehavior::EventRegionIncludeBackground);
}

bool BlockPainter::isVisualContentClippedOut(const DisplayIterator::BlockBox& box, const PaintInfo& paintInfo, const LayoutPoint& adjustedPaintOffset)
{
    CheckedRef block = box.renderer();
    // FIXME: Could eliminate the isDocumentElementRenderer() check if we fix background painting so that the RenderView paints the root's background.
    if (block->isDocumentElementRenderer())
        return false;

    if (paintInfo.paintBehavior.contains(PaintBehavior::CompositedOverflowScrollContent) && block->hasLayer() && block->layer()->usesCompositedScrolling())
        return false;

    auto overflowRect = box.visualOverflowRect();
    overflowRect.moveBy(adjustedPaintOffset);
    return !overflowRect.intersects(paintInfo.rect);
}

void BlockPainter::paintOverflowControls(const RenderBlock& block, const PaintInfo& paintInfo, PaintPhase phase, const LayoutPoint& adjustedPaintOffset)
{
    // Our scrollbar widgets paint exactly when we tell them to, so that they work properly with
    // z-index. We paint after we painted the background/border, so that the scrollbars will
    // sit above the background/border.
    if (phase != PaintPhase::BlockBackground && phase != PaintPhase::ChildBlockBackground)
        return;
    CheckedPtr layer = block.layer();
    if (block.hasNonVisibleOverflow() && layer && layer->scrollableArea() && block.usedStyle().visibility() == UsedVisibility::Visible
        && paintInfo.shouldPaintWithinRoot(block) && !paintInfo.paintRootBackgroundOnly()) {
        protect(layer->scrollableArea())->paintOverflowControls(paintInfo.context(), paintInfo.paintBehavior, roundedIntPoint(adjustedPaintOffset), snappedIntRect(paintInfo.rect));
    }
}

BlockPainter::BlockPainter(const DisplayIterator::BlockBox& root, PaintInfo& paintInfo, const LayoutPoint& origin)
    : m_rootBox(root)
    , m_root(root.renderer())
    , m_paintInfo(paintInfo)
    , m_origin(origin)
{
}

void BlockPainter::pushParent(const RenderBlock* enclosingBlock)
{
    std::optional<PaintInfoState> savedPaintInfoState;
    if (enclosingBlock) {
        savedPaintInfoState = PaintInfoState { m_paintInfo.phase, m_paintInfo.subtreePaintRoot, m_paintInfo.paintBehavior };
        adjustPaintInfoForBlockChildren(*enclosingBlock, m_paintInfo);
    }
    m_parentStack.append({ WTF::move(savedPaintInfoState), m_paintInfo.phase });
}

void BlockPainter::popParent()
{
    auto parent = m_parentStack.takeLast();
    if (auto& state = parent.savedPaintInfoState) {
        m_paintInfo.phase = state->phase;
        m_paintInfo.subtreePaintRoot = state->subtreePaintRoot.get();
        m_paintInfo.paintBehavior = state->paintBehavior;
    }
}

// A stacking container is painted one phase per walk.
static constexpr std::array stackingContainerPhases { PaintPhase::BlockBackground, PaintPhase::ChildBlockBackgrounds, PaintPhase::Float, PaintPhase::Foreground, PaintPhase::Outline };

bool BlockPainter::beginStackingContainer(const RenderBlock& block, const RenderBlock& enclosingBlock, const LayoutPoint& paintOffset, size_t depth)
{
    ASSERT(!block.hasSelfPaintingLayer());

    auto preservePhase = isNonPaintingTraversalPhase(m_paintInfo.phase);
    auto stackingContainer = StackingContainer { depth, { m_paintInfo.phase, m_paintInfo.subtreePaintRoot, m_paintInfo.paintBehavior }, { } };

    if (!is<RenderBlockFlow>(enclosingBlock)) {
        // Grid and flex items paint in the foreground phase of their container, with the paint info
        // for its children. The non-painting traversal phases walk them once with the phase unchanged.
        if (m_paintInfo.phase != PaintPhase::Foreground && !preservePhase)
            return false;
        adjustPaintInfoForBlockChildren(enclosingBlock, m_paintInfo);
        if (!preservePhase) {
            stackingContainer.phaseIndex = 0;
            m_paintInfo.phase = stackingContainerPhases[0];
        }
        m_stackingContainerStack.append(WTF::move(stackingContainer));
        return true;
    }

    // Floats paint in the float phase of their enclosing block flow. The non-painting traversal phases
    // walk them once with the phase unchanged.
    ASSERT(block.isFloating());
    if (m_paintInfo.phase != PaintPhase::Float && !preservePhase)
        return false;
    // Layout skips the floats that line-clamp hides after the clamp point.
    if (block.isForceHiddenByLineClamp())
        return false;

    // The clip rect in the float's own coordinates, moved to where the float's border box paints.
    if (auto clipRect = LineClampUpdater::blockEndClipRect(block, block)) {
        clipRect->moveBy(paintOffset);
        // Like the layer clip rects, this is within the area being painted (and so it is finite, which the conversion to float needs).
        clipRect->intersect(m_paintInfo.rect);
        m_paintInfo.context().save();
        m_paintInfo.context().clip(*clipRect);
        stackingContainer.savedContext = true;
    }

    if (!preservePhase) {
        stackingContainer.phaseIndex = 0;
        m_paintInfo.phase = stackingContainerPhases[0];
    }
    m_stackingContainerStack.append(WTF::move(stackingContainer));
    return true;
}

void BlockPainter::endStackingContainer()
{
    auto stackingContainer = m_stackingContainerStack.takeLast();
    m_paintInfo.phase = stackingContainer.savedPaintInfoState.phase;
    m_paintInfo.subtreePaintRoot = stackingContainer.savedPaintInfoState.subtreePaintRoot.get();
    m_paintInfo.paintBehavior = stackingContainer.savedPaintInfoState.paintBehavior;
    if (stackingContainer.savedContext)
        m_paintInfo.context().restore();
}

void BlockPainter::paintSubtree()
{
    using Event = PaintOrderIterator::Event;

    auto& paintInfo = m_paintInfo;
    // The non-painting traversal phases walk the tree once, so they take the floats after the other children.
    auto floatOrder = isNonPaintingTraversalPhase(paintInfo.phase) ? PaintOrderIterator::FloatOrder::AfterOtherChildren : PaintOrderIterator::FloatOrder::TreeOrder;
    for (auto iterator = PaintOrderIterator { m_rootBox, m_origin, PaintOrderIterator::Direction::Forward, floatOrder }; !iterator.atEnd(); iterator.traverseNext()) {
        CheckedRef block = iterator.block();
        auto paintOffset = iterator.paintOffset();

        if (iterator.event() == Event::EnterBlock) {
            ASSERT(m_parentStack.size() == iterator.depth() - 1);
            // Their parts around the block are painted by paintContentsAndDecorations(), which the walk doesn't use.
            ASSERT(!FormControlPainter::paintsPartsAroundBlock(block));
            CheckedPtr enclosingBlock = iterator.enclosingBlock();
            if (enclosingBlock && isExcludedFromNormalFlowPainting(block)) {
                iterator.skipBlock();
                continue;
            }
            if (CheckedPtr listItem = dynamicDowncast<RenderListItem>(block); listItem && !listItem->logicalHeight() && listItem->hasNonVisibleOverflow()) {
                iterator.skipBlock();
                continue;
            }
            if (iterator.isStackingContainer()) {
                // On a repeated walk the stacking container's own entry is on top. Nested ones are gone by then.
                bool isFirstWalk = m_stackingContainerStack.isEmpty() || m_stackingContainerStack.last().depth != iterator.depth();
                if (isFirstWalk && !beginStackingContainer(block, *enclosingBlock, paintOffset, iterator.depth())) {
                    iterator.skipBlock();
                    continue;
                }
                // The paint info was set up by beginStackingContainer(), with the phase of the walk.
                pushParent(nullptr);
            } else
                pushParent(enclosingBlock.get());
            if (isVisualContentClippedOut(iterator.blockBox(), paintInfo, paintOffset)) {
                popParent();
                // Every walk would be clipped out the same way.
                if (iterator.isStackingContainer())
                    endStackingContainer();
                iterator.skipBlock();
                continue;
            }
            if (hasContentsClip(iterator.blockBox(), paintInfo.phase)) {
                auto phases = contentsClipPhases(paintInfo.phase);
                if (phases.unclippedBefore) {
                    paintInfo.phase = *phases.unclippedBefore;
                    paintContentsAndDecorations(iterator.blockBox(), paintInfo, paintOffset);
                }
                paintInfo.phase = phases.clipped;
                pushContentsClip(iterator.blockBox(), paintInfo, paintOffset);
                parent().pushedClip = true;
            }
            continue;
        }

        ASSERT(m_parentStack.size() == iterator.depth());

        switch (iterator.event()) {
        case Event::EnterBlock:
            ASSERT_NOT_REACHED();
            break;
        case Event::BeforeContents:
            switch (paintBeforeContents(iterator.blockBox(), paintInfo, paintOffset)) {
            case ContentsAction::Paint:
                break;
            case ContentsAction::Skip:
                iterator.skipContents();
                break;
            case ContentsAction::Stop:
                iterator.skipToLeave();
                break;
            }
            break;
        case Event::InlineContent:
            // Inline content gets the block's own paint info. It adjusts it for blocks-in-inline itself.
            paintInlineChildren(block, paintInfo, iterator.scrolledOffset());
            break;
        case Event::Child: {
            auto paintInfoForChild = paintInfoForBlockChildren(block, paintInfo);
            auto paintType = is<RenderBlockFlow>(block) ? PaintBlockType::Block : PaintBlockType::StackingContainer;
            paintChild(block, paintInfo, iterator.childBox(), iterator.childOrigin(), paintInfoForChild, paintType);
            break;
        }
        case Event::AfterContents:
            paintAfterContents(iterator.blockBox(), paintInfo, paintOffset);
            break;
        case Event::LeaveBlock:
            if (parent().pushedClip) {
                popContentsClip(iterator.blockBox(), paintInfo);
                if (auto unclippedAfter = contentsClipPhases(parent().phase).unclippedAfter) {
                    paintInfo.phase = *unclippedAfter;
                    paintContentsAndDecorations(iterator.blockBox(), paintInfo, paintOffset);
                }
                paintInfo.phase = parent().phase;
            }
            paintOverflowControls(block, paintInfo, parent().phase, paintOffset);
            popParent();
            if (iterator.isStackingContainer()) {
                ASSERT(m_stackingContainerStack.last().depth == iterator.depth());
                auto phaseIndex = m_stackingContainerStack.last().phaseIndex;
                if (phaseIndex && ++*phaseIndex < stackingContainerPhases.size()) {
                    m_stackingContainerStack.last().phaseIndex = phaseIndex;
                    paintInfo.phase = stackingContainerPhases[*phaseIndex];
                    iterator.reenterBlock();
                    break;
                }
                endStackingContainer();
            }
            break;
        }
    }
    ASSERT(m_parentStack.isEmpty());
    ASSERT(m_stackingContainerStack.isEmpty());
}

void BlockPainter::paint(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    paintAtOrigin(*DisplayIterator::rootBoxFor(block), paintInfo, paintOffset + toLayoutSize(block.location()));
}

void BlockPainter::paintAtOrigin(const DisplayIterator::BlockBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    CheckedRef block = box.renderer();
    if (CheckedPtr view = dynamicDowncast<RenderView>(block)) {
        ASSERT(view->location().isZero());
        paintView(box, paintInfo, origin);
        return;
    }

    // Inline content is painted the same way with or without the walk, so it only pays off for blocks with block children.
    // List items paint their outside marker in the walk.
    bool hasChildrenToWalk = !block->childrenInline() || is<RenderListItem>(block);
    if (hasChildrenToWalk && PaintOrderIterator::canIterate(block)) {
        BlockPainter { box, paintInfo, origin }.paintSubtree();
        return;
    }

    if (isVisualContentClippedOut(box, paintInfo, origin))
        return;

    paintWithContentsClip(box, paintInfo, origin, [&](PaintInfo& paintInfo) {
        paintContentsAndDecorations(box, paintInfo, origin);
    });

    paintOverflowControls(block, paintInfo, paintInfo.phase, origin);
}

void BlockPainter::paintView(const DisplayIterator::BlockBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedRef view = downcast<RenderView>(box.renderer());
    // If we ever require layout but receive a paint anyway, something has gone horribly wrong.
    ASSERT(!view->needsLayout());
    // RenderViews should never be called to paint with an offset not on device pixels. Where the page scale joins
    // the layer rather than the layout, the backing store grid is the device scale times the page scale, so
    // snapping an integral position to it can land a fraction of a CSS pixel.
    ASSERT(LayoutPoint(IntPoint(paintOffset.x(), paintOffset.y())) == paintOffset
        || (view->documentState().pixelSnappingScaleFactor != view->documentState().deviceScaleFactor && paintOffset.x().abs() < 1 && paintOffset.y().abs() < 1));

    // This avoids painting garbage between columns if there is a column gap.
    Ref frameView = view->frameView();
    if (frameView->pagination().mode != Pagination::Mode::Unpaginated && paintInfo.shouldPaintWithinRoot(view))
        paintInfo.context().fillRect(paintInfo.rect, frameView->baseBackgroundColor());

    paintContentsAndDecorations(box, paintInfo, paintOffset);
}

PaintInfo BlockPainter::paintInfoForBlockChildren(const RenderBlock& block, const PaintInfo& paintInfo)
{
    PaintInfo paintInfoForChildren(paintInfo);
    adjustPaintInfoForBlockChildren(block, paintInfoForChildren);
    return paintInfoForChildren;
}

void BlockPainter::paintContents(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& scrolledOffset)
{
    ASSERT(!isSkippedContentRoot(block));

    if (block.childrenInline())
        paintInlineChildren(block, paintInfo, scrolledOffset);
    else {
        PaintInfo paintInfoForChildren = paintInfoForBlockChildren(block, paintInfo);
        paintChildren(block, paintInfo, scrolledOffset, paintInfoForChildren);
    }
}

void BlockPainter::paintChildren(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& scrolledOffset, PaintInfo& paintInfoForChild)
{
    ASSERT(!isSkippedContentRoot(block));

    // Grids paint with PaintOrderIterator.
    ASSERT(!is<RenderGrid>(block));

    if (is<RenderFlexibleBox>(block)) {
        for (auto child = DisplayIterator::firstChildFor(block); child; child.traverseNextSibling())
            paintChild(block, paintInfo, *child, scrolledOffset + child->offsetInParent(), paintInfoForChild, PaintBlockType::StackingContainer);
        return;
    }

#if ENABLE(MATHML)
    // We skip painting for invisible operators too to avoid some "missing character" glyph to appear if appropriate math fonts are not available.
    if (CheckedPtr mathOperator = dynamicDowncast<RenderMathMLOperator>(block); mathOperator && mathOperator->paintsOperatorInsteadOfChildren())
        return;
    if (CheckedPtr token = dynamicDowncast<RenderMathMLToken>(block); token && token->hasMathVariantGlyph())
        return;
#endif

    // Painting reaches the floats in the Float phase, after the block backgrounds. The non-painting traversal phases walk the tree
    // once, so they take the floats after the other children.
    auto takesFloatsLast = isNonPaintingTraversalPhase(paintInfo.phase);
    for (auto child = DisplayIterator::firstChildFor(block); child; child.traverseNextSibling()) {
        if (takesFloatsLast && child->renderer().isFloating())
            continue;
        paintChild(block, paintInfo, *child, scrolledOffset + child->offsetInParent(), paintInfoForChild);
    }
    if (!takesFloatsLast)
        return;
    for (auto child = DisplayIterator::firstChildFor(block); child; child.traverseNextSibling()) {
        if (child->renderer().isFloating())
            paintChild(block, paintInfo, *child, scrolledOffset + child->offsetInParent(), paintInfoForChild);
    }
}

void BlockPainter::paintChild(const RenderBlock& block, PaintInfo& paintInfo, const DisplayIterator::Box& child, const LayoutPoint& origin, PaintInfo& paintInfoForChild, PaintBlockType paintType)
{
    ASSERT(!isSkippedContentRoot(block));

    CheckedRef renderer = child.renderer();
    if (isExcludedFromNormalFlowPainting(renderer) || renderer->hasSelfPaintingLayer())
        return;
    if (renderer->isFloating()) {
        // Only a RenderBlockFlow places floats.
        if (is<RenderBlockFlow>(block))
            paintFloat(paintInfo, child, origin);
    } else if (paintType == PaintBlockType::StackingContainer)
        Paint::paintAsStackingContainer(child, paintInfoForChild, origin);
    else
        Paint::paint(child, paintInfoForChild, origin);
}

void BlockPainter::paintCarets(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (paintInfo.phase == PaintPhase::Foreground) {
        paintCaret(block, paintInfo, paintOffset, CursorCaret);
        paintCaret(block, paintInfo, paintOffset, DragCaret);
    }
}

void BlockPainter::paintCaret(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset, CaretType type)
{
    auto shouldPaintCaret = [&](const RenderBlock* caretPainter, bool isContentEditable) {
        if (caretPainter != &block)
            return false;

        return isContentEditable || block.pageSettings().caretBrowsingEnabled;
    };

    Ref frame = block.frame();

    switch (type) {
    case CaretType::CursorCaret: {
        CheckedRef selection = frame->selection();
        CheckedPtr caretPainter = selection->caretRendererWithoutUpdatingLayout();
        if (!caretPainter)
            return;

        bool isContentEditable = selection->selection().hasEditableStyle();

        if (shouldPaintCaret(caretPainter.get(), isContentEditable))
            selection->paintCaret(paintInfo.context(), paintOffset);
        break;
    }
    case CaretType::DragCaret: {
        auto& dragCaretController = block.page().dragCaretController();
        CheckedPtr caretPainter = dragCaretController.caretRenderer();
        if (!caretPainter)
            return;

        bool isContentEditable = dragCaretController.isContentEditable();
        if (shouldPaintCaret(caretPainter.get(), isContentEditable))
            dragCaretController.paintDragCaret(frame.ptr(), paintInfo.context(), paintOffset);

        break;
    }
    }
}

static void paintDebugBoxShadowIfApplicable(const RenderBlock& block, GraphicsContext& context, const LayoutRect& paintRect)
{
    // FIXME: Use a more generic, modern-layout wide setting instead.
    if (!block.pageSettings().legacyLineLayoutVisualCoverageEnabled)
        return;

    if (!is<RenderFlexibleBox>(block))
        return;

    constexpr size_t shadowExtent = 3;
    GraphicsContextStateSaver stateSaver(context);

    auto shadowRect = paintRect;
    shadowRect.inflate(shadowExtent);
    context.clip(shadowRect);
    context.setDropShadow({ { -shadowRect.width(), 0 }, 30, SRGBA<uint8_t> { 0, 180, 230, 200 }, ShadowRadiusMode::Default });
    context.clipOut(paintRect);
    shadowRect.move(shadowRect.width(), 0);
    context.fillRect(shadowRect, Color::black);
}

void BlockPainter::paintContentsAndDecorations(const DisplayIterator::BlockBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedRef block = box.renderer();
    bool paintsFormControlParts = FormControlPainter::paintsPartsAroundBlock(block);
    if (paintsFormControlParts && !FormControlPainter::paintBeforeBlock(box, paintInfo, paintOffset))
        return;

    auto action = paintBeforeContents(box, paintInfo, paintOffset);
    if (action != ContentsAction::Stop) {
        if (action == ContentsAction::Paint)
            paintContents(block, paintInfo, scrolledPaintOffset(block, paintOffset));
        paintAfterContents(box, paintInfo, paintOffset);
    }

    if (paintsFormControlParts)
        FormControlPainter::paintAfterBlock(box, paintInfo, paintOffset);
}

LayoutPoint BlockPainter::scrolledPaintOffset(const RenderBlock& block, const LayoutPoint& paintOffset)
{
    // Adjust our painting position if we're inside a scrolled layer (e.g., an overflow:auto div).
    LayoutPoint scrolledOffset = paintOffset;
    scrolledOffset.moveBy(-block.scrollPosition());
    return scrolledOffset;
}

// The outside marker of a list item is excluded from its normal flow. It paints as a stacking container before the list item's own painting.
static void paintOutsideListMarker(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedPtr listItem = dynamicDowncast<RenderListItem>(block);
    CheckedPtr marker = listItem ? listItem->outsideMarker() : nullptr;
    if (!marker || marker->hasSelfPaintingLayer())
        return;
    auto markerBox = DisplayIterator::boxFor(*marker);
    Paint::paintAsStackingContainer(*markerBox, paintInfo, paintOffset + markerBox->offsetInParent());
}

BlockPainter::ContentsAction BlockPainter::paintBeforeContents(const DisplayIterator::BlockBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedRef block = box.renderer();
    paintOutsideListMarker(block, paintInfo, paintOffset);

    PaintPhase paintPhase = paintInfo.phase;
    auto shouldPaintContent = !isSkippedContentRoot(block);

    // 1. paint background, borders etc
    if ((paintPhase == PaintPhase::BlockBackground || paintPhase == PaintPhase::ChildBlockBackground) && block->usedStyle().visibility() == UsedVisibility::Visible) {
        if (block->hasVisibleBoxDecorations())
            BoxDecorationPainter { box, paintInfo, paintOffset }.paintBoxDecorations();
        paintDebugBoxShadowIfApplicable(block, paintInfo.context(), { paintOffset, box.borderBoxSize() });
    }

    // Paint legends just above the border before we scroll or clip.
    if (shouldPaintContent && (paintPhase == PaintPhase::BlockBackground || paintPhase == PaintPhase::ChildBlockBackground || paintPhase == PaintPhase::Selection))
        paintExcludedChildrenInBorder(block, paintInfo, paintOffset);

    if (paintPhase == PaintPhase::Mask && block->usedStyle().visibility() == UsedVisibility::Visible) {
        MaskPainter { box, paintInfo, paintOffset }.paintMask();
        return ContentsAction::Stop;
    }

    if (paintPhase == PaintPhase::ClippingMask && block->usedStyle().visibility() == UsedVisibility::Visible) {
        MaskPainter { box, paintInfo, paintOffset }.paintClippingMask();
        return ContentsAction::Stop;
    }

    // If just painting the root background, then return.
    if (paintInfo.paintRootBackgroundOnly())
        return ContentsAction::Stop;

    if (paintPhase == PaintPhase::Accessibility)
        protect(paintInfo.accessibilityRegionContext())->takeBounds(block, paintOffset);

#if ENABLE(ADAPTIVE_DARK_MODE)
    if (paintPhase == PaintPhase::AXCustomColorCollectBackgrounds)
        protect(paintInfo.axCustomColorBackdropContext())->recordBackdrop(block, FloatRect { LayoutRect(paintOffset, box.borderBoxSize()) }, paintInfo.paintBehavior);
#endif

    if (paintPhase == PaintPhase::EventRegion) {
        auto borderRect = LayoutRect(paintOffset, box.borderBoxSize());

        Ref document = block->document();
        CheckedPtr eventRegionContext = paintInfo.eventRegionContext();
        if (paintInfo.paintBehavior.contains(PaintBehavior::EventRegionIncludeBackground) && block->visibleToHitTesting()) {
            auto borderShape = BorderShapePainter::shapeForBorderRect(block->usedStyle(), borderRect);
            LOG_WITH_STREAM(EventRegions, stream << "RenderBlock " << block << " uniting region " << borderShape.deprecatedRoundedRect() << " event listener types " << block->style().eventListenerRegionTypes());
            bool overrideUserModifyIsEditable = block->isRenderTextControl() && protect(downcast<RenderTextControl>(block).textFormControlElement())->isInnerTextElementEditable();
            eventRegionContext->unite(borderShape.deprecatedPixelSnappedRoundedRect(block->documentState().deviceScaleFactor), block, protect(block->style()), overrideUserModifyIsEditable);
        }

        if (!paintInfo.paintBehavior.contains(PaintBehavior::EventRegionIncludeForeground))
            return ContentsAction::Stop;

        bool needsTraverseDescendants = block->hasVisualOverflow() || block->containsFloats() || !eventRegionContext->contains(enclosingIntRect(borderRect)) || block->view().needsEventRegionUpdateForNonCompositedFrame();
        LOG_WITH_STREAM(EventRegions, stream << "RenderBlock " << block << " needsTraverseDescendants for event region: hasVisualOverflow: " << block->hasVisualOverflow() << " containsFloats: "
            << block->containsFloats() <<  " border box is outside current region: " << !eventRegionContext->contains(enclosingIntRect(borderRect)) << " needsEventRegionUpdateForNonCompositedFrame:" << block->view().needsEventRegionUpdateForNonCompositedFrame());
#if ENABLE(TOUCH_ACTION_REGIONS)
        needsTraverseDescendants |= document->mayHaveElementsWithNonAutoTouchAction();
        LOG_WITH_STREAM(EventRegions, stream << "  may have touch-action elements: " << document->mayHaveElementsWithNonAutoTouchAction());
#endif
#if ENABLE(WHEEL_EVENT_REGIONS)
        needsTraverseDescendants |= document->hasWheelEventHandlers() || document->mayHaveListBoxes();
        LOG_WITH_STREAM(EventRegions, stream << "  has wheel event handlers: " << document->hasWheelEventHandlers() << " may have list boxes: " << document->mayHaveListBoxes());
#endif
#if ENABLE(CONTROL_TRACKING_REGIONS)
        bool mayHaveControlTrackingRegions = document->mayHaveControlTrackingRegions() && document->settings().controlTouchTrackingEnabled();
        needsTraverseDescendants |= mayHaveControlTrackingRegions;
        LOG_WITH_STREAM(EventRegions, stream << "  may have control tracking regions: " << mayHaveControlTrackingRegions);
#endif

#if ENABLE(EDITABLE_REGION)
        // We treat the entire text control as editable to match users' expectation even
        // though it's actually the inner text element of the control that is editable.
        // So, no need to traverse to find the inner text element in this case.
        if (!block->isRenderTextControl()) {
            needsTraverseDescendants |= document->mayHaveEditableElements() && protect(block->page())->shouldBuildEditableRegion();
            LOG_WITH_STREAM(EventRegions, stream << "  needs editable event region: " << (document->mayHaveEditableElements() && block->page().shouldBuildEditableRegion()));
        }
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
        needsTraverseDescendants |= block->page().shouldBuildInteractionRegions();
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
        ASSERT_IMPLIES(!needsTraverseDescendants, !block->hasVisualOverflow() && !block->containsFloats());

        // Skip traversing descendants of this block when building event regions if:
        //
        // 1. This block has no visual overflow or floats, so all descendants paint inside its
        //    border box.
        // 2. No descendant is a touch event target (e.g. an element with its own touch listener).
        //    Since listener types are inherited, every descendant has this block's touch listener
        //    types, and we don't have to traverse descendants to discover differing types.
        // 3. The touch listener regions already cover the clipped border box for those types. By
        //    (1) and (2), they then also cover each descendant's touch rect, so we don't have to
        //    traverse descendants to discover their touch rects.
        if (!needsTraverseDescendants && document->shouldUseTouchEventRegions() && document->hasTouchEventHandlers()) {
            needsTraverseDescendants = eventRegionContext->mayHaveDescendantTouchEventTargets(block)
                || !eventRegionContext->touchEventListenerRegionsContain(enclosingIntRect(borderRect), block->style().eventListenerRegionTypes());
            LOG_WITH_STREAM(EventRegions, stream << "  needs to traverse descendants for touch event listeners: " << needsTraverseDescendants);
        }
#endif

        if (!needsTraverseDescendants)
            return ContentsAction::Stop;
    }

    auto scrolledOffset = scrolledPaintOffset(block, paintOffset);

    // Column rules need to account for scrolling and clipping.
    // FIXME: Clipping of column rules does not work. We will need a separate paint phase for column rules I suspect in order to get
    // clipping correct (since it has to paint as background but is still considered "contents").
    if ((paintPhase == PaintPhase::BlockBackground || paintPhase == PaintPhase::ChildBlockBackground) && block->usedStyle().visibility() == UsedVisibility::Visible)
        paintColumnRules(block, paintInfo, scrolledOffset);

    // Done with backgrounds, borders and column rules.
    if (paintPhase == PaintPhase::BlockBackground)
        return ContentsAction::Stop;

    if (!shouldPaintContent || paintPhase == PaintPhase::SelfOutline)
        return ContentsAction::Skip;
    return ContentsAction::Paint;
}

void BlockPainter::paintAfterContents(const DisplayIterator::BlockBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedRef block = box.renderer();
    PaintPhase paintPhase = paintInfo.phase;
    auto shouldPaintContent = !isSkippedContentRoot(block);
    auto scrolledOffset = scrolledPaintOffset(block, paintOffset);

    // 3. paint selection
    if (!block->documentState().printing) {
        // Fill in gaps in selection on lines, between blocks and "empty space" when content is skipped.
        block->paintSelection(paintInfo, scrolledOffset);
    }

    // 5. paint outline.
    if ((paintPhase == PaintPhase::Outline || paintPhase == PaintPhase::SelfOutline) && block->hasOutline() && block->usedStyle().visibility() == UsedVisibility::Visible)
        OutlinePainter { paintInfo }.paintOutline(block, LayoutRect(paintOffset, box.borderBoxSize()));

    // 7. paint caret.
    // If the caret's node's render object's containing block is this block, and the paint action is PaintPhase::Foreground,
    // then paint the caret.
    if (shouldPaintContent)
        paintCarets(block, paintInfo, paintOffset);
}

void BlockPainter::paintExcludedChildrenInBorder(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (!block.isFieldset())
        return;

    CheckedPtr box = block.findFieldsetLegend();
    if (!box || !box->isExcludedFromNormalLayout() || box->hasSelfPaintingLayer())
        return;

    auto legendBox = DisplayIterator::boxFor(*box);
    Paint::paintAsStackingContainer(*legendBox, paintInfo, paintOffset + legendBox->offsetInParent());
}

void BlockPainter::paintColumnRules(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& scrolledOffset)
{
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(block);
    if (!blockFlow || !blockFlow->multiColumnFlow() || paintInfo.context().paintingDisabled())
        return;

    for (auto child = DisplayIterator::firstChildFor(*blockFlow); child; child.traverseNextSibling()) {
        if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(child->renderer()))
            columnSet->paintColumnRules(paintInfo, scrolledOffset + child->offsetInParent());
    }
}

void BlockPainter::paintFloat(PaintInfo& paintInfo, const DisplayIterator::Box& floatDisplayBox, const LayoutPoint& origin)
{
    CheckedRef floatBox = floatDisplayBox.renderer();
    ASSERT(floatBox->isFloating() && !floatBox->hasSelfPaintingLayer());

    auto preservePhase = isNonPaintingTraversalPhase(paintInfo.phase);
    if (paintInfo.phase != PaintPhase::Float && !preservePhase)
        return;
    // Layout skips the floats that line-clamp hides after the clamp point.
    if (floatBox->isForceHiddenByLineClamp())
        return;

    GraphicsContextStateSaver stateSaver(paintInfo.context(), false);

    auto clipBlockEndIfNeeded = [&] {
        // The clip rect in the float's own coordinates, moved to where the float's border box paints.
        auto clipRect = LineClampUpdater::blockEndClipRect(floatBox, floatBox);
        if (!clipRect)
            return;
        clipRect->moveBy(origin);
        // Like the layer clip rects, this is within the area being painted (and so it is finite, which the conversion to float needs).
        clipRect->intersect(paintInfo.rect);
        stateSaver.save();
        paintInfo.context().clip(*clipRect);
    };
    clipBlockEndIfNeeded();

    if (preservePhase) {
        Paint::paint(floatDisplayBox, paintInfo, origin);
        return;
    }
    // "Paint a stacking context given |root| and |canvas|, treating |root| as if it created a new stacking context" (css-position-4, paint a stacking container).
    auto paintInfoForFloat = PaintInfo { paintInfo };

    paintInfoForFloat.phase = PaintPhase::BlockBackground;
    Paint::paint(floatDisplayBox, paintInfoForFloat, origin);

    paintInfoForFloat.phase = PaintPhase::ChildBlockBackgrounds;
    Paint::paint(floatDisplayBox, paintInfoForFloat, origin);

    paintInfoForFloat.phase = PaintPhase::Float;
    Paint::paint(floatDisplayBox, paintInfoForFloat, origin);

    paintInfoForFloat.phase = PaintPhase::Foreground;
    Paint::paint(floatDisplayBox, paintInfoForFloat, origin);

    paintInfoForFloat.phase = PaintPhase::Outline;
    Paint::paint(floatDisplayBox, paintInfoForFloat, origin);
}

void BlockPainter::paintInlineChildren(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& scrolledOffset)
{
    ASSERT(block.childrenInline());

    if (CheckedPtr svgText = dynamicDowncast<RenderSVGText>(block)) {
        protect(mutableSVGRenderer(*svgText))->paintInlineChildren(paintInfo, scrolledOffset);
        return;
    }

    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(block);
    if (!blockFlow)
        return;

    CheckedPtr inlineLayout = blockFlow->inlineLayout();
    if (!inlineLayout)
        return;

    if (paintInfo.phase == PaintPhase::Float && inlineLayout->hasFloats()) {
        paintFloatsAndBlockLevelContentInInline(block, paintInfo, scrolledOffset, *inlineLayout);
        return;
    }

    inlineLayout->paint(paintInfo, scrolledOffset);

    if (isNonPaintingTraversalPhase(paintInfo.phase) && inlineLayout->hasFloats()) {
        for (auto& child : inlineLayout->floatsAndBlockLevelBoxesInTreeOrder()) {
            if (child->isFloating() && !child->hasSelfPaintingLayer()) {
                auto floatBox = DisplayIterator::boxInFormattingContextFor(*blockFlow, child);
                paintFloat(paintInfo, *floatBox, scrolledOffset + floatBox->offsetInParent());
            }
        }
    }
}

void BlockPainter::paintBlockLevelContentInInline(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    ASSERT(block.childrenInline());

    PaintInfo paintInfoForChildren = paintInfoForBlockChildren(block, paintInfo);

    for (auto walker = InlineWalker(downcast<RenderBlockFlow>(block)); !walker.atEnd(); walker.advance()) {
        CheckedPtr child = dynamicDowncast<RenderBox>(walker.current());
        // paintInlineChildren() paints the floats.
        if (!child || child->isFloating())
            continue;
        auto childBox = DisplayIterator::boxInFormattingContextFor(downcast<RenderBlockFlow>(block), *child);
        paintChild(block, paintInfo, *childBox, paintOffset + childBox->offsetInParent(), paintInfoForChildren);
    }
}

void BlockPainter::paintFloatsAndBlockLevelContentInInline(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& scrolledOffset, const LayoutIntegration::LineLayout& inlineLayout)
{
    ASSERT(paintInfo.phase == PaintPhase::Float);

    PaintInfo paintInfoForChildren = paintInfoForBlockChildren(block, paintInfo);

    for (auto& child : inlineLayout.floatsAndBlockLevelBoxesInTreeOrder()) {
        // Like InlineContentPainter.
        if (!child->isFloating() && !paintInfo.shouldPaintWithinRoot(child))
            continue;
        auto childBox = DisplayIterator::boxInFormattingContextFor(downcast<RenderBlockFlow>(block), child);
        paintChild(block, paintInfo, *childBox, scrolledOffset + childBox->offsetInParent(), paintInfoForChildren);
    }
}

} // namespace Paint
} // namespace WebCore
