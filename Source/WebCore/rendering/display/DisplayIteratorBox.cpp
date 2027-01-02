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
#include "DisplayIteratorBox.h"

#include "InlineDisplayBox.h"
#include "InlineIteratorInlineBox.h"
#include "LayoutIntegrationInlineContent.h"
#include "LayoutIntegrationLineLayout.h"
#include "LineClampUpdater.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderReplaced.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include <wtf/CheckedRef.h>

namespace WebCore {
namespace DisplayIterator {

static std::optional<size_t> gridOrFlexItemCount(const RenderBox& parent)
{
    if (CheckedPtr grid = dynamicDowncast<RenderGrid>(parent)) {
        ASSERT(!grid->currentGrid().needsItemsPlacement());
        return std::ranges::size(grid->currentGrid().orderIterator().gridItems());
    }
    if (CheckedPtr flexBox = dynamicDowncast<RenderFlexibleBox>(parent))
        return flexBox->flexLayout().flexItems().size();
    return std::nullopt;
}

static const RenderBox* gridOrFlexItemAt(const RenderBox& parent, size_t index)
{
    if (CheckedPtr grid = dynamicDowncast<RenderGrid>(parent))
        return &grid->currentGrid().orderIterator().gridItems()[index];
    return downcast<RenderFlexibleBox>(parent).flexLayout().flexItems()[index].get();
}

Box::Box() = default;
Box::Box(const Box&) = default;
Box& Box::operator=(const Box&) = default;
Box::~Box() = default;

LayoutSize Box::offsetInParent() const
{
    ASSERT(m_parent);
    CheckedRef parent = *m_parent;
    if (CheckedPtr inlineContent = m_inlineContent) {
        auto& inlineBox = inlineContent->displayContent().boxes[m_inlineBoxIndex];
        auto rect = LayoutRect { Layout::toLayoutPoint(inlineBox.blockStartRelativePhysicalRect().location()), borderBoxSize() };
        parent->blockStartRelativeToPhysical(rect);
        return toLayoutSize(rect.location());
    }
    // In the block axis, a box's location is measured from the parent's block-start edge.
    CheckedRef renderer = renderBox();
    return toLayoutSize(parent->blockStartRelativeToPhysicalForChild(renderer, renderer->location()));
}

bool Box::isUnfragmentedBox() const
{
    return is<RenderBox>(*m_renderer);
}

const RenderBox& Box::renderBox() const
{
    ASSERT(!isInlineBox());
    return uncheckedDowncast<RenderBox>(*m_renderer);
}

bool Box::isBlockBox() const
{
    return is<RenderBlock>(*m_renderer);
}

bool Box::isReplacedBox() const
{
    return is<RenderReplaced>(*m_renderer);
}

bool Box::isTableBox() const
{
    return is<RenderTable>(*m_renderer);
}

bool Box::isTableSectionBox() const
{
    return is<RenderTableSection>(*m_renderer);
}

bool Box::isTableRowBox() const
{
    return is<RenderTableRow>(*m_renderer);
}

bool Box::isTableCellBox() const
{
    return is<RenderTableCell>(*m_renderer);
}

const RenderBlock& BlockBox::renderer() const
{
    return downcast<RenderBlock>(UnfragmentedBox::renderer());
}

const RenderReplaced& ReplacedBox::renderer() const
{
    return downcast<RenderReplaced>(UnfragmentedBox::renderer());
}

const RenderTable& TableBox::renderer() const
{
    return downcast<RenderTable>(UnfragmentedBox::renderer());
}

const RenderTableSection& TableSectionBox::renderer() const
{
    return downcast<RenderTableSection>(UnfragmentedBox::renderer());
}

const RenderTableRow& TableRowBox::renderer() const
{
    return downcast<RenderTableRow>(UnfragmentedBox::renderer());
}

const RenderTableCell& TableCellBox::renderer() const
{
    return downcast<RenderTableCell>(UnfragmentedBox::renderer());
}

bool Box::isInlineBox() const
{
    return m_inlineContent && m_inlineContent->displayContent().boxes[m_inlineBoxIndex].isInlineBox();
}

LayoutSize Box::borderBoxSize() const
{
    if (isInlineBox())
        return LayoutSize { m_inlineContent->displayContent().boxes[m_inlineBoxIndex].blockStartRelativePhysicalRect().size() };
    return renderBox().borderBoxSize();
}

RectEdges<bool> Box::closedEdges() const
{
    if (!isInlineBox())
        return { true };
    return InlineIterator::InlineBox { *m_inlineContent, m_inlineBoxIndex }.closedEdges();
}

RectEdges<LayoutUnit> Box::borderWidths() const
{
    ASSERT(!isInlineBox());
    return protect(renderBox())->borderWidths();
}

LayoutRect UnfragmentedBox::contentBoxRect() const
{
    return protect(renderBox())->contentBoxRect();
}

LayoutPoint UnfragmentedBox::physicalToBlockStartRelative(const LayoutPoint& point) const
{
    return protect(renderer())->physicalToBlockStartRelative(point);
}

LayoutSize UnfragmentedBox::blockStartRelativeOffsetInParent() const
{
    return toLayoutSize(renderer().location());
}

bool UnfragmentedBox::hasControlClip() const
{
    return protect(renderer())->hasControlClip();
}

LayoutRect UnfragmentedBox::controlClipRect(const LayoutPoint& origin) const
{
    return protect(renderer())->controlClipRect(origin);
}

LayoutRect UnfragmentedBox::overflowClipRect(const LayoutPoint& origin, OverlayScrollbarSizeRelevancy relevancy, PaintPhase phase) const
{
    return protect(renderer())->overflowClipRect(origin, relevancy, phase);
}

std::optional<LayoutRect> UnfragmentedBox::lineClampClipRect() const
{
    CheckedRef box = renderer();
    return LineClampUpdater::blockEndClipRect(box, box);
}

LayoutRect UnfragmentedBox::visualOverflowRect() const
{
    CheckedRef renderer = renderBox();
    auto rect = renderer->visualOverflowRect();
    renderer->blockStartRelativeToPhysical(rect);
    return rect;
}

BoxIterator::BoxIterator(const RenderBox& parent)
{
    m_box.m_parent = &parent;
    if (auto count = gridOrFlexItemCount(parent)) {
        m_siblingOrder = SiblingOrder::GridOrFlexItems;
        m_gridOrFlexItemCount = *count;
    }
}

BoxIterator BoxIterator::withoutSiblings(const RenderBox& parent, const RenderBoxModelObject& box)
{
    BoxIterator iterator;
    iterator.m_box.m_parent = &parent;
    iterator.m_box.m_renderer = &box;
    iterator.m_siblingOrder = SiblingOrder::None;
    return iterator;
}

static bool isInlineFormattingContextRoot(const RenderBox& box)
{
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(box);
    return blockFlow && blockFlow->childrenInline();
}

static bool isPlacedByInlineContent(const RenderBox& box)
{
    // Excluded children, like an outside list marker, are placed by their parent.
    if (box.isExcludedFromNormalLayout())
        return false;
    CheckedPtr parent = box.parent();
    return parent && (parent->isInlineBox() || (is<RenderBox>(parent) && isInlineFormattingContextRoot(downcast<RenderBox>(*parent))));
}

UnfragmentedBoxIterator firstChildFor(const RenderBox& parent)
{
    // The children of an inline formatting context root come from its inline content, which isn't walked yet.
    ASSERT(!isInlineFormattingContextRoot(parent));
    BoxIterator iterator { parent };
    if (iterator.m_siblingOrder == BoxIterator::SiblingOrder::GridOrFlexItems)
        iterator.findGridOrFlexItem(0, BoxIterator::Direction::Forward);
    else
        iterator.m_box.m_renderer = parent.firstChildBox();
    return iterator;
}

UnfragmentedBoxIterator lastChildFor(const RenderBox& parent)
{
    ASSERT(!isInlineFormattingContextRoot(parent));
    BoxIterator iterator { parent };
    if (iterator.m_siblingOrder == BoxIterator::SiblingOrder::GridOrFlexItems) {
        if (iterator.m_gridOrFlexItemCount)
            iterator.findGridOrFlexItem(iterator.m_gridOrFlexItemCount - 1, BoxIterator::Direction::Backward);
    } else
        iterator.m_box.m_renderer = parent.lastChildBox();
    return iterator;
}

UnfragmentedBoxIterator firstChildFor(const UnfragmentedBox& box)
{
    CheckedRef renderer = box.renderer();
    return firstChildFor(renderer);
}

UnfragmentedBoxIterator lastChildFor(const UnfragmentedBox& box)
{
    CheckedRef renderer = box.renderer();
    return lastChildFor(renderer);
}

UnfragmentedBoxIterator boxFor(const RenderBox& box)
{
    // An out-of-flow box is placed by its containing block.
    ASSERT(!box.isOutOfFlowPositioned());
    if (isPlacedByInlineContent(box)) {
        if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(box))
            return lineLayout->displayBoxFor(box);
    }

    CheckedPtr parent = dynamicDowncast<RenderBox>(box.parent());
    if (!parent)
        return { };
    BoxIterator iterator { *parent };
    iterator.m_box.m_renderer = &box;
    if (iterator.m_siblingOrder != BoxIterator::SiblingOrder::GridOrFlexItems)
        return iterator;
    // Excluded children, like a fieldset's legend, aren't items.
    if (box.isExcludedFromNormalLayout()) {
        iterator.m_siblingOrder = BoxIterator::SiblingOrder::None;
        return iterator;
    }
    for (size_t index = 0; index < iterator.m_gridOrFlexItemCount; ++index) {
        if (gridOrFlexItemAt(*parent, index) == &box) {
            iterator.m_gridOrFlexItemIndex = index;
            return iterator;
        }
    }
    ASSERT_NOT_REACHED();
    iterator.m_siblingOrder = BoxIterator::SiblingOrder::None;
    return iterator;
}

TypedBoxIterator<BlockBox> boxFor(const RenderBlock& box)
{
    return boxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<ReplacedBox> boxFor(const RenderReplaced& box)
{
    return boxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<TableBox> boxFor(const RenderTable& box)
{
    return boxFor(static_cast<const RenderBox&>(box));
}

// The parts of a table are children of the table, section or row that places them, in tree order.
BoxIterator BoxIterator::inTreeOrder(const RenderBox& parent, const RenderBox& box)
{
    BoxIterator iterator;
    iterator.m_box.m_parent = &parent;
    iterator.m_box.m_renderer = &box;
    return iterator;
}

TypedBoxIterator<TableSectionBox> boxFor(const RenderTableSection& box)
{
    return BoxIterator::inTreeOrder(*box.table(), box);
}

TypedBoxIterator<TableRowBox> boxFor(const RenderTableRow& box)
{
    return BoxIterator::inTreeOrder(*box.section(), box);
}

TypedBoxIterator<TableCellBox> boxFor(const RenderTableCell& box)
{
    return BoxIterator::inTreeOrder(*box.row(), box);
}

BoxIterator inlineBoxFor(const LayoutIntegration::InlineContent& inlineContent, const InlineDisplay::Box& inlineBox)
{
    ASSERT(inlineBox.isInlineBox());
    CheckedRef renderer = downcast<RenderBoxModelObject>(*inlineBox.layoutBox().rendererForIntegration());
    auto iterator = BoxIterator::withoutSiblings(inlineContent.formattingContextRoot(), renderer);
    iterator.m_box.m_inlineContent = &inlineContent;
    iterator.m_box.m_inlineBoxIndex = inlineContent.indexForBox(inlineBox);
    return iterator;
}

UnfragmentedBoxIterator boxFor(const LayoutIntegration::InlineContent& inlineContent, const InlineDisplay::Box& inlineBox)
{
    ASSERT(inlineBox.isAtomicInlineBox() || inlineBox.isBlockLevelBox());
    CheckedRef renderer = downcast<RenderBox>(*inlineBox.layoutBox().rendererForIntegration());
    auto iterator = BoxIterator::withoutSiblings(inlineContent.formattingContextRoot(), renderer);
    // Pagination can move a block-level box away from its inline display box, so it's positioned by its renderer.
    if (inlineBox.isAtomicInlineBox()) {
        iterator.m_box.m_inlineContent = &inlineContent;
        iterator.m_box.m_inlineBoxIndex = inlineContent.indexForBox(inlineBox);
    }
    return iterator;
}

UnfragmentedBoxIterator boxInFormattingContextFor(const RenderBlockFlow& root, const RenderBox& box)
{
    return BoxIterator::withoutSiblings(root, box);
}

UnfragmentedBoxIterator rootBoxFor(const RenderBox& box)
{
    BoxIterator iterator;
    iterator.m_box.m_renderer = &box;
    iterator.m_siblingOrder = BoxIterator::SiblingOrder::None;
    return iterator;
}

TypedBoxIterator<BlockBox> rootBoxFor(const RenderBlock& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<ReplacedBox> rootBoxFor(const RenderReplaced& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<TableBox> rootBoxFor(const RenderTable& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<TableSectionBox> rootBoxFor(const RenderTableSection& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<TableRowBox> rootBoxFor(const RenderTableRow& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

TypedBoxIterator<TableCellBox> rootBoxFor(const RenderTableCell& box)
{
    return rootBoxFor(static_cast<const RenderBox&>(box));
}

BoxIterator& BoxIterator::traverseNextSibling()
{
    ASSERT(!atEnd());
    switch (m_siblingOrder) {
    case SiblingOrder::Tree:
        m_box.m_renderer = m_box.renderBox().nextSiblingBox();
        break;
    case SiblingOrder::GridOrFlexItems:
        findGridOrFlexItem(m_gridOrFlexItemIndex + 1, Direction::Forward);
        break;
    case SiblingOrder::None:
        m_box.m_renderer = nullptr;
        break;
    }
    return *this;
}

BoxIterator& BoxIterator::traversePreviousSibling()
{
    ASSERT(!atEnd());
    switch (m_siblingOrder) {
    case SiblingOrder::Tree:
        m_box.m_renderer = m_box.renderBox().previousSiblingBox();
        break;
    case SiblingOrder::GridOrFlexItems:
        if (m_gridOrFlexItemIndex)
            findGridOrFlexItem(m_gridOrFlexItemIndex - 1, Direction::Backward);
        else
            m_box.m_renderer = nullptr;
        break;
    case SiblingOrder::None:
        m_box.m_renderer = nullptr;
        break;
    }
    return *this;
}

void BoxIterator::findGridOrFlexItem(size_t index, Direction direction)
{
    CheckedRef parent = *m_box.m_parent;
    // The item list holds weak pointers, skip the ones that are gone.
    for (; index < m_gridOrFlexItemCount; direction == Direction::Forward ? ++index : --index) {
        if (CheckedPtr item = gridOrFlexItemAt(parent, index)) {
            m_gridOrFlexItemIndex = index;
            m_box.m_renderer = WTF::move(item);
            return;
        }
        if (direction == Direction::Backward && !index)
            break;
    }
    m_box.m_renderer = nullptr;
}

} // namespace DisplayIterator
} // namespace WebCore
