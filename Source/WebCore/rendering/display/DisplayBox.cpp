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
#include "DisplayBox.h"

#include "RenderBoxInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include <wtf/CheckedRef.h>

namespace WebCore {
namespace Display {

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

LayoutSize Box::offsetInParent() const
{
    // In the block axis, a box's location is measured from the parent's block-start edge.
    return toLayoutSize(m_parent->blockStartRelativeToPhysicalForChild(*m_renderer, m_renderer->location()));
}

BoxIterator::BoxIterator(const RenderBox& parent)
{
    m_box.m_parent = &parent;
    if (auto count = gridOrFlexItemCount(parent)) {
        m_isGridOrFlexContainer = true;
        m_gridOrFlexItemCount = *count;
    }
}

BoxIterator firstChildFor(const RenderBox& parent)
{
    BoxIterator iterator { parent };
    if (iterator.m_isGridOrFlexContainer)
        iterator.findGridOrFlexItem(0, BoxIterator::Direction::Forward);
    else
        iterator.m_box.m_renderer = parent.firstChildBox();
    return iterator;
}

BoxIterator lastChildFor(const RenderBox& parent)
{
    BoxIterator iterator { parent };
    if (iterator.m_isGridOrFlexContainer) {
        if (iterator.m_gridOrFlexItemCount)
            iterator.findGridOrFlexItem(iterator.m_gridOrFlexItemCount - 1, BoxIterator::Direction::Backward);
    } else
        iterator.m_box.m_renderer = parent.lastChildBox();
    return iterator;
}

BoxIterator boxFor(const RenderBox& box)
{
    CheckedPtr parent = dynamicDowncast<RenderBox>(box.parent());
    if (!parent)
        return { };
    BoxIterator iterator { *parent };
    iterator.m_box.m_renderer = &box;
    if (!iterator.m_isGridOrFlexContainer)
        return iterator;
    // Out-of-flow and excluded children, like a fieldset's legend, aren't items. They have no siblings.
    if (box.isOutOfFlowPositioned() || box.isExcludedFromNormalLayout()) {
        iterator.m_gridOrFlexItemCount = 0;
        return iterator;
    }
    for (size_t index = 0; index < iterator.m_gridOrFlexItemCount; ++index) {
        if (gridOrFlexItemAt(*parent, index) == &box) {
            iterator.m_gridOrFlexItemIndex = index;
            return iterator;
        }
    }
    ASSERT_NOT_REACHED();
    iterator.m_gridOrFlexItemCount = 0;
    return iterator;
}

BoxIterator& BoxIterator::traverseNextSibling()
{
    ASSERT(!atEnd());
    if (m_isGridOrFlexContainer)
        findGridOrFlexItem(m_gridOrFlexItemIndex + 1, Direction::Forward);
    else
        m_box.m_renderer = m_box.m_renderer->nextSiblingBox();
    return *this;
}

BoxIterator& BoxIterator::traversePreviousSibling()
{
    ASSERT(!atEnd());
    if (!m_isGridOrFlexContainer)
        m_box.m_renderer = m_box.m_renderer->previousSiblingBox();
    else if (m_gridOrFlexItemIndex)
        findGridOrFlexItem(m_gridOrFlexItemIndex - 1, Direction::Backward);
    else
        m_box.m_renderer = nullptr;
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

} // namespace Display
} // namespace WebCore
