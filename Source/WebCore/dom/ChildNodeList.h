/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2017 Apple Inc. All rights reserved.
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

#include "CollectionIndexCache.h"
#include "ContainerNode.h"
#include "NodeList.h"

namespace WebCore {

class EmptyNodeList final : public NodeList {
    WEBCORE_MAKE_GC_ALLOCATED(EmptyNodeList);
public:
    static Ref<EmptyNodeList> create(Node& owner)
    {
        return adoptRef(*new EmptyNodeList(owner));
    }
    virtual ~EmptyNodeList();

    Node& ownerNode() const LIFETIME_BOUND { return *m_owner; }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        NodeList::visitGCMembers(visitor);
        m_owner.visit(visitor, *this);
    }

private:
    explicit EmptyNodeList(Node& owner)
        : m_owner(*this, &owner)
    {
    }

    unsigned length() const override { return 0; }
    Node* item(unsigned) const override { return nullptr; }
    size_t memoryCost() const override { return 0; }

    bool isEmptyNodeList() const override { return true; }

    GCMember<Node> m_owner;
};

class ChildNodeList final : public NodeList {
    WEBCORE_MAKE_GC_ALLOCATED(ChildNodeList);
public:
    static Ref<ChildNodeList> create(ContainerNode& parent)
    {
        return adoptRef(*new ChildNodeList(parent));
    }

    virtual ~ChildNodeList();

    ContainerNode& ownerNode() const LIFETIME_BOUND { return *m_parent; }

    void invalidateCache();

    // For CollectionIndexCache
    NODELETE Node* collectionBegin() const;
    NODELETE Node* collectionLast() const;
    NODELETE void collectionTraverseForward(Node*&, unsigned count, unsigned& traversedCount) const;
    NODELETE void collectionTraverseBackward(Node*&, unsigned count) const;
    bool collectionCanTraverseBackward() const { return true; }
    void willValidateIndexCache() const { }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        NodeList::visitGCMembers(visitor);
        m_parent.visit(visitor, *this);
        visitor.reportExtraMemoryVisited(ChildNodeList::memoryCost());
    }

private:
    explicit ChildNodeList(ContainerNode& parent);

    unsigned length() const override;
    Node* item(unsigned index) const override;
    size_t memoryCost() const override
    {
        // memoryCost() may be invoked concurrently from a GC thread, and we need to be careful
        // about what data we access here and how. Accessing m_indexCache is safe because
        // because it doesn't involve any pointer chasing.
        return m_indexCache.memoryCost();
    }

    bool isChildNodeList() const override { return true; }

    GCMember<ContainerNode> m_parent;
    // Raw Node pointers into m_parent's children. Valid because every mutation of the child list
    // invalidates the cache (ContainerNode::childrenChanged -> invalidateNodeListAndCollectionCaches),
    // and m_parent keeps its children alive (refcounted now, traced after the Node flip).
    mutable CollectionIndexCache<ChildNodeList, Node*> m_indexCache;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::EmptyNodeList)
    static bool isType(const WebCore::NodeList& nodeList) { return nodeList.isEmptyNodeList(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ChildNodeList)
    static bool isType(const WebCore::NodeList& nodeList) { return nodeList.isChildNodeList(); }
SPECIALIZE_TYPE_TRAITS_END()
