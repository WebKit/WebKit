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

#include "LayoutRect.h"
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/TypeCasts.h>

namespace WebCore {

enum class OverlayScrollbarSizeRelevancy : bool;
enum class PaintPhase : uint16_t;

class RenderBlock;
class RenderBlockFlow;
class RenderBox;
class RenderBoxModelObject;
class RenderReplaced;
class RenderTable;
class RenderTableCell;
class RenderTableRow;
class RenderTableSection;

namespace InlineDisplay {
struct Box;
}

namespace LayoutIntegration {
class InlineContent;
}

namespace DisplayIterator {

class BoxIterator;
class UnfragmentedBox;
template<typename BoxType> class TypedBoxIterator;
using UnfragmentedBoxIterator = TypedBoxIterator<UnfragmentedBox>;

// A box fragment reached through its parent, with its physical geometry. Backed by the renderer, or for an atomic
// inline-level box by its inline display box. The parent of a box in inline content is the formatting context root.
class Box {
public:
    Box(const Box&);
    Box& operator=(const Box&);
    ~Box();

    const RenderBoxModelObject& renderer() const { return *m_renderer; }

    // Offset from the parent's border box. Doesn't include scrolling or relative, sticky and transform offsets.
    LayoutSize offsetInParent() const;

    bool isUnfragmentedBox() const;
    // A fragment of an inline box on one line.
    bool isInlineBox() const;
    bool isBlockBox() const;
    bool isReplacedBox() const;
    bool isTableBox() const;
    bool isTableSectionBox() const;
    bool isTableRowBox() const;
    bool isTableCellBox() const;

    LayoutSize borderBoxSize() const;
    LayoutRect borderBoxRect() const { return { { }, borderBoxSize() }; }
    RectEdges<LayoutUnit> borderWidths() const;
    // The edges this fragment has its share of border and padding on, per 'box-decoration-break'.
    RectEdges<bool> closedEdges() const;

protected:
    // The boxes so far are all RenderBoxes.
    const RenderBox& renderBox() const;

private:
    friend class BoxIterator;
    friend UnfragmentedBoxIterator firstChildFor(const RenderBox&);
    friend UnfragmentedBoxIterator lastChildFor(const RenderBox&);
    friend UnfragmentedBoxIterator boxFor(const RenderBox&);
    friend UnfragmentedBoxIterator boxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);
    friend UnfragmentedBoxIterator boxInFormattingContextFor(const RenderBlockFlow&, const RenderBox&);
    friend UnfragmentedBoxIterator rootBoxFor(const RenderBox&);
    friend BoxIterator inlineBoxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);

    Box();

    CheckedPtr<const RenderBox> m_parent;
    CheckedPtr<const RenderBoxModelObject> m_renderer;
    CheckedPtr<const LayoutIntegration::InlineContent> m_inlineContent;
    size_t m_inlineBoxIndex { 0 };
};

// A box with a single fragment. Inline boxes have a fragment per line.
class UnfragmentedBox : public Box {
public:
    const RenderBox& renderer() const { return renderBox(); }

    // Relative to the border box origin.
    LayoutRect contentBoxRect() const;
    // Physical, relative to the border box origin.
    LayoutRect visualOverflowRect() const;
    // Maps a point relative to the border box origin to the box's block-start-relative coordinates, which the local point of
    // a hit test result is in.
    LayoutPoint physicalToBlockStartRelative(const LayoutPoint&) const;
    // offsetInParent() in the parent's block-start-relative coordinates.
    LayoutSize blockStartRelativeOffsetInParent() const;

    bool hasControlClip() const;
    LayoutRect controlClipRect(const LayoutPoint& origin) const;
    LayoutRect overflowClipRect(const LayoutPoint& origin, OverlayScrollbarSizeRelevancy, PaintPhase) const;
    // A float in a line-clamp container is clipped to the container's block-end content edge. In the box's coordinates.
    std::optional<LayoutRect> lineClampClipRect() const;
};

class BlockBox : public UnfragmentedBox {
public:
    const RenderBlock& renderer() const;
};

class ReplacedBox : public UnfragmentedBox {
public:
    const RenderReplaced& renderer() const;
};

class TableBox : public UnfragmentedBox {
public:
    const RenderTable& renderer() const;
};

class TableSectionBox : public UnfragmentedBox {
public:
    const RenderTableSection& renderer() const;
};

class TableRowBox : public UnfragmentedBox {
public:
    const RenderTableRow& renderer() const;
};

class TableCellBox : public UnfragmentedBox {
public:
    const RenderTableCell& renderer() const;
};

// Iterates sibling boxes in layout order. For grid and flex containers that's order-modified document order, and only
// the items are included, not out-of-flow children or a fieldset's legend.
class BoxIterator {
public:
    BoxIterator() = default;

    explicit operator bool() const { return !atEnd(); }
    bool atEnd() const { return !m_box.m_renderer; }

    const Box& operator*() const LIFETIME_BOUND { ASSERT(!atEnd()); return m_box; }
    const Box* operator->() const LIFETIME_BOUND { ASSERT(!atEnd()); return &m_box; }

    BoxIterator& traverseNextSibling();
    BoxIterator& traversePreviousSibling();

private:
    friend UnfragmentedBoxIterator firstChildFor(const RenderBox&);
    friend UnfragmentedBoxIterator lastChildFor(const RenderBox&);
    friend UnfragmentedBoxIterator boxFor(const RenderBox&);
    friend UnfragmentedBoxIterator boxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);
    friend UnfragmentedBoxIterator boxInFormattingContextFor(const RenderBlockFlow&, const RenderBox&);
    friend UnfragmentedBoxIterator rootBoxFor(const RenderBox&);
    friend BoxIterator inlineBoxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);

    friend TypedBoxIterator<TableSectionBox> boxFor(const RenderTableSection&);
    friend TypedBoxIterator<TableRowBox> boxFor(const RenderTableRow&);
    friend TypedBoxIterator<TableCellBox> boxFor(const RenderTableCell&);

    explicit BoxIterator(const RenderBox& parent);
    static BoxIterator withoutSiblings(const RenderBox& parent, const RenderBoxModelObject&);
    static BoxIterator inTreeOrder(const RenderBox& parent, const RenderBox&);

    enum class Direction : bool { Forward, Backward };
    // Moves to the first item that is still there, starting from the index.
    void findGridOrFlexItem(size_t index, Direction);

    enum class SiblingOrder : uint8_t { Tree, GridOrFlexItems, None };

    Box m_box;
    SiblingOrder m_siblingOrder { SiblingOrder::Tree };
    // For grid and flex containers, the number of items and the position of the current one.
    size_t m_gridOrFlexItemCount { 0 };
    size_t m_gridOrFlexItemIndex { 0 };
};

// A BoxIterator whose boxes are of a narrower type.
template<typename BoxType>
class TypedBoxIterator : public BoxIterator {
public:
    TypedBoxIterator() = default;
    TypedBoxIterator(BoxIterator&& iterator)
        : BoxIterator(WTF::move(iterator))
    {
    }

    // The functions that make one only give it boxes of the type.
    const BoxType& operator*() const LIFETIME_BOUND { return uncheckedDowncast<BoxType>(BoxIterator::operator*()); }
    const BoxType* operator->() const LIFETIME_BOUND { return &**this; }
};

UnfragmentedBoxIterator firstChildFor(const RenderBox&);
UnfragmentedBoxIterator lastChildFor(const RenderBox&);
UnfragmentedBoxIterator firstChildFor(const UnfragmentedBox&);
UnfragmentedBoxIterator lastChildFor(const UnfragmentedBox&);
// A box as a child of its parent. At end if the parent isn't a box. A child of a grid or flex container that isn't an
// item, and a box in inline content, have no siblings. Not for out-of-flow boxes.
UnfragmentedBoxIterator boxFor(const RenderBox&);
TypedBoxIterator<BlockBox> boxFor(const RenderBlock&);
TypedBoxIterator<ReplacedBox> boxFor(const RenderReplaced&);
TypedBoxIterator<TableBox> boxFor(const RenderTable&);
TypedBoxIterator<TableSectionBox> boxFor(const RenderTableSection&);
TypedBoxIterator<TableRowBox> boxFor(const RenderTableRow&);
TypedBoxIterator<TableCellBox> boxFor(const RenderTableCell&);
// The box an atomic inline-level or block-level inline display box is for.
UnfragmentedBoxIterator boxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);
// The fragment of an inline box an inline display box is for. Its parent is the formatting context root.
BoxIterator inlineBoxFor(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&);
// A box in the root's inline content that has no inline display box, like a float.
UnfragmentedBoxIterator boxInFormattingContextFor(const RenderBlockFlow& root, const RenderBox&);
// A box that isn't reached through its parent, like the box of a layer. It has no offset in a parent and no siblings.
UnfragmentedBoxIterator rootBoxFor(const RenderBox&);
TypedBoxIterator<BlockBox> rootBoxFor(const RenderBlock&);
TypedBoxIterator<ReplacedBox> rootBoxFor(const RenderReplaced&);
TypedBoxIterator<TableBox> rootBoxFor(const RenderTable&);
TypedBoxIterator<TableSectionBox> rootBoxFor(const RenderTableSection&);
TypedBoxIterator<TableRowBox> rootBoxFor(const RenderTableRow&);
TypedBoxIterator<TableCellBox> rootBoxFor(const RenderTableCell&);

} // namespace DisplayIterator
} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::UnfragmentedBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isUnfragmentedBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::BlockBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isBlockBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::ReplacedBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isReplacedBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::TableBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isTableBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::TableSectionBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isTableSectionBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::TableRowBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isTableRowBox(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::DisplayIterator::TableCellBox)
static bool isType(const WebCore::DisplayIterator::Box& box) { return box.isTableCellBox(); }
SPECIALIZE_TYPE_TRAITS_END()
