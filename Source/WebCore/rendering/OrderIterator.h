/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2013 Igalia S.L. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <ranges>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class RenderBox;
class RenderObject;

class WTF_VIEW_TYPE OrderIterator {
public:
    friend class OrderIteratorPopulator;

    // The container's grid items in order-modified document order.
    auto gridItems() const LIFETIME_BOUND
    {
        return m_gridItems | std::views::transform([](auto& item) -> RenderBox& { return item.gridItem.get(); });
    }

    NODELETE bool shouldSkipChild(const RenderObject&) const;

    // shrink(0) rather than clear(), which would free the buffer and make every relayout reallocate it.
    void clear()
    {
        m_gridItems.shrink(0);
        m_hasNonZeroOrder = false;
    }

private:
    // The order value is cached alongside the item so that sorting never reaches back into style.
    struct GridItemAndOrder {
        SingleThreadWeakRef<RenderBox> gridItem;
        int order { 0 };
    };

    Vector<GridItemAndOrder, 4> m_gridItems;
    bool m_hasNonZeroOrder { false };
};

class WTF_VIEW_TYPE OrderIteratorPopulator {
public:
    explicit OrderIteratorPopulator(OrderIterator& iterator)
        : m_iterator(iterator)
    {
        m_iterator.clear();
    }
    ~OrderIteratorPopulator();

    bool collectChild(RenderBox&);

private:
    OrderIterator& m_iterator;
};

} // namespace WebCore
