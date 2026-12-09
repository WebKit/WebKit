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
// Ref<TreeWalker> is a pin. The root and the current node are traced GCMembers.
class TreeWalker final : public GCObject, public NodeIteratorBase {
    WEBCORE_MAKE_GC_ALLOCATED(TreeWalker);
public:
    using GCRootType = TreeWalker;

    static Ref<TreeWalker> create(Node& rootNode, unsigned long whatToShow, RefPtr<NodeFilter>&& filter)
    {
        return adoptRef(*new TreeWalker(rootNode, whatToShow, WTF::move(filter)));
    }

    Node& currentNode() { return *m_current; }
    const Node& currentNode() const { return *m_current; }

    WEBCORE_EXPORT void setCurrentNode(Node&);

    WEBCORE_EXPORT ExceptionOr<Node*> parentNode();
    WEBCORE_EXPORT ExceptionOr<Node*> firstChild();
    WEBCORE_EXPORT ExceptionOr<Node*> lastChild();
    WEBCORE_EXPORT ExceptionOr<Node*> previousSibling();
    WEBCORE_EXPORT ExceptionOr<Node*> nextSibling();
    WEBCORE_EXPORT ExceptionOr<Node*> previousNode();
    WEBCORE_EXPORT ExceptionOr<Node*> nextNode();

    // GC thread (bound into s_gcTypeInfo).
    template<typename Visitor> void visitGCMembers(Visitor&) const;

private:
    TreeWalker(Node&, unsigned long whatToShow, RefPtr<NodeFilter>&&);

    enum class SiblingTraversalType { Previous, Next };
    template<SiblingTraversalType> ExceptionOr<Node*> traverseSiblings();

    Node* setCurrent(Ref<Node>&&);

    // Never null after construction. GCMember stores take the cell lock that visitGCMembers()
    // reads under, which replaces the old m_currentLock.
    GCMember<Node> m_current;
};

template<typename Visitor>
void TreeWalker::visitGCMembers(Visitor& visitor) const
{
    NodeIteratorBase::visitGCMembers(visitor, *this);
    m_current.visit(visitor, *this);
}

} // namespace WebCore
