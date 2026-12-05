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

#include <WebCore/LayoutBoxGeometry.h>
#include <WebCore/LayoutElementBox.h>
#include <WebCore/LayoutShape.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class RenderElement;
}

namespace WebCore::Layout {

class Box;
class BoxGeometry;

// PlacedFloats are relative to the BFC's logical top/left.
// When floats added by nested IFCs with mismatching inline direcctions (e.g. where BFC is RTL but IFC is RTL)
// they get converted as if they had the same inline direction as BFC. What it simply means that
// PlacedFloats::Item::isStartPositioned is always relative to BFC, regardless of what it is relative to in its IFC.
class PlacedFloats {
    WTF_MAKE_TZONE_ALLOCATED(PlacedFloats);
public:
    PlacedFloats(const ElementBox& blockFormattingContextRoot);

    const ElementBox& blockFormattingContextRoot() const { return m_blockFormattingContextRoot; }

    class Item {
    public:
        enum class Position { Start, End };
        Item(const Box&, Position, const BoxGeometry& absoluteBoxGeometry, LayoutPoint localTopLeft, std::optional<size_t> line);
        Item(const Box&, Position, const Rect& marginBoxRect, const BoxGeometry& absoluteBoxGeometry, LayoutPoint localTopLeft);
        Item(const Box&, Position);
        // A float from outside the formatting context of the inline content whose placed floats list it, which it lists without its box
        // (isInFormattingContextOf()).
        Item(Position, const BoxGeometry& absoluteBoxGeometry, LayoutPoint localTopLeft, RefPtr<const LayoutShape>&&);

        ~Item();

        bool isStartPositioned() const { return m_position == Position::Start; }
        bool isEndPositioned() const { return m_position == Position::End; }
        bool isInFormattingContextOf(const ElementBox& formattingContextRoot) const;

        BoxGeometry boxGeometry() const;

        AxisPosition<ParentFormattingContextRoot> marginBoxTop() const { return AxisPosition<ParentFormattingContextRoot> { m_marginBoxRect.top() }; }
        AxisPosition<ParentFormattingContextRoot> marginBoxBottom() const { return AxisPosition<ParentFormattingContextRoot> { m_marginBoxRect.bottom() }; }
        AxisPosition<ParentFormattingContextRoot> marginBoxLeft() const { return AxisPosition<ParentFormattingContextRoot> { m_marginBoxRect.left() }; }
        AxisPosition<ParentFormattingContextRoot> marginBoxRight() const { return AxisPosition<ParentFormattingContextRoot> { m_marginBoxRect.right() }; }
        LayoutSize marginBoxSize() const { return m_marginBoxRect.size(); }
        Rect absoluteRectWithMargin() const { return m_marginBoxRect; }
        Rect absoluteBorderBoxRect() const { return BoxGeometry::borderBoxRect(m_absoluteBoxGeometry); }
        AxisPosition<ParentFormattingContextRoot> borderBoxTop() const { return AxisPosition<ParentFormattingContextRoot> { BoxGeometry::borderBoxRect(m_absoluteBoxGeometry).top() }; }
        AxisPosition<ParentFormattingContextRoot> borderBoxLeft() const { return AxisPosition<ParentFormattingContextRoot> { BoxGeometry::borderBoxRect(m_absoluteBoxGeometry).left() }; }
        BoxGeometry::HorizontalEdges inlineAxisMargin() const { return m_absoluteBoxGeometry.horizontalMargin(); }

        const LayoutShape* shape() const LIFETIME_BOUND { return m_shape.get(); }
        std::optional<size_t> placedByLine() const { return m_placedByLine; }

        const Box& layoutBox() const;
        // None for a float from outside the formatting context of the inline content whose placed floats list it.
        const Box* layoutBoxIfExists() const;

        void moveOnBlockAxis(LayoutUnit);

    private:
        SingleThreadWeakPtr<const RenderElement> m_renderer;
        Position m_position;
        BoxGeometry m_absoluteBoxGeometry;
        Rect m_marginBoxRect;
        LayoutPoint m_localTopLeft;
        RefPtr<const LayoutShape> m_shape;
        std::optional<size_t> m_placedByLine;
    };
    using List = Vector<Item>;
    const List& list() const LIFETIME_BOUND { return m_list; }

    void add(Item);
    bool remove(const Box&);
    bool contains(const Box&) const;
    void moveOnBlockAxis(size_t index, LayoutUnit offset);
    void clear();

    bool isEmpty() const { return list().isEmpty(); }
    bool hasStartPositioned() const;
    bool hasEndPositioned() const;

    // Continues from m_lastConstraintsPosition (or starts over when blockAxisPosition is above it), then makes blockAxisPosition the last one.
    size_t firstFloatToCheckFromLastConstraintsPosition(AxisPosition<ParentFormattingContextRoot> blockAxisPosition) const;

    NODELETE std::optional<AxisPosition<ParentFormattingContextRoot>> highestPositionOnBlockAxis() const;
    NODELETE std::optional<AxisPosition<ParentFormattingContextRoot>> lowestPositionOnBlockAxis(Clear = Clear::Both) const;
    // A new float cannot start above it. It is not necessarily the top of the last item in the list (see add()).
    std::optional<AxisPosition<ParentFormattingContextRoot>> lowestTopPositionOnBlockAxis() const { return m_lowestTopPositionOnBlockAxis; }

    void shrinkToFit();

private:
    void computeLowestPositionsOnBlockAxis();
    void computeLowestTopPositionOnBlockAxis();
    // A float was inserted, removed or moved at floatIndex, so the floats from there on may no longer end above the last constraints position.
    void invalidateLastConstraintsPositionFrom(size_t floatIndex);

    CheckedRef<const ElementBox> m_blockFormattingContextRoot;
    List m_list;
    // The floats in the list, to find one without going through the list.
    SingleThreadWeakHashSet<const RenderElement> m_floatRenderers;
    // The lowest margin box bottom of the start and of the end positioned floats.
    std::optional<AxisPosition<ParentFormattingContextRoot>> m_lowestStartPositionOnBlockAxis;
    std::optional<AxisPosition<ParentFormattingContextRoot>> m_lowestEndPositionOnBlockAxis;
    std::optional<AxisPosition<ParentFormattingContextRoot>> m_lowestTopPositionOnBlockAxis;
    // FloatingContext::constraints() is mostly asked about non-decreasing positions (line after line), so each call continues from the last one.
    struct LastConstraintsPosition {
        AxisPosition<ParentFormattingContextRoot> blockAxisPosition;
        // m_list[0, firstFloatToCheck) all end above blockAxisPosition, so they can't constrain a line at or below it.
        size_t firstFloatToCheck { 0 };
    };
    mutable std::optional<LastConstraintsPosition> m_lastConstraintsPosition;
    WritingMode m_writingMode;
};

inline bool PlacedFloats::hasStartPositioned() const
{
    return !!m_lowestStartPositionOnBlockAxis;
}

inline bool PlacedFloats::hasEndPositioned() const
{
    return !!m_lowestEndPositionOnBlockAxis;
}

}
