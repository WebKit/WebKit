/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2000 Frederik Holljen (frederik.holljen@hig.no)
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2004-2019 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/NodeFilter.h>
#include <WebCore/Traversal.h>

namespace WebCore {

template<typename> class ExceptionOr;

// GC allocated (GC DOM Phase 2): the object lives in its main-world JS wrapper cell, and
// Ref<NodeIterator> is a pin. Its document tracks it through a WeakHashSet, which the GC
// clears when the iterator dies (before it is swept).
class NodeIterator final : public GCObjectAndCanMakeWeakPtr<NodeIterator>, public NodeIteratorBase {
    WEBCORE_MAKE_GC_ALLOCATED(NodeIterator);
public:
    using GCRootType = NodeIterator;

    static Ref<NodeIterator> create(Node&, unsigned whatToShow, RefPtr<NodeFilter>&&);

    WEBCORE_EXPORT ExceptionOr<RefPtr<Node>> nextNode();
    WEBCORE_EXPORT ExceptionOr<RefPtr<Node>> previousNode();
    void detach() { } // This is now a no-op as per the DOM specification.

    Node* referenceNode() const LIFETIME_BOUND { return m_referenceNode.node.get(); }
    bool pointerBeforeReferenceNode() const { return m_referenceNode.isPointerBeforeNode; }

    // This function is called before any node is removed from the document tree.
    void nodeWillBeRemoved(Node&);

    // GC thread (bound into s_gcTypeInfo).
    template<typename Visitor> void visitGCMembers(Visitor&) const;

private:
    NodeIterator(Node&, unsigned whatToShow, RefPtr<NodeFilter>&&);

    // A member of the iterator: every store goes through the iterator (the GC owner).
    struct NodePointer {
        WTF_MAKE_NONCOPYABLE(NodePointer);
    public:
        GCMember<Node> node;
        bool isPointerBeforeNode { true };

        NodePointer() = default;
        NodePointer(GCOwner, Node&, bool);

        void set(GCOwner, const NodePointer&);
        void clear(GCOwner);
        bool moveToNext(GCOwner, Node& root);
        bool moveToPrevious(GCOwner, Node& root);
    };

    void updateForNodeRemoval(Node& nodeToBeRemoved, NodePointer&);

    NodePointer m_referenceNode;
    NodePointer m_candidateNode;
};

template<typename Visitor>
void NodeIterator::visitGCMembers(Visitor& visitor) const
{
    NodeIteratorBase::visitGCMembers(visitor, *this);
    m_referenceNode.node.visit(visitor, *this);
    m_candidateNode.node.visit(visitor, *this);
}

} // namespace WebCore
