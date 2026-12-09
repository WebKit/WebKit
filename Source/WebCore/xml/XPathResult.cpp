/*
 * Copyright (C) 2005 Frerich Raabe <raabe@kde.org>
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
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
#include "XPathResult.h"

#include "Document.h"
#include "ExceptionOr.h"
#include "JSXPathResult.h"
#include "XPathEvaluator.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(XPathResult);

XPathResult::XPathResult(Document& document, const XPath::Value& value)
{
    didConstructGCRoot(this);
    value.switchOn(
        [&](bool boolean) {
            m_resultType = BOOLEAN_TYPE;
            m_scalarValue = boolean;
        },
        [&](double number) {
            m_resultType = NUMBER_TYPE;
            m_scalarValue = number;
        },
        [&](const String& string) {
            m_resultType = STRING_TYPE;
            m_scalarValue = string;
        },
        [&](const XPath::NodeSet& nodeSet) {
            m_resultType = UNORDERED_NODE_ITERATOR_TYPE;
            m_isNodeSet = true;
            m_nodesAreSorted = nodeSet.isSorted();
            m_subtreesAreDisjoint = nodeSet.subtreesAreDisjoint();
            Vector<Ref<Node>> nodes;
            nodes.reserveInitialCapacity(nodeSet.size());
            for (auto& node : nodeSet)
                nodes.append(node.copyRef());
            m_nodes.set(*this, nodes);
            m_document.set(*this, &document);
            m_domTreeVersion = document.domTreeVersion();
        }
    );
}

XPath::NodeSet XPathResult::nodeSet() const
{
    XPath::NodeSet nodeSet;
    nodeSet.reserveCapacity(m_nodes.size());
    for (size_t i = 0; i < m_nodes.size(); ++i)
        nodeSet.append(m_nodes[i]);
    nodeSet.markSorted(m_nodesAreSorted);
    nodeSet.markSubtreesDisjoint(m_subtreesAreDisjoint);
    return nodeSet;
}

XPath::Value XPathResult::value() const
{
    if (m_isNodeSet)
        return XPath::Value { nodeSet() };
    return WTF::switchOn(m_scalarValue, [](const auto& scalar) {
        return XPath::Value { scalar };
    });
}

void XPathResult::sortNodes() const
{
    if (m_nodesAreSorted)
        return;
    auto nodeSet = this->nodeSet();
    nodeSet.sort();
    Vector<Ref<Node>> nodes;
    nodes.reserveInitialCapacity(nodeSet.size());
    for (auto& node : nodeSet)
        nodes.append(node.copyRef());
    m_nodes.set(*this, nodes);
    m_nodesAreSorted = true;
}

ExceptionOr<void> XPathResult::convertTo(unsigned short type)
{
    switch (type) {
    case ANY_TYPE:
        break;
    case NUMBER_TYPE:
        m_resultType = type;
        m_scalarValue = value().toNumber();
        m_isNodeSet = false;
        break;
    case STRING_TYPE:
        m_resultType = type;
        m_scalarValue = value().toString();
        m_isNodeSet = false;
        break;
    case BOOLEAN_TYPE:
        m_resultType = type;
        m_scalarValue = value().toBoolean();
        m_isNodeSet = false;
        break;
    case UNORDERED_NODE_ITERATOR_TYPE:
    case UNORDERED_NODE_SNAPSHOT_TYPE:
    case ANY_UNORDERED_NODE_TYPE:
    case FIRST_ORDERED_NODE_TYPE: // This is correct - singleNodeValue() will take care of ordering.
        if (!m_isNodeSet)
            return Exception { ExceptionCode::TypeError };
        m_resultType = type;
        break;
    case ORDERED_NODE_ITERATOR_TYPE:
    case ORDERED_NODE_SNAPSHOT_TYPE:
        if (!m_isNodeSet)
            return Exception { ExceptionCode::TypeError };
        sortNodes();
        m_resultType = type;
        break;
    }
    return { };
}

unsigned short XPathResult::resultType() const
{
    return m_resultType;
}

ExceptionOr<double> XPathResult::numberValue() const
{
    if (resultType() != NUMBER_TYPE)
        return Exception { ExceptionCode::TypeError };
    return value().toNumber();
}

ExceptionOr<String> XPathResult::stringValue() const
{
    if (resultType() != STRING_TYPE)
        return Exception { ExceptionCode::TypeError };
    return value().toString();
}

ExceptionOr<bool> XPathResult::booleanValue() const
{
    if (resultType() != BOOLEAN_TYPE)
        return Exception { ExceptionCode::TypeError };
    return value().toBoolean();
}

ExceptionOr<Node*> XPathResult::singleNodeValue() const
{
    if (resultType() != ANY_UNORDERED_NODE_TYPE && resultType() != FIRST_ORDERED_NODE_TYPE)
        return Exception { ExceptionCode::TypeError };

    // Like XPath::NodeSet::firstNode(), sort on first use (and keep the order).
    if (resultType() == FIRST_ORDERED_NODE_TYPE)
        sortNodes();
    return m_nodes.isEmpty() ? nullptr : m_nodes.at(0);
}

bool XPathResult::invalidIteratorState() const
{
    if (resultType() != UNORDERED_NODE_ITERATOR_TYPE && resultType() != ORDERED_NODE_ITERATOR_TYPE)
        return false;

    ASSERT(m_document);
    return m_document->domTreeVersion() != m_domTreeVersion;
}

ExceptionOr<unsigned> XPathResult::snapshotLength() const
{
    if (resultType() != UNORDERED_NODE_SNAPSHOT_TYPE && resultType() != ORDERED_NODE_SNAPSHOT_TYPE)
        return Exception { ExceptionCode::TypeError };

    return m_nodes.size();
}

ExceptionOr<Node*> XPathResult::iterateNext()
{
    if (resultType() != UNORDERED_NODE_ITERATOR_TYPE && resultType() != ORDERED_NODE_ITERATOR_TYPE)
        return Exception { ExceptionCode::TypeError };

    if (invalidIteratorState())
        return Exception { ExceptionCode::InvalidStateError };

    if (m_nodeSetPosition >= m_nodes.size())
        return nullptr;

    return m_nodes.at(m_nodeSetPosition++);
}

ExceptionOr<Node*> XPathResult::snapshotItem(unsigned index)
{
    if (resultType() != UNORDERED_NODE_SNAPSHOT_TYPE && resultType() != ORDERED_NODE_SNAPSHOT_TYPE)
        return Exception { ExceptionCode::TypeError };

    if (index >= m_nodes.size())
        return nullptr;

    return m_nodes.at(index);
}

} // namespace WebCore
