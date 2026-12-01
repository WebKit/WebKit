/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2019 Apple Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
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

#pragma once

#include <WebCore/LayoutRect.h>
#include <WebCore/PlacedFloats.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

namespace Layout {
class FloatingContext;
}

class RenderBlockFlow;
class RenderBox;

// Note that FloatingObjectType uses bits so you can use FloatLeftRight as a mask to query for both left and right.
enum FloatingObjectType : uint8_t { FloatLeft = 1, FloatRight = 2, FloatLeftRight = 3 };

// Where the floats on one side leave room for a new float at a position.
struct OffsetForPositioningFloat {
    LayoutUnit offset;
    // How far down the float that sets the offset reaches, if a float does.
    std::optional<LayoutUnit> heightRemaining;
};

class FloatingObjects {
    WTF_MAKE_TZONE_ALLOCATED(FloatingObjects);
    WTF_MAKE_NONCOPYABLE(FloatingObjects);
public:
    explicit FloatingObjects(const RenderBlockFlow&);
    ~FloatingObjects();

    void clear();
    static void clearInSkippedContent(RenderBlockFlow& skippedContentRoot);
    // For a float the block placed, with its margin box in the block's render tree logical coordinates.
    void add(RenderBox&, const LayoutRect& marginBoxLogicalRect, LayoutUnit marginOnLogicalLeft, LayoutUnit marginBefore);
    // Takes a float from another block's list, at its position there minus the offset, whose width is on the horizontal axis in every writing mode.
    void addCopy(const RenderBlockFlow& fromBlock, const Layout::PlacedFloats::Item&, LayoutSize offset);
    void remove(const RenderBox&);
    void setHorizontalWritingMode(bool b = true) { m_horizontalWritingMode = b; }

    bool hasLeftObjects() const;
    bool hasRightObjects() const;
    Layout::PlacedFloats& placedFloats() LIFETIME_BOUND;
    const Layout::PlacedFloats& placedFloats() const LIFETIME_BOUND;
    // Built on placedFloats(), so that FloatingContext::constraints() continues from its last position during the child layout.
    const Layout::FloatingContext& floatingContext() LIFETIME_BOUND;
    // The FloatingContext takes the block's width, which may change with the next layout.
    void clearFloatingContext();

    OffsetForPositioningFloat offsetForPositioningFloat(FloatingObjectType, LayoutUnit fixedOffset, LayoutUnit logicalTop);

    void shiftFloatsBy(LayoutUnit blockShift);

private:
    const RenderBlockFlow& renderer() const { ASSERT(m_renderer); return *m_renderer; }
    void addPlacedFloatItem(Layout::PlacedFloats::Item&&);

    const std::unique_ptr<Layout::PlacedFloats> m_placedFloats;
    std::unique_ptr<Layout::FloatingContext> m_floatingContext;
    bool m_horizontalWritingMode { false };
    SingleThreadWeakPtr<const RenderBlockFlow> m_renderer;
};

} // namespace WebCore
