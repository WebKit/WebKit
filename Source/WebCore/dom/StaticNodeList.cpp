/*
 * Copyright (C) 2007, 2010 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StaticNodeList.h"

#include "GCRootedContainers.h"
#include "JSNodeList.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(StaticNodeList, NodeList);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(StaticWrapperNodeList, NodeList);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(StaticElementList, NodeList);

StaticNodeList::StaticNodeList(Vector<GCPersistent<Node>>&& nodes)
{
    GCRootedVector<Node*> rawNodes;
    rawNodes.reserveInitialCapacity(nodes.size());
    for (auto& node : nodes)
        rawNodes.append(node.get());
    nodes.clear();
    m_nodes.set(*this, rawNodes.span());
    reportExtraMemoryAllocated(StaticNodeList::memoryCost());
}

StaticNodeList::StaticNodeList(std::span<Node* const> nodes)
{
    m_nodes.set(*this, nodes);
    reportExtraMemoryAllocated(StaticNodeList::memoryCost());
}

StaticNodeList::~StaticNodeList() = default;

unsigned StaticNodeList::length() const
{
    return m_nodes.size();
}

Node* StaticNodeList::item(unsigned index) const
{
    if (index < m_nodes.size())
        return m_nodes.at(index);
    return nullptr;
}

unsigned StaticWrapperNodeList::length() const
{
    return m_nodeList->length();
}

Node* StaticWrapperNodeList::item(unsigned index) const
{
    return m_nodeList->item(index);
}

StaticElementList::StaticElementList(Vector<GCPersistent<Element>>&& elements)
{
    m_elements.set(*this, elements);
    elements.clear();
    reportExtraMemoryAllocated(StaticElementList::memoryCost());
}

StaticElementList::StaticElementList(std::span<Element* const> elements)
{
    m_elements.set(*this, elements);
    reportExtraMemoryAllocated(StaticElementList::memoryCost());
}

unsigned StaticElementList::length() const
{
    return m_elements.size();
}

Element* StaticElementList::item(unsigned index) const
{
    if (index < m_elements.size())
        return m_elements.at(index);
    return nullptr;
}

} // namespace WebCore
