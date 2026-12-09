/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2000 Frederik Holljen (frederik.holljen@hig.no)
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2004, 2008 Apple Inc. All rights reserved.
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

#include "config.h"
#include "NodeIterator.h"

#include "Document.h"
#include "JSNodeIterator.h"
#include "NodeDocument.h"
#include "NodeTraversal.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(NodeIterator);

inline NodeIterator::NodePointer::NodePointer(GCOwner owner, Node& node, bool isPointerBeforeNode)
    : node(owner, &node)
    , isPointerBeforeNode(isPointerBeforeNode)
{
}

inline void NodeIterator::NodePointer::set(GCOwner owner, const NodePointer& other)
{
    node.set(owner, other.node.get());
    isPointerBeforeNode = other.isPointerBeforeNode;
}

inline void NodeIterator::NodePointer::clear(GCOwner owner)
{
    node.clear(owner);
}

inline bool NodeIterator::NodePointer::moveToNext(GCOwner owner, Node& root)
{
    GCKeepAlivePtr currentNode = node.get();
    if (!currentNode)
        return false;
    if (isPointerBeforeNode) {
        isPointerBeforeNode = false;
        return true;
    }
    node.set(owner, NodeTraversal::next(*currentNode, &root));
    return !!node;
}

inline bool NodeIterator::NodePointer::moveToPrevious(GCOwner owner, Node& root)
{
    GCKeepAlivePtr currentNode = node.get();
    if (!currentNode)
        return false;
    if (!isPointerBeforeNode) {
        isPointerBeforeNode = true;
        return true;
    }
    if (currentNode == &root) {
        node.clear(owner);
        return false;
    }
    node.set(owner, NodeTraversal::previous(*currentNode));
    return !!node;
}

inline NodeIterator::NodeIterator(Node& rootNode, unsigned whatToShow, RefPtr<NodeFilter>&& filter)
    : NodeIteratorBase(*this, rootNode, whatToShow, WTF::move(filter))
    , m_referenceNode(*this, rootNode, true)
{
    // Before the document creates a WeakPtr to this object.
    didConstructGCRoot(this);
    root().document().attachNodeIterator(*this);
}

Ref<NodeIterator> NodeIterator::create(Node& rootNode, unsigned whatToShow, RefPtr<NodeFilter>&& filter)
{
    return adoptRef(*new NodeIterator(rootNode, whatToShow, WTF::move(filter)));
}

// There is no destructor: it runs at sweep, and the document's WeakHashSet entry was cleared
// when the GC found this object dead.

ExceptionOr<RefPtr<Node>> NodeIterator::nextNode()
{
    RefPtr<Node> result;

    m_candidateNode.set(*this, m_referenceNode);
    GCKeepAliveRef root = this->root();
    while (m_candidateNode.moveToNext(*this, root)) {
        // NodeIterators treat the DOM tree as a flat list of nodes.
        // In other words, FILTER_REJECT does not pass over descendants
        // of the rejected node. Hence, FILTER_REJECT is the same as FILTER_SKIP.
        RefPtr provisionalResult = m_candidateNode.node.get();

        auto filterResult = acceptNode(*provisionalResult);
        if (filterResult.hasException()) {
            m_candidateNode.clear(*this);
            return filterResult.releaseException();
        }

        bool nodeWasAccepted = filterResult.returnValue() == NodeFilter::FILTER_ACCEPT;
        if (nodeWasAccepted) {
            m_referenceNode.set(*this, m_candidateNode);
            result = WTF::move(provisionalResult);
            break;
        }
    }

    m_candidateNode.clear(*this);
    return result;
}

ExceptionOr<RefPtr<Node>> NodeIterator::previousNode()
{
    RefPtr<Node> result;

    m_candidateNode.set(*this, m_referenceNode);
    GCKeepAliveRef root = this->root();
    while (m_candidateNode.moveToPrevious(*this, root)) {
        // NodeIterators treat the DOM tree as a flat list of nodes.
        // In other words, FILTER_REJECT does not pass over descendants
        // of the rejected node. Hence, FILTER_REJECT is the same as FILTER_SKIP.
        RefPtr provisionalResult = m_candidateNode.node.get();

        auto filterResult = acceptNode(*provisionalResult);
        if (filterResult.hasException()) {
            m_candidateNode.clear(*this);
            return filterResult.releaseException();
        }

        bool nodeWasAccepted = filterResult.returnValue() == NodeFilter::FILTER_ACCEPT;
        if (nodeWasAccepted) {
            m_referenceNode.set(*this, m_candidateNode);
            result = WTF::move(provisionalResult);
            break;
        }
    }

    m_candidateNode.clear(*this);
    return result;
}

void NodeIterator::nodeWillBeRemoved(Node& removedNode)
{
    updateForNodeRemoval(removedNode, m_candidateNode);
    updateForNodeRemoval(removedNode, m_referenceNode);
}

void NodeIterator::updateForNodeRemoval(Node& removedNode, NodePointer& referenceNode)
{
    ASSERT(&root().document() == &removedNode.document());

    // https://dom.spec.whatwg.org/#nodeiterator-adjust-a-node-pointer
    auto& root = this->root();
    if (!removedNode.isDescendantOf(root))
        return;
    bool willRemoveReferenceNode = &removedNode == referenceNode.node.get();
    bool willRemoveReferenceNodeAncestor = referenceNode.node && referenceNode.node->isDescendantOf(removedNode);
    if (!willRemoveReferenceNode && !willRemoveReferenceNodeAncestor)
        return;

    if (referenceNode.isPointerBeforeNode) {
        if (RefPtr next = NodeTraversal::nextSkippingChildren(removedNode, &root)) {
            referenceNode.node.set(*this, WTF::move(next));
            return;
        }
        referenceNode.isPointerBeforeNode = false;
    }

    // NodeTraversal::previous() without a stayWithin boundary only returns null when
    // the node has no parent. Since removedNode.isDescendantOf(root) was verified above,
    // removedNode is in the tree and always has a parent.
    RefPtr previous = NodeTraversal::previous(removedNode);
    ASSERT(previous);
    referenceNode.node.set(*this, WTF::move(previous));
}

} // namespace WebCore
