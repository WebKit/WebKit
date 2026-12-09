/*
 * Copyright (C) 2008-2020 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#pragma once

#include <WebCore/BoundaryPoint.h>
#include <WebCore/CharacterData.h>
#include <WebCore/GCMember.h>

namespace WebCore {

// A boundary point of a live Range, stored inside the (GC-allocated) Range. Its node pointers
// are GCMembers owned by the Range, so every mutation takes the owning Range as its GCOwner.
// Use BoundaryPoint for copies.
class RangeBoundaryPoint {
    WTF_MAKE_NONCOPYABLE(RangeBoundaryPoint);
public:
    RangeBoundaryPoint(GCOwner, Node& container);

    Node& container() const;
    unsigned offset() const;
    Node* childBefore() const;

    inline void set(GCOwner, Ref<Node>&& container, unsigned offset, RefPtr<Node>&& childBefore);
    void set(GCOwner, const RangeBoundaryPoint&);
    void setOffset(unsigned);

    void setToBeforeNode(GCOwner, Node&);
    void setToAfterNode(GCOwner, Ref<Node>&&);
    void setToBeforeContents(GCOwner, Ref<Node>&&);
    inline void setToAfterContents(GCOwner, Ref<Node>&&);

    void childBeforeWillBeRemoved(GCOwner);
    void invalidateOffset();

    // GC thread.
    template<typename Visitor> void visit(Visitor&, GCOwner) const;

private:
    GCMember<Node> m_container; // Never null after construction.
    unsigned m_offset { 0 };
    GCMember<Node> m_childBefore;
};

BoundaryPoint makeBoundaryPoint(const RangeBoundaryPoint&);

inline RangeBoundaryPoint::RangeBoundaryPoint(GCOwner owner, Node& container)
    : m_container(owner, &container)
{
}

inline Node& RangeBoundaryPoint::container() const
{
    return *m_container;
}

inline Node* RangeBoundaryPoint::childBefore() const
{
    return m_childBefore.get();
}

inline unsigned RangeBoundaryPoint::offset() const
{
    return m_offset;
}

inline void RangeBoundaryPoint::set(GCOwner owner, const RangeBoundaryPoint& other)
{
    m_container.set(owner, other.m_container.get());
    m_offset = other.m_offset;
    m_childBefore.set(owner, other.m_childBefore.get());
}

inline void RangeBoundaryPoint::setOffset(unsigned offset)
{
    ASSERT(m_container->isCharacterDataNode());
    ASSERT(m_offset);
    ASSERT(!m_childBefore);
    m_offset = offset;
}

inline void RangeBoundaryPoint::setToBeforeNode(GCOwner owner, Node& child)
{
    ASSERT(child.parentNode());
    m_container.set(owner, child.parentNode());
    m_offset = child.computeNodeIndex();
    m_childBefore.set(owner, child.previousSibling());
}

inline void RangeBoundaryPoint::setToAfterNode(GCOwner owner, Ref<Node>&& child)
{
    ASSERT(child->parentNode());
    m_container.set(owner, child->parentNode());
    m_offset = child->computeNodeIndex() + 1;
    m_childBefore.set(owner, WTF::move(child));
}

inline void RangeBoundaryPoint::setToBeforeContents(GCOwner owner, Ref<Node>&& container)
{
    m_container.set(owner, WTF::move(container));
    m_offset = 0;
    m_childBefore.clear(owner);
}

inline void RangeBoundaryPoint::childBeforeWillBeRemoved(GCOwner owner)
{
    ASSERT(m_offset);
    ASSERT(m_childBefore);
    --m_offset;
    m_childBefore.set(owner, m_childBefore->previousSibling());
}

inline void RangeBoundaryPoint::invalidateOffset()
{
    m_offset = m_childBefore ? m_childBefore->computeNodeIndex() + 1 : 0;
}

template<typename Visitor>
inline void RangeBoundaryPoint::visit(Visitor& visitor, GCOwner owner) const
{
    m_container.visit(visitor, owner);
    m_childBefore.visit(visitor, owner);
}

inline bool operator==(const RangeBoundaryPoint& a, const RangeBoundaryPoint& b)
{
    return &a.container() == &b.container() && a.offset() == b.offset();
}

inline BoundaryPoint makeBoundaryPoint(const RangeBoundaryPoint& point)
{
    return { point.container(), point.offset() };
}

} // namespace WebCore
