/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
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

#include <WebCore/CollectionIndexCache.h>
#include <WebCore/CollectionTraversal.h>
#include <WebCore/ContainerNode.h>
#include <WebCore/DocumentEnums.h>
#include <WebCore/NodeList.h>
#include <wtf/Forward.h>

namespace WebCore {

class Document;
class Element;
class QualifiedName;

inline bool shouldInvalidateTypeOnAttributeChange(NodeListInvalidationType, const QualifiedName&);

// For list and collection destructors, which run at sweep, when their owner node and its document may be
// dead too: undoes the document's count for a cache of `type` after the sweep, if `document` survived. The
// document's weak-set entry for the list was cleared by the GC that found the list dead.
void releaseNodeListInvalidationCountAfterSweep(const WeakPtr<Document, WeakPtrImplWithEventTargetData>&, NodeListInvalidationType);

enum class LiveNodeListType : uint8_t {
    NameNodeList = 0,
    RadioNodeList = 1,
    LabelsNodeList = 2
};

class LiveNodeList : public NodeList {
public:
    virtual ~LiveNodeList();

    virtual bool elementMatches(Element&) const = 0;
    virtual bool isRootedAtTreeScope() const = 0;

    LiveNodeListType type() const { return m_type; }

    NodeListInvalidationType invalidationType() const { return m_invalidationType; }
    ContainerNode& ownerNode() const LIFETIME_BOUND { return *m_ownerNode; }
    ContainerNode& rootNode() const;
    void invalidateCacheForAttribute(const QualifiedName& attributeName) const;
    virtual void invalidateCacheForDocument(Document&) const = 0;
    inline void invalidateCache() const;

    bool isRegisteredForInvalidationAtDocument() const { return m_isRegisteredForInvalidationAtDocument; }
    void setRegisteredForInvalidationAtDocument(bool isRegistered) { m_isRegisteredForInvalidationAtDocument = isRegistered; }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        NodeList::visitGCMembers(visitor);
        m_ownerNode.visit(visitor, *this);
    }

protected:
    LiveNodeList(ContainerNode& ownerNode, LiveNodeListType, NodeListInvalidationType);

    inline Document& document() const;

    // The document the index cache is registered with (see releaseNodeListInvalidationCountAfterSweep()).
    mutable WeakPtr<Document, WeakPtrImplWithEventTargetData> m_documentOfValidCache;

private:
    bool isLiveNodeList() const final { return true; }

    GCMember<ContainerNode> m_ownerNode;

    const LiveNodeListType m_type;
    const NodeListInvalidationType m_invalidationType;
    bool m_isRegisteredForInvalidationAtDocument { false };
};

template <class NodeListType, CollectionTraversalType traversalType = CollectionTraversalType::Descendants>
class CachedLiveNodeList : public LiveNodeList {
public:
    inline virtual ~CachedLiveNodeList();

    inline unsigned length() const final;
    inline Node* item(unsigned offset) const final;

    // For CollectionIndexCache
    using Traversal = CollectionTraversal<traversalType>;
    using Iterator = Traversal::Iterator;
    inline Iterator collectionBegin() const;
    inline Iterator collectionLast() const;
    inline void collectionTraverseForward(Iterator& current, unsigned count, unsigned& traversedCount) const;
    inline void collectionTraverseBackward(Iterator& current, unsigned count) const;
    inline bool collectionCanTraverseBackward() const;
    inline void willValidateIndexCache() const;

    inline void invalidateCacheForDocument(Document&) const final;
    size_t memoryCost() const final
    {
        // memoryCost() may be invoked concurrently from a GC thread, and we need to be careful
        // about what data we access here and how. Accessing m_indexCache is safe because
        // because it doesn't involve any pointer chasing.
        return m_indexCache.memoryCost();
    }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        LiveNodeList::visitGCMembers(visitor);
        visitor.reportExtraMemoryVisited(CachedLiveNodeList::memoryCost());
    }

protected:
    inline CachedLiveNodeList(ContainerNode& rootNode, LiveNodeListType, NodeListInvalidationType);

private:
    // CRTP: NodeListType always derives from CachedLiveNodeList<NodeListType>.
    NodeListType& nodeList() { return static_cast<NodeListType&>(*this); }
    const NodeListType& nodeList() const { return uncheckedDowncast<NodeListType>(*this); }

    mutable CollectionIndexCache<NodeListType, Iterator> m_indexCache;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::LiveNodeList)
    static bool isType(const WebCore::NodeList& nodeList) { return nodeList.isLiveNodeList(); }
SPECIALIZE_TYPE_TRAITS_END()

#define SPECIALIZE_TYPE_TRAITS_LIVENODELIST(ClassName) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ClassName) \
    static bool isType(const WebCore::LiveNodeList& nodeList) \
    { \
        return nodeList.type() == WebCore::LiveNodeListType::ClassName; \
    } \
SPECIALIZE_TYPE_TRAITS_END()
