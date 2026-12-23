/*
 * Copyright (C) 2025-2026 Apple Inc. All rights reserved.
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
#include "HTMLSelectedContentElement.h"

#include "Document.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementChildIteratorInlines.h"
#include "HTMLElement.h"
#include "HTMLNames.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "JSHTMLSelectedContentElement.h"
#include "Settings.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLSelectedContentElement);

using namespace HTMLNames;

HTMLSelectedContentElement::HTMLSelectedContentElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document, { })
{
    ASSERT(hasTagName(selectedcontentTag));
}

HTMLSelectedContentElement& HTMLSelectedContentElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLSelectedContentElement(tagName, document);
}

auto HTMLSelectedContentElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree) -> NeedsPostConnectionSteps
{
    HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);

    ASSERT(document().settings().htmlEnhancedSelectEnabled());
    ASSERT(!document().settings().mutationEventsEnabled());

    auto* select = updateOwningSelect();

    if (insertionType.connectedToDocument) {
        if (!m_isDisabled && select)
            select->queueSelectedContentUpdate();
        return NeedsPostConnectionSteps::Yes;
    }
    return NeedsPostConnectionSteps::No;
}

void HTMLSelectedContentElement::postConnectionSteps()
{
    if (auto* select = m_owningSelect.get())
        select->performPendingSelectedContentUpdate();
}

void HTMLSelectedContentElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    HTMLElement::removingSteps(removalType, oldParentOfRemovedTree);

    bool wasDisabled = m_isDisabled;
    auto* select = updateOwningSelect();
    if (wasDisabled && !m_isDisabled && select)
        select->queueSelectedContentUpdate();
}

void HTMLSelectedContentElement::movingSteps(MovingType movingType, ContainerNode& oldParent, Node& subtreeRoot)
{
    HTMLElement::movingSteps(movingType, oldParent, subtreeRoot);

    auto* oldSelect = m_owningSelect.get();
    bool wasDisabled = m_isDisabled;
    auto* select = updateOwningSelect();
    if (m_isDisabled || !select || !select->updatesSelectedContent())
        return;

    if (!wasDisabled && select == oldSelect)
        return;

    select->queueSelectedContentUpdate();
}

void HTMLSelectedContentElement::updateFromOption(HTMLOptionElement* option)
{
    if (option)
        option->cloneIntoSelectedContent(*this);
    else
        removeChildren();
}

void HTMLSelectedContentElement::updateFromOptions(const GCRootedVector<HTMLOptionElement*>& options)
{
    ASSERT(document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled());

    NodeVector clones;
    for (auto* option : options)
        clones.append(&option->cloneForSelectedContent());
    replaceChildrenWithoutValidityCheck(WTF::move(clones));
}

void HTMLSelectedContentElement::updateClonedOptionSelectedStates()
{
    ASSERT(document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled());

    for (auto& clone : childrenOfType<HTMLOptionElement>(*this)) {
        if (auto* option = clone.selectedContentSource())
            clone.setSelectedState(option->ownerSelectElement() == m_owningSelect.get() && option->selected());
    }
}

// https://html.spec.whatwg.org/#update-a-selectedcontent-element's-select
HTMLSelectElement* HTMLSelectedContentElement::updateOwningSelect()
{
    HTMLSelectElement* nearestAncestorSelect = nullptr;
    m_isDisabled = false;
    for (auto& ancestor : ancestorsOfType<HTMLElement>(*this)) {
        if (auto* select = dynamicDowncast<HTMLSelectElement>(ancestor)) {
            if (!nearestAncestorSelect) {
                nearestAncestorSelect = select;
                continue;
            }
            m_isDisabled = true;
            break;
        }
        if (isAnyOf<HTMLOptionElement, HTMLSelectedContentElement>(ancestor)) {
            m_isDisabled = true;
            break;
        }
    }

    if (m_owningSelect != nearestAncestorSelect) {
        if (auto* oldSelect = m_owningSelect.get())
            oldSelect->unregisterSelectedContentElement();
        m_owningSelect = nearestAncestorSelect;
        if (nearestAncestorSelect)
            nearestAncestorSelect->registerSelectedContentElement();
    }

    return nearestAncestorSelect;
}

} // namespace WebCore
