/*
 * Copyright (C) 2005-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "SplitElementCommand.h"

#include "CompositeEditCommand.h"
#include "Element.h"
#include "ElementInlines.h"
#include "HTMLNames.h"
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>

namespace WebCore {

SplitElementCommand::SplitElementCommand(Element& element, Node& atChild)
    : SimpleEditCommand(element.document())
    , m_element2(element)
    , m_atChild(atChild)
{
    ASSERT(m_atChild->parentNode() == m_element2.get());
}

SplitElementCommand::~SplitElementCommand() = default;

void SplitElementCommand::executeApply()
{
    if (m_atChild->parentNode() != m_element2.get())
        return;
    
    auto& element2 = *m_element2;
    GCRootedVector<Node*> children;
    for (auto* node = element2.firstChild(); node != m_atChild.get(); node = node->nextSibling())
        children.append(node);

    auto* parent = element2.parentNode();
    if (!parent || !parent->hasEditableStyle())
        return;
    auto* element1 = m_element1.get();
    if (parent->insertBefore(*element1, &element2).hasException())
        return;

    // Delete id attribute from the second element because the same id cannot be used for more than one element
    element2.removeAttribute(HTMLNames::idAttr);

    for (auto* child : children)
        element1->appendChild(*child);
}
    
void SplitElementCommand::doApply()
{
    m_element1 = &m_element2->cloneElementWithoutChildren(document(), nullptr);
    
    executeApply();
}

void SplitElementCommand::doUnapply()
{
    auto* element1 = m_element1.get();
    auto& element2 = *m_element2;
    if (!element1 || !element1->hasEditableStyle() || !element2.hasEditableStyle())
        return;

    GCRootedVector<Node*> children;
    for (auto* node = element1->firstChild(); node; node = node->nextSibling())
        children.append(node);

    auto* refChild = element2.firstChild();

    for (auto* child : children)
        element2.insertBefore(*child, refChild);

    // Recover the id attribute of the original element.
    const AtomString& id = element1->getIdAttribute();
    if (!id.isNull())
        element2.setIdAttribute(id);

    element1->remove();
}

void SplitElementCommand::doReapply()
{
    if (!m_element1)
        return;
    
    executeApply();
}

#ifndef NDEBUG
void SplitElementCommand::getNodesInCommand(NodeSet& nodes)
{
    addNodeAndDescendants(m_element1.get(), nodes);
    addNodeAndDescendants(m_element2.get(), nodes);
    addNodeAndDescendants(m_atChild.get(), nodes);
}
#endif
    
} // namespace WebCore
