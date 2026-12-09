/*
 * Copyright (C) 2010, 2011 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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
#include "HTMLDetailsElement.h"

#include "AXObjectCache.h"
#include "ContainerNodeInlines.h"
#include "DocumentView.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "EventLoop.h"
#include "EventNames.h"
#include "HTMLSlotElement.h"
#include "HTMLStyleElement.h"
#include "HTMLSummaryElement.h"
#include "JSHTMLDetailsElement.h"
#include "LocalizedStrings.h"
#include "MouseEvent.h"
#include "PseudoClassChangeInvalidation.h"
#include "ScriptDisallowedScope.h"
#include "ShadowRoot.h"
#include "ShouldNotFireMutationEventsScope.h"
#include "SlotAssignment.h"
#include "Text.h"
#include "ToggleEvent.h"
#include "ToggleEventTask.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "UserAgentParts.h"
#include "UserAgentStyle.h"
#include "UserAgentStyleSheets.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <JavaScriptCore/SlotVisitorInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLDetailsElement);

using namespace HTMLNames;

static const AtomString& summarySlotName()
{
    static MainThreadNeverDestroyed<const AtomString> summarySlot("summarySlot"_s);
    return summarySlot;
}

class DetailsSlotAssignment final : public NamedSlotAssignment {
private:
    void hostChildElementDidChange(const Element&, ShadowRoot&) override;
    // The assignment doesn't depend on the slot attribute.
    void hostChildElementDidChangeSlotAttribute(Element&, const AtomString&, const AtomString&, ShadowRoot&) final { }
    NODELETE const AtomString& slotNameForHostChild(const Node&) const override;
};

void DetailsSlotAssignment::hostChildElementDidChange(const Element& childElement, ShadowRoot& shadowRoot)
{
    Ref details = downcast<HTMLDetailsElement>(*shadowRoot.host());
    bool isInserted = childElement.parentNode() == details.ptr();

    if (!is<HTMLSummaryElement>(childElement)) {
        didChangeSlot(NamedSlotAssignment::defaultSlotName(), shadowRoot, RenderTreeUpdate::ByCaller);
        if (isInserted)
            didInsertSlottable(NamedSlotAssignment::defaultSlotName(), shadowRoot);
        else
            didRemoveSlottable(NamedSlotAssignment::defaultSlotName(), shadowRoot);
        return;
    }

    auto previousFirstSummary = firstAssignedNodeBeforeChange(summarySlotName());

    // Don't check whether this is the first summary element
    // since we don't know the answer when this function is called inside Element::removedFrom.
    didChangeSlot(summarySlotName(), shadowRoot, RenderTreeUpdate::ByCaller);

    if (isInserted)
        didInsertSlottable(slotNameForHostChild(childElement), shadowRoot);
    else {
        didRemoveSlottable(summarySlotName(), shadowRoot);
        didRemoveSlottable(NamedSlotAssignment::defaultSlotName(), shadowRoot);
    }

    // The first summary is assigned to the summary slot. Rebuild the summaries the change moved between the slots.
    // The changed summary itself is rebuilt by the insertion or removal.
    auto reassign = [&](RefPtr<Element> summary, const AtomString& oldSlotName) {
        if (summary && summary != &childElement && summary->parentNode() == details.ptr())
            didReassignSlottable(*summary, oldSlotName, shadowRoot);
    };
    RefPtr firstSummary = childrenOfType<HTMLSummaryElement>(details).first();
    if (previousFirstSummary) {
        if (previousFirstSummary->get() != firstSummary.get()) {
            reassign(dynamicDowncast<Element>(previousFirstSummary->get()), summarySlotName());
            reassign(firstSummary, NamedSlotAssignment::defaultSlotName());
        }
    } else {
        // The previous first summary is not known so rebuild both candidates.
        reassign(firstSummary, NamedSlotAssignment::defaultSlotName());
        if (firstSummary == &childElement)
            reassign(Traversal<HTMLSummaryElement>::nextSibling(*firstSummary), summarySlotName());
    }

    if (CheckedPtr cache = details->document().existingAXObjectCache())
        cache->onDetailsSummarySlotChange(details);
}

NODELETE SUPPRESS_NODELETE const AtomString& DetailsSlotAssignment::slotNameForHostChild(const Node& child) const
{
    GCKeepAliveRef details = downcast<HTMLDetailsElement>(*child.parentNode());

    // The first summary child gets assigned to the summary slot.
    if (is<HTMLSummaryElement>(child)) {
        if (&child == childrenOfType<HTMLSummaryElement>(details).first())
            return summarySlotName();
    }
    return NamedSlotAssignment::defaultSlotName();
}

HTMLDetailsElement& HTMLDetailsElement::create(const QualifiedName& tagName, Document& document)
{
    GCKeepAliveRef details = *new HTMLDetailsElement(tagName, document);
    details->addShadowRoot(ShadowRoot::create(document, makeUnique<DetailsSlotAssignment>()));
    return details;
}

HTMLDetailsElement::HTMLDetailsElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
{
    ASSERT(hasTagName(detailsTag));
}

HTMLDetailsElement::~HTMLDetailsElement() = default;

void HTMLDetailsElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    GCKeepAliveRef document = this->document();
    Ref summarySlot = HTMLSlotElement::create(slotTag, document);
    ScriptDisallowedScope::EventAllowedScope summarySlotScope { summarySlot };
    summarySlot->setAttributeWithoutSynchronization(nameAttr, summarySlotName());

    GCKeepAliveRef defaultSummary = HTMLSummaryElement::create(summaryTag, document);
    ScriptDisallowedScope::EventAllowedScope defaultSummaryScope { defaultSummary };
    defaultSummary->appendChild(Text::create(document, defaultDetailsSummaryText()));
    m_defaultSummary = defaultSummary.get();

    summarySlot->appendChild(defaultSummary);
    ScriptDisallowedScope::EventAllowedScope rootScope { root };
    root.appendChild(summarySlot);
    m_summarySlot = WTF::move(summarySlot);

    Ref defaultSlot = HTMLSlotElement::create(slotTag, document);
    ScriptDisallowedScope::EventAllowedScope defaultSlotScope { defaultSlot };
    defaultSlot->setUserAgentPart(UserAgentParts::detailsContent());
    ASSERT(!hasAttributeWithoutSynchronization(openAttr));
    defaultSlot->setInlineStyleProperty(CSSPropertyID::ContentVisibility, CSSValueID::Hidden);
    defaultSlot->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::Block);
    root.appendChild(defaultSlot);
    m_defaultSlot.set(*this, WTF::move(defaultSlot));

    static MainThreadNeverDestroyed<const String> stylesheet(StringImpl::createWithoutCopying(detailsElementShadowUserAgentStyleSheet));
    Ref style = HTMLStyleElement::create(document);
    ScriptDisallowedScope::EventAllowedScope styleScope { style };
    style->setTextContent(String { stylesheet });
    root.appendChild(WTF::move(style));
}

bool HTMLDetailsElement::isActiveSummary(const HTMLSummaryElement& summary) const
{
    auto* summarySlot = m_summarySlot.get();
    if (!summarySlot->assignedNodes())
        return &summary == m_defaultSummary;

    if (summary.parentNode() != this)
        return false;

    auto* slot = shadowRoot()->findAssignedSlot(summary);
    return slot && slot == summarySlot;
}

void HTMLDetailsElement::queueDetailsToggleEventTask(ToggleState oldState, ToggleState newState)
{
    if (!m_toggleEventTask)
        lazyInitialize(m_toggleEventTask, ToggleEventTask::create(*this));

    RefPtr { m_toggleEventTask }->queue(oldState, newState, nullptr);
}

void HTMLDetailsElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
    if (name == openAttr) {
        if (oldValue != newValue) {
            RefPtr root = shadowRoot();
            RefPtr defaultSlot = m_defaultSlot.copyRef();
            ASSERT(root);
            auto isOpen = !newValue.isNull();
            Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Open, isOpen);
            m_isOpen = isOpen;
            if (!newValue.isNull()) {
                defaultSlot->removeInlineStyleProperty(CSSPropertyID::ContentVisibility);
                queueDetailsToggleEventTask(ToggleState::Closed, ToggleState::Open);
                if (!attributeWithoutSynchronization(nameAttr).isEmpty()) {
                    ShouldNotFireMutationEventsScope scope(document());
                    for (auto& otherDetailsElement : otherElementsInNameGroup())
                        otherDetailsElement->removeAttribute(openAttr);
                }
            } else {
                defaultSlot->setInlineStyleProperty(CSSPropertyID::ContentVisibility, CSSValueID::Hidden);
                queueDetailsToggleEventTask(ToggleState::Open, ToggleState::Closed);
            }
        }
    } else if (name == nameAttr)
        ensureDetailsExclusivityAfterMutation();
}

Node::NeedsPostConnectionSteps HTMLDetailsElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);

    m_shouldCloseElementAfterInsertion = shouldClose();

    if (!insertionType.connectedToDocument)
        return NeedsPostConnectionSteps::No;
    return NeedsPostConnectionSteps::Yes;
}

void HTMLDetailsElement::postConnectionSteps()
{
    // FIXME: Spec makes this DOM mutation synchronously in "insertion steps"
    // but our current model of insertionSteps is not compatible with that.
    if (hasAttributeWithoutSynchronization(openAttr) && m_shouldCloseElementAfterInsertion) {
        ShouldNotFireMutationEventsScope scope(document());
        toggleOpen();
    }
    m_shouldCloseElementAfterInsertion = false;
}

Vector<Ref<HTMLDetailsElement>> HTMLDetailsElement::otherElementsInNameGroup() const
{
    Vector<Ref<HTMLDetailsElement>> otherElementsInNameGroup;
    const auto& detailElementName = attributeWithoutSynchronization(nameAttr);
    for (Ref element : descendantsOfType<HTMLDetailsElement>(rootNode())) {
        if (element.ptr() != this && element->attributeWithoutSynchronization(nameAttr) == detailElementName)
            otherElementsInNameGroup.append(WTF::move(element));
    }
    return otherElementsInNameGroup;
}

void HTMLDetailsElement::ensureDetailsExclusivityAfterMutation()
{
    if (!shouldClose())
        return;
    ShouldNotFireMutationEventsScope scope(document());
    toggleOpen();
}

bool HTMLDetailsElement::shouldClose() const
{
    const auto& detailElementName = attributeWithoutSynchronization(nameAttr);
    if (hasAttributeWithoutSynchronization(openAttr) && !detailElementName.isEmpty()) {
        for (auto& otherElement : otherElementsInNameGroup()) {
            if (otherElement->hasAttributeWithoutSynchronization(openAttr))
                return true;
        }
    }
    return false;
}

void HTMLDetailsElement::toggleOpen()
{
    setBooleanAttribute(HTMLNames::openAttr, !hasAttributeWithoutSynchronization(HTMLNames::openAttr));
}

bool HTMLDetailsElement::isOpen() const
{
    return m_isOpen;
}

template<typename Visitor>
void HTMLDetailsElement::visitGCMembers(Visitor& visitor) const
{
    HTMLElement::visitGCMembers(visitor);
    m_defaultSlot.visit(visitor, *this);
}

template void HTMLDetailsElement::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void HTMLDetailsElement::visitGCMembers(JSC::SlotVisitor&) const;

} // namespace WebCore
