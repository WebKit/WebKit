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

#include "config.h"
#include "BlockHitTester.h"

#include "BlockPaintOrderIterator.h"
#include "BoxHitTester.h"
#include "DisplayIteratorBox.h"
#include "FormControlHitTester.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "LayoutIntegrationLineLayout.h"
#include "LocalFrameViewInlines.h"
#include "PaintContentsClip.h"
#include "PaintDispatcher.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderFragmentedFlow.h"
#include "RenderGrid.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderListBox.h"
#include "RenderListItem.h"
#include "RenderSVGText.h"
#include "RenderView.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace Paint {

BlockHitTester::BlockHitTester(const DisplayIterator::BlockBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin, HitTestAction action)
    : m_box(box)
    , m_block(box.renderer())
    , m_request(request)
    , m_result(result)
    , m_location(location)
    , m_origin(origin)
    , m_action(action)
{
}

static HitTestAction actionForChildren(HitTestAction action)
{
    return action == HitTestAction::ChildBlockBackgrounds ? HitTestAction::ChildBlockBackground : action;
}

// A stacking container is hit tested one action per walk, in the reverse of the order it paints in.
static constexpr std::array stackingContainerActions { HitTestAction::Foreground, HitTestAction::Float, HitTestAction::ChildBlockBackgrounds, HitTestAction::BlockBackground };

static bool isBackgroundAction(HitTestAction action)
{
    return action == HitTestAction::BlockBackground || action == HitTestAction::ChildBlockBackground;
}

bool BlockHitTester::hitTest(const RenderBlock& block, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    return hitTestAtOrigin(*DisplayIterator::rootBoxFor(block), request, result, location, accumulatedOffset + toLayoutSize(block.location()), action);
}

bool BlockHitTester::hitTestAtOrigin(const DisplayIterator::BlockBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin, HitTestAction action)
{
    if (is<RenderFragmentedFlow>(box.renderer())) {
        // A fragmented flow has no DOM node. Leave the hit to an ancestor unless a descendant is hit.
        if (action == HitTestAction::BlockBackground)
            return false;
        return hitTestBlockOrSubtree(box, request, result, location, origin, action) && result.innerNode();
    }
    return hitTestBlockOrSubtree(box, request, result, location, origin, action);
}

bool BlockHitTester::hitTestBlockOrSubtree(const DisplayIterator::BlockBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef block = box.renderer();
    if (BlockPaintOrderIterator::canIterate(block))
        return BlockHitTester { box, request, result, location, origin, action }.hitTestSubtree();
    return hitTestBlock(box, request, result, location, origin, action);
}

bool BlockHitTester::isPointInOverflowControl(const RenderBlock& block, HitTestResult& result, const LayoutPoint& locationInContainer, const LayoutPoint& origin)
{
    if (CheckedPtr listBox = dynamicDowncast<RenderListBox>(block))
        return FormControlHitTester::isPointInListBoxScrollbar(*listBox, result, locationInContainer, origin);

    if (!block.scrollsOverflow())
        return false;
    if (CheckedPtr scrollableArea = block.layer() ? block.layer()->scrollableArea() : nullptr)
        return scrollableArea->hitTestOverflowControls(result, roundedIntPoint(locationInContainer - toLayoutSize(origin)));
    return false;
}

bool BlockHitTester::hitTestBlock(const DisplayIterator::BlockBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef block = box.renderer();
    auto localOffset = toLayoutSize(origin);

    // Check if we need to do anything at all.
    if (!BoxHitTester::hitTestVisualOverflow(box, location, origin))
        return false;

    if (isBackgroundAction(action) && block->visibleToHitTesting(request) && isPointInOverflowControl(block, result, location.point(), origin)) {
        block->updateHitTestResult(result, location.point() - localOffset);
        // FIXME: isPointInOverflowControl() doesn't handle rect-based tests yet.
        if (result.addNodeToListBasedTestResult(protect(block->nodeForHitTest()).get(), request, location) == HitTestProgress::Stop)
            return true;
    }

    if (!BoxHitTester::hitTestClipPath(box, location, origin))
        return false;

    if (!isSkippedContentRoot(block)) {
        // If we have clipping, then we can't have any spillout.
        bool checkChildren = !clipsContents(box, ContentsClipUse::HitTesting) || (location.intersects(contentsClipRect(box, origin, ContentsClipUse::HitTesting)) && BoxHitTester::hitTestContentsClipShape(box, location, origin));
        if (checkChildren && hitTestChildren(box, request, result, location, origin, action))
            return true;

        if (!checkChildren && hitTestExcludedChildrenInBorder(block, request, result, location, origin, action))
            return true;
    }

    if (!BoxHitTester::hitTestBorderContour(box, location, origin))
        return false;

    // Now hit test our background
    if (isBackgroundAction(action)) {
        auto boundsRect = BoxHitTester::hitTestableBorderBounds(box, LayoutRect(origin, box.borderBoxSize()));
        if (block->visibleToHitTesting(request) && location.intersects(boundsRect)) {
            block->updateHitTestResult(result, box.physicalToBlockStartRelative(location.point() - localOffset));
            if (result.addNodeToListBasedTestResult(protect(block->nodeForHitTest()).get(), request, location, boundsRect) == HitTestProgress::Stop)
                return true;
        }
    }

    return false;
}

bool BlockHitTester::hitTestChildren(const DisplayIterator::BlockBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& adjustedLocation, HitTestAction action)
{
    CheckedRef block = box.renderer();
    ASSERT(!isSkippedContentRoot(block));
    // Grids hit test with BlockPaintOrderIterator.
    ASSERT(!is<RenderGrid>(block));

    if (CheckedPtr flexBox = dynamicDowncast<RenderFlexibleBox>(block))
        return flexBox->flexLayout().hitTest(request, result, location, adjustedLocation, action);

    // Hit test descendants first.
    auto localOffset = toLayoutSize(adjustedLocation);
    auto scrolledOffset = localOffset - toLayoutSize(block->scrollPosition());

    if (hitTestContents(block, request, result, location, toLayoutPoint(scrolledOffset), action)) {
        block->updateHitTestResult(result, box.physicalToBlockStartRelative(location.point() - localOffset));
        return true;
    }
    return false;
}

bool BlockHitTester::hitTestContents(const RenderBlock& block, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& scrolledOffset, HitTestAction action)
{
    if (block.childrenInline() && !block.isRenderTable()) {
        if (block.style().isSkippedRootOrSkippedContent())
            return false;
        return hitTestInlineChildren(block, request, result, location, scrolledOffset, action);
    }

    for (auto child = DisplayIterator::lastChildFor(block); child; child.traversePreviousSibling()) {
        if (hitTestChild(block, *child, request, result, location, scrolledOffset + child->offsetInParent(), action, HitTestBlockType::Block))
            return true;
    }
    return false;
}

bool BlockHitTester::hitTestInlineChildren(const RenderBlock& block, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& scrolledOffset, HitTestAction action)
{
    ASSERT(block.childrenInline());

    if (CheckedPtr svgText = dynamicDowncast<RenderSVGText>(block))
        return protect(mutableSVGRenderer(*svgText))->hitTestInlineChildren(request, result, location, scrolledOffset, action);

    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(block);
    CheckedPtr inlineLayout = blockFlow ? blockFlow->inlineLayout() : nullptr;
    if (!inlineLayout)
        return false;

    if (action == HitTestAction::Float && inlineLayout->hasFloats()) {
        // The floats and blocks-in-inline, in the reverse of the order they paint in.
        for (auto& child : inlineLayout->floatsAndBlockLevelBoxesInTreeOrder() | std::views::reverse) {
            if (child->hasSelfPaintingLayer())
                continue;
            auto childBox = DisplayIterator::boxInFormattingContextFor(*blockFlow, child);
            auto origin = scrolledOffset + childBox->offsetInParent();
            if (child->isFloating() ? hitTestFloat(block, *childBox, request, result, location, origin) : Paint::hitTest(*childBox, request, result, location, origin, action))
                return true;
        }
        return false;
    }

    return inlineLayout->hitTest(request, result, location, scrolledOffset, action);
}

bool BlockHitTester::hitTestChild(const RenderBlock& block, const DisplayIterator::UnfragmentedBox& child, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin, HitTestAction action, HitTestBlockType hitTestType)
{
    CheckedRef renderer = child.renderer();
    if (renderer->hasSelfPaintingLayer())
        return false;
    // A stacking container is hit tested all actions at once, in the foreground action of its container.
    if (hitTestType == HitTestBlockType::StackingContainer)
        return action == HitTestAction::Foreground && hitTestAllActions(child, request, result, location, origin);
    if (renderer->isFloating()) {
        // Only a RenderBlockFlow places floats.
        return action == HitTestAction::Float && is<RenderBlockFlow>(block) && hitTestFloat(block, child, request, result, location, origin);
    }
    return Paint::hitTest(child, request, result, location, origin, actionForChildren(action));
}

bool BlockHitTester::hitTestFloat(const RenderBlock& block, const DisplayIterator::UnfragmentedBox& floatDisplayBox, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& origin)
{
    CheckedRef floatBox = floatDisplayBox.renderer();
    ASSERT(floatBox->isFloating() && !floatBox->hasSelfPaintingLayer());

    // Layout skips the floats that line-clamp hides after the clamp point.
    if (floatBox->isForceHiddenByLineClamp())
        return false;

    auto adjustedOrigin = origin;
    if (CheckedPtr renderView = dynamicDowncast<RenderView>(block))
        adjustedOrigin += toLayoutSize(protect(renderView->frameView())->scrollPosition());

    // A float is hit tested all actions at once.
    if (!hitTestAllActions(floatDisplayBox, request, result, location, adjustedOrigin))
        return false;
    block.updateHitTestResult(result, location.point() - toLayoutSize(adjustedOrigin) + floatDisplayBox.blockStartRelativeOffsetInParent());
    return true;
}

bool BlockHitTester::hitTestExcludedChildrenInBorder(const RenderBlock& block, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& location, const LayoutPoint& adjustedLocation, HitTestAction action)
{
    if (!block.isFieldset())
        return false;

    CheckedPtr legend = block.findFieldsetLegend();
    if (!legend || !legend->isExcludedFromNormalLayout() || legend->hasSelfPaintingLayer())
        return false;

    auto legendBox = DisplayIterator::boxFor(*legend);
    return Paint::hitTest(*legendBox, request, result, location, adjustedLocation + legendBox->offsetInParent(), actionForChildren(action));
}

// A fieldset's legend is not a grid or flex item. It paints beneath them, so it is hit tested after them.
bool BlockHitTester::hitTestLegendAfterItems(const DisplayIterator::BlockBox& box, HitTestAction action, const LayoutPoint& adjustedLocation)
{
    CheckedRef container = box.renderer();
    if (is<RenderGrid>(container))
        return hitTestExcludedChildrenInBorder(container, m_request, m_result, m_location, adjustedLocation, action);

    // FIXME: Grid and flex containers hit test the legend differently. Grid does it in every action, without the
    // scroll offset. Flex does it below. They should do the same.
    // A flex container hits its legend in the foreground action, with all actions at once.
    if (action != HitTestAction::Foreground || !container->isFieldset())
        return false;
    CheckedPtr legend = container->findFieldsetLegend();
    if (!legend || !legend->isExcludedFromNormalLayout() || legend->hasSelfPaintingLayer())
        return false;
    auto scrolledOffset = container->hasNonVisibleOverflow() ? adjustedLocation - toLayoutSize(container->scrollPosition()) : adjustedLocation;
    auto legendBox = DisplayIterator::boxFor(*legend);
    if (!hitTestAllActions(*legendBox, m_request, m_result, m_location, scrolledOffset + legendBox->offsetInParent()))
        return false;
    container->updateHitTestResult(m_result, box.physicalToBlockStartRelative(toLayoutPoint(m_location.point() - adjustedLocation)));
    return true;
}

// The outside marker of a list item is excluded from its normal flow and from its visual overflow. It is hit tested
// after the list item, with the same action, also when the list item itself is skipped.
bool BlockHitTester::hitTestOutsideListMarker(const RenderBlock& block, HitTestAction action, const LayoutPoint& adjustedLocation)
{
    CheckedPtr listItem = dynamicDowncast<RenderListItem>(block);
    CheckedPtr marker = listItem ? listItem->outsideMarker() : nullptr;
    if (!marker || marker->hasSelfPaintingLayer())
        return false;
    auto markerBox = DisplayIterator::boxFor(*marker);
    return Paint::hitTest(*markerBox, m_request, m_result, m_location, adjustedLocation + markerBox->offsetInParent(), action);
}

bool BlockHitTester::hitTestSubtree()
{
    using Event = BlockPaintOrderIterator::Event;

    auto iterator = BlockPaintOrderIterator { m_box, m_origin, BlockPaintOrderIterator::Direction::Reverse };

    // On a hit, each block whose contents contain it updates the result, innermost first,
    // like the recursive code does while unwinding.
    auto updateEnclosingBlocks = [&](size_t count) {
        for (size_t index = count; index--;) {
            CheckedRef block = iterator.blockAt(index);
            if (index + 1 < iterator.depth() && iterator.isStackingContainerAt(index + 1) && is<RenderBlockFlow>(block)) {
                // A float without a node for the hit leaves it to its enclosing block, with the location relative
                // to the float. The first update to set a node wins, so this comes before the one below.
                CheckedRef floatBox = iterator.blockAt(index + 1);
                block->updateHitTestResult(m_result, m_location.point() - toLayoutSize(iterator.paintOffsetAt(index + 1) - toLayoutSize(floatBox->location())));
            }
            auto localOffset = toLayoutSize(iterator.paintOffsetAt(index));
            block->updateHitTestResult(m_result, iterator.blockBoxAt(index).physicalToBlockStartRelative(m_location.point() - localOffset));
        }
    };

    for (; !iterator.atEnd(); iterator.traverseNext()) {
        ASSERT(m_parentStack.size() == iterator.depth() - (iterator.event() == Event::EnterBlock ? 1 : 0));
        CheckedRef block = iterator.block();
        auto adjustedLocation = iterator.paintOffset();
        auto localOffset = toLayoutSize(adjustedLocation);
        auto depth = iterator.depth();

        switch (iterator.event()) {
        case Event::EnterBlock: {
            auto action = m_parentStack.isEmpty() ? m_action : actionForChildren(parent().action);
            if (iterator.isStackingContainer()) {
                bool isFirstWalk = m_stackingContainerStack.isEmpty() || m_stackingContainerStack.last().depth != depth;
                if (isFirstWalk) {
                    auto shouldHitTest = [&] {
                        // Floats are hit tested in the float action of their enclosing block flow. Line-clamp hides the ones after the clamp point.
                        if (is<RenderBlockFlow>(iterator.enclosingBlock()))
                            return action == HitTestAction::Float && !block->isForceHiddenByLineClamp();
                        // Grid and flex items are hit tested in the foreground action of their container.
                        return action == HitTestAction::Foreground;
                    };
                    if (!shouldHitTest()) {
                        iterator.skipBlock();
                        break;
                    }
                    m_stackingContainerStack.append({ depth });
                }
                action = stackingContainerActions[m_stackingContainerStack.last().actionIndex];
            }

            // Returns true on a hit on the outside list marker.
            auto skipBlock = [&] {
                // Every walk would be skipped the same way.
                if (iterator.isStackingContainer())
                    m_stackingContainerStack.removeLast();
                iterator.skipBlock();
                return hitTestOutsideListMarker(block, action, adjustedLocation);
            };

            if (!BoxHitTester::hitTestVisualOverflow(iterator.blockBox(), m_location, adjustedLocation)) {
                if (skipBlock()) {
                    updateEnclosingBlocks(depth - 1);
                    return true;
                }
                break;
            }

            if (isBackgroundAction(action) && block->visibleToHitTesting(m_request) && isPointInOverflowControl(block, m_result, m_location.point(), adjustedLocation)) {
                block->updateHitTestResult(m_result, m_location.point() - localOffset);
                // FIXME: isPointInOverflowControl() doesn't handle rect-based tests yet.
                if (m_result.addNodeToListBasedTestResult(protect(block->nodeForHitTest()).get(), m_request, m_location) == HitTestProgress::Stop) {
                    updateEnclosingBlocks(depth - 1);
                    return true;
                }
            }

            if (!BoxHitTester::hitTestClipPath(iterator.blockBox(), m_location, adjustedLocation)) {
                if (skipBlock()) {
                    updateEnclosingBlocks(depth - 1);
                    return true;
                }
                break;
            }

            bool shouldHitTestContent = !isSkippedContentRoot(block);
            // If we have clipping, then we can't have any spillout.
            bool checkChildren = !clipsContents(iterator.blockBox(), ContentsClipUse::HitTesting) || (m_location.intersects(contentsClipRect(iterator.blockBox(), adjustedLocation, ContentsClipUse::HitTesting)) && BoxHitTester::hitTestContentsClipShape(iterator.blockBox(), m_location, adjustedLocation));
            pushParent({ action, shouldHitTestContent, checkChildren });
            break;
        }
        case Event::AfterContents: {
            // In reverse order this comes first.
            auto entered = parent();
            if (!entered.shouldHitTestContent || !entered.checkChildren)
                iterator.skipContents();
            break;
        }
        case Event::InlineContent:
            if (block->style().isSkippedRootOrSkippedContent())
                break;
            if (hitTestInlineChildren(block, m_request, m_result, m_location, iterator.scrolledOffset(), parent().action)) {
                updateEnclosingBlocks(depth);
                return true;
            }
            break;
        case Event::Child: {
            auto hitTestType = is<RenderBlockFlow>(block) ? HitTestBlockType::Block : HitTestBlockType::StackingContainer;
            if (hitTestChild(block, iterator.childBox(), m_request, m_result, m_location, iterator.childOrigin(), parent().action, hitTestType)) {
                updateEnclosingBlocks(depth);
                return true;
            }
            break;
        }
        case Event::BeforeContents: {
            // In reverse order this comes last: the block's own background.
            auto entered = parent();
            if (entered.shouldHitTestContent && !entered.checkChildren && hitTestExcludedChildrenInBorder(block, m_request, m_result, m_location, adjustedLocation, entered.action)) {
                updateEnclosingBlocks(depth - 1);
                return true;
            }
            if (entered.shouldHitTestContent && entered.checkChildren && !is<RenderBlockFlow>(block) && hitTestLegendAfterItems(iterator.blockBox(), entered.action, adjustedLocation)) {
                updateEnclosingBlocks(depth - 1);
                return true;
            }

            if (!BoxHitTester::hitTestBorderContour(iterator.blockBox(), m_location, adjustedLocation))
                break;

            if (isBackgroundAction(entered.action)) {
                auto boundsRect = BoxHitTester::hitTestableBorderBounds(iterator.blockBox(), LayoutRect(adjustedLocation, iterator.blockBox().borderBoxSize()));
                if (block->visibleToHitTesting(m_request) && m_location.intersects(boundsRect)) {
                    block->updateHitTestResult(m_result, iterator.blockBox().physicalToBlockStartRelative(m_location.point() - localOffset));
                    if (m_result.addNodeToListBasedTestResult(protect(block->nodeForHitTest()).get(), m_request, m_location, boundsRect) == HitTestProgress::Stop) {
                        updateEnclosingBlocks(depth - 1);
                        return true;
                    }
                }
            }
            break;
        }
        case Event::LeaveBlock: {
            auto action = parent().action;
            popParent();
            if (hitTestOutsideListMarker(block, action, adjustedLocation)) {
                updateEnclosingBlocks(depth - 1);
                return true;
            }
            if (iterator.isStackingContainer()) {
                ASSERT(m_stackingContainerStack.last().depth == depth);
                if (++m_stackingContainerStack.last().actionIndex < stackingContainerActions.size()) {
                    iterator.reenterBlock();
                    break;
                }
                m_stackingContainerStack.removeLast();
            }
            break;
        }
        }
    }
    return false;
}

} // namespace Paint
} // namespace WebCore
