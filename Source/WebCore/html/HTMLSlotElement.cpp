/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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
#include "HTMLSlotElement.h"

#include "AXObjectCache.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventNames.h"
#include "HTMLNames.h"
#include "InspectorInstrumentation.h"
#include "JSHTMLSlotElement.h"
#include "MutationObserver.h"
#include "ShadowRoot.h"
#include "SlotAssignment.h"
#include "Text.h"
#include <wtf/SetForScope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLSlotElement);

using namespace HTMLNames;

HTMLSlotElement& HTMLSlotElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLSlotElement(tagName, document);
}

HTMLSlotElement::HTMLSlotElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
{
    ASSERT(hasTagName(slotTag));
}

HTMLSlotElement::NeedsPostConnectionSteps HTMLSlotElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    SetForScope isInInsertedIntoAncestor { m_isInInsertedIntoAncestor, true };

    auto insertionResult = HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);
    ASSERT_UNUSED(insertionResult, insertionResult == NeedsPostConnectionSteps::No);

    if (insertionType.treeScopeChanged && isInShadowTree()) {
        if (auto* shadowRoot = containingShadowRoot())
            shadowRoot->addSlotElementByName(attributeWithoutSynchronization(nameAttr), *this);
    }

    if (!insertionType.connectedToDocument)
        return NeedsPostConnectionSteps::No;
    return NeedsPostConnectionSteps::Yes;
}

void HTMLSlotElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    if (removalType.treeScopeChanged && oldParentOfRemovedTree.isInShadowTree()) {
        auto* oldShadowRoot = oldParentOfRemovedTree.containingShadowRoot();
        ASSERT(oldShadowRoot);
        oldShadowRoot->removeSlotElementByName(attributeWithoutSynchronization(nameAttr), *this, oldParentOfRemovedTree);
    }

    HTMLElement::removingSteps(removalType, oldParentOfRemovedTree);
}

void HTMLSlotElement::childrenChanged(const ChildChange& childChange)
{
    HTMLElement::childrenChanged(childChange);

    if (isInShadowTree()) {
        if (auto* shadowRoot = containingShadowRoot())
            shadowRoot->slotFallbackDidChange(*this);
    }
}

void HTMLSlotElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason reason)
{
    HTMLElement::attributeChanged(name, oldValue, newValue, reason);

    if (isInShadowTree() && name == nameAttr) {
        if (auto* shadowRoot = containingShadowRoot())
            shadowRoot->renameSlotElement(*this, oldValue, newValue);
    }
}

void HTMLSlotElement::postConnectionSteps()
{
    HTMLElement::postConnectionSteps();
    if (selfOrPrecedingNodesAffectDirAuto())
        updateEffectiveTextDirection();
}

const Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>* HTMLSlotElement::assignedNodes() const
{
    auto* shadowRoot = containingShadowRoot();
    if (!shadowRoot)
        return nullptr;

    return shadowRoot->assignedNodesForSlot(*this);
}

static void flattenAssignedNodes(Vector<GCPersistent<Node>>& nodes, const HTMLSlotElement& slot)
{
    if (!slot.containingShadowRoot())
        return;

    auto* assignedNodes = slot.assignedNodes();
    if (!assignedNodes) {
        for (Node* child = slot.firstChild(); child; child = child->nextSibling()) {
            if (auto* slot = dynamicDowncast<HTMLSlotElement>(*child))
                flattenAssignedNodes(nodes, *slot);
            else if (isAnyOf<Text, Element>(*child))
                nodes.append(*child);
        }
        return;
    }
    for (auto& weakNode : *assignedNodes) {
        auto* node = weakNode.get();
        if (!node) [[unlikely]] {
            ASSERT_NOT_REACHED();
            continue;
        }
        if (auto* slot = dynamicDowncast<HTMLSlotElement>(*node); slot && slot->containingShadowRoot())
            flattenAssignedNodes(nodes, *slot);
        else
            nodes.append(*node);
    }
}

Vector<GCPersistent<Node>> HTMLSlotElement::assignedNodes(const AssignedNodesOptions& options) const
{
    if (options.flatten) {
        if (!isInShadowTree())
            return { };
        Vector<GCPersistent<Node>> nodes;
        flattenAssignedNodes(nodes, *this);
        return nodes;
    }

    if (auto* nodes = assignedNodes()) {
        Vector<GCPersistent<Node>> result;
        result.reserveInitialCapacity(nodes->size());
        for (auto& nodeWeakPtr : *nodes) {
            if (auto* node = nodeWeakPtr.get())
                result.append(*node);
        }
        return result;
    }

    return { };
}

Vector<GCPersistent<Element>> HTMLSlotElement::assignedElements(const AssignedNodesOptions& options) const
{
    Vector<GCPersistent<Element>> result;
    for (auto& node : assignedNodes(options)) {
        if (auto* element = dynamicDowncast<Element>(node.get()))
            result.append(*element);
    }
    return result;
}

void HTMLSlotElement::assign(FixedVector<ElementOrText>&& nodes)
{
    for (auto& weakNode : m_manuallyAssignedNodes) {
        if (auto* node = weakNode.get())
            node->setManuallyAssignedSlot(nullptr);
    }

    auto previous = std::exchange(m_manuallyAssignedNodes, { });
    HashSet<GCPersistent<Node>> seenNodes;
    m_manuallyAssignedNodes = WTF::compactMap(nodes, [&seenNodes](ElementOrText& node) -> std::optional<GCWeak<Node, WeakPtrImplWithEventTargetData>> {
        return WTF::switchOn(node,
            [&seenNodes]<typename T>(GCPersistent<T>& node) -> std::optional<GCWeak<Node, WeakPtrImplWithEventTargetData>> {
                if (seenNodes.contains(node.get()))
                    return std::nullopt;
                seenNodes.add(GCPersistent<Node> { *node });
                return GCWeak<Node, WeakPtrImplWithEventTargetData> { *node };
            }
        );
    });

    if (auto* shadowRoot = containingShadowRoot(); shadowRoot && shadowRoot->slotAssignmentMode() == SlotAssignmentMode::Manual)
        shadowRoot->slotManualAssignmentDidChange(*this, previous, m_manuallyAssignedNodes);
    else {
        for (auto& weakNode : m_manuallyAssignedNodes) {
            auto* node = weakNode.get();
            if (!node)
                continue;
            if (auto* previousSlot = node->manuallyAssignedSlot()) {
                previousSlot->removeManuallyAssignedNode(*node);
                if (auto* shadowRootOfPreviousSlot = previousSlot->containingShadowRoot(); shadowRootOfPreviousSlot && node->parentNode() == shadowRootOfPreviousSlot->host())
                    shadowRootOfPreviousSlot->didRemoveManuallyAssignedNode(*previousSlot, *node);
            }
            node->setManuallyAssignedSlot(this);
        }
    }
}

void HTMLSlotElement::removeManuallyAssignedNode(Node& node)
{
    m_manuallyAssignedNodes.removeFirst(&node);
}

void HTMLSlotElement::enqueueSlotChangeEvent()
{
    // https://dom.spec.whatwg.org/#signal-a-slot-change
    if (!m_inSignalSlotList) {
        m_inSignalSlotList = true;
        MutationObserver::enqueueSlotChangeEvent(*this);
    }

    InspectorInstrumentation::didChangeAssignedNodes(*this);
}

void HTMLSlotElement::dispatchSlotChangeEvent()
{
    m_inSignalSlotList = false;

    auto& event = Event::create(eventNames().slotchangeEvent, Event::CanBubble::Yes, Event::IsCancelable::No);
    event.setTarget(this);
    dispatchEvent(event);
}

void HTMLSlotElement::updateAccessibilityOnSlotChange() const
{
    if (CheckedPtr cache = document().existingAXObjectCache())
        cache->onSlottedContentChange(*this);
}

} // namespace WebCore
