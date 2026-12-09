/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *           (C) 2006 Alexey Proskuryakov (ap@nypop.com)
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
#include "HTMLOptGroupElement.h"

#include "Document.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementIterator.h"
#include "HTMLDivElement.h"
#include "HTMLLegendElement.h"
#include "HTMLNames.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "HTMLSlotElement.h"
#include "JSHTMLOptGroupElement.h"
#include "PseudoClassChangeInvalidation.h"
#include "NodeRenderStyle.h"
#include "ScriptDisallowedScope.h"
#include "Settings.h"
#include "StyleResolver.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "UserAgentParts.h"
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLOptGroupElement);

using namespace HTMLNames;

inline HTMLOptGroupElement::HTMLOptGroupElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
{
    ASSERT(hasTagName(optgroupTag));
}

HTMLOptGroupElement& HTMLOptGroupElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLOptGroupElement(tagName, document);
}

void HTMLOptGroupElement::invalidateShadowTree()
{
    if (m_shadowTreeNeedsUpdate)
        return;

    if (!document().settings().htmlEnhancedSelectEnabled())
        return;

    m_shadowTreeNeedsUpdate = true;
    if (isConnected())
        document().addElementWithPendingUserAgentShadowTreeUpdate(*this);
}

void HTMLOptGroupElement::updateUserAgentShadowTree()
{
    if (!m_shadowTreeNeedsUpdate)
        return;

    m_shadowTreeNeedsUpdate = false;
    document().removeElementWithPendingUserAgentShadowTreeUpdate(*this);

    if (!m_ownerSelect && !userAgentShadowRoot())
        return;

    bool showLabel = m_ownerSelect && !legendElement();

    if (!userAgentShadowRoot()) {
        if (!showLabel)
            return;

        ensureUserAgentShadowRoot();
    }

    GCKeepAliveRef labelContainer = *m_labelContainer;

    ScriptDisallowedScope::EventAllowedScope labelContainerScope { labelContainer };

    if (auto label = groupLabelText(); labelContainer->textContent() != label)
        labelContainer->setTextContent(WTF::move(label));

    if (showLabel)
        labelContainer->removeInlineStyleProperty(CSSPropertyID::Display);
    else
        labelContainer->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
}

void HTMLOptGroupElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    GCKeepAliveRef document = this->document();
    ScriptDisallowedScope::EventAllowedScope rootScope { root };

    Ref labelContainer = HTMLDivElement::create(document);
    ScriptDisallowedScope::EventAllowedScope labelContainerScope { labelContainer };
    labelContainer->setUserAgentPart(UserAgentParts::internalOptgroupLabel());
    m_labelContainer = labelContainer;
    root.appendChild(WTF::move(labelContainer));

    root.appendChild(HTMLSlotElement::create(slotTag, document));
}

auto HTMLOptGroupElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree) -> NeedsPostConnectionSteps
{
    auto result = HTMLElement::insertionSteps(insertionType, parentOfInsertedTree);

    if (insertionType.connectedToDocument && m_shadowTreeNeedsUpdate)
        document().addElementWithPendingUserAgentShadowTreeUpdate(*this);

    if (!m_ownerSelect) {
        if (GCKeepAlivePtr select = HTMLSelectElement::findOwnerSelect(parentNode(), HTMLSelectElement::ExcludeOptGroup::Yes)) {
            m_ownerSelect = select.get();
            select->setRecalcListItems();
            invalidateShadowTree();
        }
    }

    return result;
}

void HTMLOptGroupElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    HTMLElement::removingSteps(removalType, oldParentOfRemovedTree);

    if (removalType.disconnectedFromDocument && m_shadowTreeNeedsUpdate)
        document().removeElementWithPendingUserAgentShadowTreeUpdate(*this);

    if (!m_ownerSelect)
        return;

    if (auto* select = HTMLSelectElement::findOwnerSelect(parentNode(), HTMLSelectElement::ExcludeOptGroup::Yes)) {
        ASSERT_UNUSED(select, select == m_ownerSelect.get());
        return;
    }

    if (RefPtr select = std::exchange(m_ownerSelect, nullptr).get()) {
        select->setRecalcListItems();
        invalidateShadowTree();
    }
}

void HTMLOptGroupElement::movingSteps(MovingType movingType, ContainerNode& oldParent)
{
    HTMLElement::movingSteps(movingType, oldParent);

    RefPtr oldSelect = m_ownerSelect;
    GCKeepAlivePtr newSelect = HTMLSelectElement::findOwnerSelect(parentNode(), HTMLSelectElement::ExcludeOptGroup::Yes);
    if (oldSelect == newSelect) {
        if (newSelect)
            newSelect->setRecalcListItems();
        return;
    }

    m_ownerSelect = newSelect.get();

    if (oldSelect)
        oldSelect->setRecalcListItems();
    if (newSelect)
        newSelect->setRecalcListItems();

    invalidateShadowTree();
}

bool HTMLOptGroupElement::isDisabledFormControl() const
{
    return m_isDisabled;
}

bool HTMLOptGroupElement::isActuallyDisabled() const
{
    if (HTMLElement::isActuallyDisabled())
        return true;
    auto* select = ownerSelectElement();
    return select && select->isDisabledFormControl();
}

bool HTMLOptGroupElement::isFocusable() const
{
    GCKeepAlivePtr select = ownerSelectElement();
    if (select && select->isDropdownBox() && !select->usesBaseAppearancePicker())
        return false;
    return HTMLElement::isFocusable();
}

const AtomString& HTMLOptGroupElement::formControlType() const
{
    static MainThreadNeverDestroyed<const AtomString> optgroup("optgroup"_s);
    return optgroup;
}

void HTMLOptGroupElement::childrenChanged(const ChildChange& change)
{
    if (change.affectsElements != ChildChange::AffectsElements::No) {
        if (RefPtr legend = legendElement(); m_legendElement != legend) {
            m_legendElement = legend;
            legendElementChanged();
        }
    }
    HTMLElement::childrenChanged(change);
}

void HTMLOptGroupElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    if (name == disabledAttr) {
        parseDisabledAttribute(newValue);
        return;
    }

    recalcSelectOptions();

    if (name == labelAttr)
        invalidateShadowTree();
}

void HTMLOptGroupElement::legendElementChanged()
{
    recalcSelectOptions();
    invalidateShadowTree();
}

void HTMLOptGroupElement::parseDisabledAttribute(const AtomString& value)
{
    bool newDisabled = !value.isNull();
    if (m_isDisabled == newDisabled)
        return;

    auto* select = ownerSelectElement();
    RefPtr oldSelectedOption = select ? select->selectedOptionForSelectedContent() : nullptr;
    {
        Style::PseudoClassChangeInvalidation disabledInvalidation(*this, { { CSSSelector::PseudoClass::Disabled, newDisabled }, { CSSSelector::PseudoClass::Enabled, !newDisabled } });

        Vector<Style::PseudoClassChangeInvalidation> optionInvalidation;
        for (auto& descendant : descendantsOfType<HTMLOptionElement>(*this))
            optionInvalidation.append({ descendant, { { CSSSelector::PseudoClass::Disabled, newDisabled }, { CSSSelector::PseudoClass::Enabled, !newDisabled } } });

        m_isDisabled = newDisabled;
    }

    recalcSelectOptions();
    if (select)
        select->resetSelectedness(oldSelectedOption.get());
}

void HTMLOptGroupElement::recalcSelectOptions()
{
    if (auto* selectElement = ownerSelectElement()) {
        selectElement->setRecalcListItems();
        selectElement->updateValidity();
    }
}

HTMLLegendElement* HTMLOptGroupElement::legendElement() const
{
    if (!document().settings().htmlEnhancedSelectEnabled())
        return nullptr;
    return dynamicDowncast<HTMLLegendElement>(firstElementChild());
}

String HTMLOptGroupElement::groupLabelText() const
{
    if (auto* legend = legendElement())
        return htmlAwareTextContent(*legend, IncludeAltText::Yes);

    return keepAlive(document())->displayStringModifiedByEncoding(attributeWithoutSynchronization(labelAttr)).simplifyWhiteSpace(deprecatedIsSpaceOrNewline);
}

HTMLOptGroupElement* HTMLOptGroupElement::optGroupForLabel(const Element& element)
{
    if (auto* optGroup = dynamicDowncast<HTMLOptGroupElement>(element.shadowHost()); optGroup && optGroup->m_labelContainer == &element)
        return optGroup;
    if (auto* optGroup = dynamicDowncast<HTMLOptGroupElement>(element.parentElement()); optGroup && optGroup->legendElement() == &element)
        return optGroup;
    return nullptr;
}

HTMLSelectElement* HTMLOptGroupElement::ownerSelectElement() const
{
    return m_ownerSelect.get();
}

bool HTMLOptGroupElement::accessKeyAction(bool)
{
    auto* select = ownerSelectElement();
    // send to the parent to bring focus to the list box
    if (select && !select->focused())
        return select->accessKeyAction(false);
    return false;
}

} // namespace WebCore
