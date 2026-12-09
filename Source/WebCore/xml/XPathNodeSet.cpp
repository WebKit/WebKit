/*
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2012-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "XPathNodeSet.h"

#include "Attr.h"
#include "Attribute.h"
#include "Document.h"
#include "ElementInlines.h"
#include "GCRootedMalloc.h"
#include "NodeTraversal.h"
#include "XPathUtil.h"
#include <wtf/Borrow.h>

namespace WebCore::XPath {

// When a node set is large, sorting it by traversing the whole document is better (we can
// assume that we aren't dealing with documents that we cannot even traverse in reasonable time).
const unsigned traversalSortCutoff = 10000;

NODELETE static inline Node* parentWithDepth(unsigned depth, const Vector<GCPersistent<Node>>& parents)
{
    ASSERT(parents.size() >= depth + 1);
    return parents[parents.size() - 1 - depth].get();
}

static void sortBlock(unsigned from, unsigned to, Vector<Vector<GCPersistent<Node>>>& parentMatrix, bool mayContainAttributeNodes)
{
    ASSERT(from + 1 < to); // Should not call this function with less that two nodes to sort.
    unsigned minDepth = UINT_MAX;
    for (unsigned i = from; i < to; ++i) {
        unsigned depth = parentMatrix[i].size() - 1;
        if (minDepth > depth)
            minDepth = depth;
    }
    
    // Find the common ancestor.
    unsigned commonAncestorDepth = minDepth;
    Node* commonAncestor = nullptr;
    while (true) {
        commonAncestor = parentWithDepth(commonAncestorDepth, parentMatrix[from]);
        if (commonAncestorDepth == 0)
            break;

        bool allEqual = true;
        for (unsigned i = from + 1; i < to; ++i) {
            if (commonAncestor != parentWithDepth(commonAncestorDepth, parentMatrix[i])) {
                allEqual = false;
                break;
            }
        }
        if (allEqual)
            break;
        
        --commonAncestorDepth;
    }

    if (commonAncestorDepth == minDepth) {
        // One of the nodes is the common ancestor => it is the first in document order.
        // Find it and move it to the beginning.
        for (unsigned i = from; i < to; ++i) {
            if (commonAncestor == parentMatrix[i][0].get()) {
                parentMatrix[i].swap(parentMatrix[from]);
                if (from + 2 < to)
                    sortBlock(from + 1, to, parentMatrix, mayContainAttributeNodes);
                return;
            }
        }
    }

    if (mayContainAttributeNodes && commonAncestor->isElementNode()) {
        // The attribute nodes and namespace nodes of an element occur before the children of the element.
        // The namespace nodes are defined to occur before the attribute nodes.
        // The relative order of namespace nodes is implementation-dependent.
        // The relative order of attribute nodes is implementation-dependent.
        unsigned sortedEnd = from;
        // FIXME: namespace nodes are not implemented.
        for (unsigned i = sortedEnd; i < to; ++i) {
            if (auto* attr = dynamicDowncast<Attr>(parentMatrix[i][0]); attr && attr->ownerElement() == commonAncestor)
                parentMatrix[i].swap(parentMatrix[sortedEnd++]);
        }
        if (sortedEnd != from) {
            if (to - sortedEnd > 1)
                sortBlock(sortedEnd, to, parentMatrix, mayContainAttributeNodes);
            return;
        }
    }

    // Children nodes of the common ancestor induce a subdivision of our node-set.
    // Sort it according to this subdivision, and recursively sort each group.
    GCRootedHashSet<Node*> parentNodes;
    for (unsigned i = from; i < to; ++i)
        parentNodes.add(parentWithDepth(commonAncestorDepth + 1, parentMatrix[i]));

    unsigned previousGroupEnd = from;
    unsigned groupEnd = from;
    for (auto* node = commonAncestor->firstChild(); node; node = node->nextSibling()) {
        // If parentNodes contains the node, perform a linear search to move its children in the node-set to the beginning.
        if (parentNodes.contains(node)) {
            for (unsigned i = groupEnd; i < to; ++i)
                if (parentWithDepth(commonAncestorDepth + 1, parentMatrix[i]) == node)
                    parentMatrix[i].swap(parentMatrix[groupEnd++]);

            if (groupEnd - previousGroupEnd > 1)
                sortBlock(previousGroupEnd, groupEnd, parentMatrix, mayContainAttributeNodes);

            ASSERT(previousGroupEnd != groupEnd);
            previousGroupEnd = groupEnd;
#if ASSERT_ENABLED
            parentNodes.remove(node);
#endif
        }
    }

    ASSERT(parentNodes.isEmpty());
}

void NodeSet::sort() const
{
    if (m_isSorted)
        return;

    if (m_nodes.size() < 2) {
        m_isSorted = true;
        return;
    }

    if (allNodesAreInOneTree())
        sortOneTree();
    else
        sortEachTree();
    m_isSorted = true;
}

void NodeSet::sortOneTree() const
{
    unsigned nodeCount = m_nodes.size();
    if (nodeCount <= 1)
        return;

    if (nodeCount > traversalSortCutoff) {
        traversalSort();
        return;
    }

    bool containsAttributeNodes = false;

    Vector<Vector<GCPersistent<Node>>> parentMatrix(nodeCount);
    for (unsigned i = 0; i < nodeCount; ++i) {
        Borrow borrowedParentMatrix = parentMatrix;
        auto& parentsVector = borrowedParentMatrix[i];
        auto* node = m_nodes[i].get();
        parentsVector.append(node);
        if (auto* attr = dynamicDowncast<Attr>(*node)) {
            ASSERT(attr->ownerElement());
            if ((node = attr->ownerElement())) {
                parentsVector.append(node);
                containsAttributeNodes = true;
            }
        }
        while ((node = node->parentNode()))
            parentsVector.append(node);
    }
    sortBlock(0, nodeCount, parentMatrix, containsAttributeNodes);

    // It is not possible to just assign the result to m_nodes, because some nodes may get dereferenced and destroyed.
    Vector<GCPersistent<Node>> sortedNodes(ReserveCapacityTag { }, nodeCount);
    for (unsigned i = 0; i < nodeCount; ++i)
        sortedNodes.append(WTF::move(borrow(parentMatrix)[i][0]));

    m_nodes = WTF::move(sortedNodes);
}

bool NodeSet::allNodesAreInOneTree() const
{
    auto& root = treeRoot(*m_nodes.first());
    for (auto& node : m_nodes) {
        if (&treeRoot(*node) != &root)
            return false;
    }
    return true;
}

// Nodes in different trees have no defined order; keep the trees in first-seen order.
void NodeSet::sortEachTree() const
{
    GCRootedHashMap<Node*, unsigned> treeIndices;
    Vector<NodeSet> trees;
#if ASSERT_ENABLED
    GCRootedHashSet<Node*> shadowIncludingRoots;
#endif
    for (auto& node : borrow(m_nodes)) {
        bool isNewEntry = false;
        auto treeIndex = treeIndices.ensure(&treeRoot(*node), [&] {
            isNewEntry = true;
            return trees.size();
        }).iterator->value;
        if (isNewEntry) {
            // XPath doesn't cross shadow boundaries, so no two trees share a shadow-including root.
            ASSERT(shadowIncludingRoots.add(&treeRoot(*node).shadowIncludingRoot()).isNewEntry);
            trees.constructAndAppend();
        }
        borrow(trees)[treeIndex].append(*node);
    }

    Vector<GCPersistent<Node>> sortedNodes(ReserveCapacityTag { }, m_nodes.size());
    for (auto& tree : borrow(trees)) {
        tree.sortOneTree();
        sortedNodes.appendVector(tree.m_nodes);
    }

    m_nodes = WTF::move(sortedNodes);
}

void NodeSet::traversalSort() const
{
    GCRootedHashSet<Node*> nodes;
    bool containsAttributeNodes = false;

    unsigned nodeCount = m_nodes.size();
    ASSERT(nodeCount > 1);
    for (auto& node : borrow(m_nodes)) {
        nodes.add(node.get());
        if (is<Attr>(*node))
            containsAttributeNodes = true;
    }

    Vector<GCPersistent<Node>> sortedNodes(ReserveCapacityTag { }, nodeCount);

    for (auto* node = &treeRoot(*m_nodes.first()); node; node = NodeTraversal::next(*node)) {
        if (nodes.contains(node))
            sortedNodes.append(*node);

        if (!containsAttributeNodes)
            continue;

        auto* element = dynamicDowncast<Element>(*node);
        if (!element || !element->hasAttributes())
            continue;

        Ref elementData = *element->elementData();
        for (auto& attribute : elementData->attributes()) {
            auto* attr = WTF::getPtr(element->attrIfExists(attribute.name()));
            if (attr && nodes.contains(attr))
                sortedNodes.append(*attr);
        }
    }

    ASSERT(sortedNodes.size() == nodeCount);
    m_nodes = WTF::move(sortedNodes);
}

Node* NodeSet::firstNode() const
{
    if (isEmpty())
        return nullptr;

    sort(); // FIXME: fully sorting the node-set just to find its first node is wasteful.
    return m_nodes.at(0).get();
}

Node* NodeSet::anyNode() const
{
    if (isEmpty())
        return nullptr;

    return m_nodes.at(0).get();
}

} // namespace WebCore::XPath
