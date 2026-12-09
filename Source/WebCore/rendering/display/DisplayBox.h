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

#include "LayoutSize.h"
#include <wtf/CheckedPtr.h>

namespace WebCore {

class RenderBox;

namespace Display {

class BoxIterator;

// Physical layout output of a box. Backed by the renderer for now.
class Box {
public:
    const RenderBox& renderer() const { return *m_renderer; }

    // Offset from the parent's border box. Doesn't include scrolling or relative, sticky and transform offsets.
    LayoutSize offsetInParent() const;

private:
    friend class BoxIterator;
    friend BoxIterator firstChildFor(const RenderBox&);
    friend BoxIterator lastChildFor(const RenderBox&);
    friend BoxIterator boxFor(const RenderBox&);

    Box() = default;

    CheckedPtr<const RenderBox> m_parent;
    CheckedPtr<const RenderBox> m_renderer;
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
    friend BoxIterator firstChildFor(const RenderBox&);
    friend BoxIterator lastChildFor(const RenderBox&);
    friend BoxIterator boxFor(const RenderBox&);

    explicit BoxIterator(const RenderBox& parent);

    enum class Direction : bool { Forward, Backward };
    // Moves to the first item that is still there, starting from the index.
    void findGridOrFlexItem(size_t index, Direction);

    Box m_box;
    // For grid and flex containers, the number of items and the position of the current one.
    bool m_isGridOrFlexContainer { false };
    size_t m_gridOrFlexItemCount { 0 };
    size_t m_gridOrFlexItemIndex { 0 };
};

BoxIterator firstChildFor(const RenderBox&);
BoxIterator lastChildFor(const RenderBox&);
// A box as a child of its parent. At end if the parent isn't a box. In a grid or flex container, a child that isn't an
// item has no siblings.
BoxIterator boxFor(const RenderBox&);

} // namespace Display
} // namespace WebCore
