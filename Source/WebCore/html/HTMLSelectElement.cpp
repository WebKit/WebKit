/*
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *           (C) 2006 Alexey Proskuryakov (ap@nypop.com)
 * Copyright (C) 2010-2022 Google Inc. All rights reserved.
 * Copyright (C) 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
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
#include "HTMLSelectElement.h"

#include "AXObjectCache.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ColorBlending.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "CSSFontSelector.h"
#include "DOMFormData.h"
#include "DocumentInlines.h"
#include "DocumentPage.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "ElementChildIteratorInlines.h"
#include "ElementTraversal.h"
#include "EventHandler.h"
#include "EventLoop.h"
#include "EventNames.h"
#include "FallbackPopupMenu.h"
#include "FrameDestructionObserverInlines.h"
#include "FormController.h"
#include "GenericCachedHTMLCollection.h"
#include "HTMLButtonElement.h"
#include "HTMLDataListElement.h"
#include "HTMLDivElement.h"
#include "HTMLFormElement.h"
#include "HTMLHRElement.h"
#include "HTMLNames.h"
#include "HTMLOptGroupElement.h"
#include "HTMLOptionsCollectionInlines.h"
#include "HTMLParserIdioms.h"
#include "HTMLSelectedContentElement.h"
#include "HTMLSlotElement.h"
#include "KeyboardEvent.h"
#include "LocalDOMWindow.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "MouseEvent.h"
#include "NodeName.h"
#include "NodeRareData.h"
#include "NodeTraversal.h"
#include "PlatformRenderTheme.h"
#include "PseudoClassChangeInvalidation.h"
#include "RenderElementInlines.h"
#include "RenderListBox.h"
#include "RenderMenuList.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "ScriptDisallowedScope.h"
#include "ScriptElement.h"
#include "ScrollIntoViewOptions.h"
#include "SelectFallbackButtonElement.h"
#include "SelectPopoverElement.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SlotAssignment.h"
#include "StyleAppearance.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDisplay.h"
#include "Text.h"
#include "UnicodeBidi.h"
#include "UserAgentParts.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

#if !PLATFORM(IOS_FAMILY)
#include <WebCore/PopupMenu.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(HTMLSelectElement);

using namespace WTF::Unicode;

using namespace HTMLNames;

static const AtomString& buttonSlotName()
{
    static MainThreadNeverDestroyed<const AtomString> buttonSlot("buttonSlot"_s);
    return buttonSlot;
}

static const AtomString& listBoxSlotName()
{
    static MainThreadNeverDestroyed<const AtomString> listBoxSlot("listBoxSlot"_s);
    return listBoxSlot;
}

// Only attributes decide this, so that slotting does not depend on style. Where the select is not
// rendered as the box type this implies, it is rendered natively, which does not use the slots.
NODELETE static bool usesListBoxSlot(const HTMLSelectElement& select)
{
    return select.document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled() && !select.supportsPickerPseudoElement();
}

NODELETE static bool isFirstElementChildButton(const Node& child)
{
    return is<HTMLButtonElement>(child) && !child.previousElementSibling();
}

class SelectSlotAssignment final : public NamedSlotAssignment {
private:
    void hostChildElementDidChange(const Element&, ShadowRoot&) final;
    // The assignment doesn't depend on the slot attribute.
    void hostChildElementDidChangeSlotAttribute(Element&, const AtomString&, const AtomString&, ShadowRoot&) final { }
    void didChangeSlotNamesOfShadowHostChildren(ShadowRoot&) final;
    NODELETE const AtomString& slotNameForHostChild(const Node&) const final;
};

NODELETE SUPPRESS_NODELETE static const AtomString& optionSlotName(const Node* host)
{
    auto* select = dynamicDowncast<HTMLSelectElement>(host);
    return select && usesListBoxSlot(*select) ? listBoxSlotName() : NamedSlotAssignment::defaultSlotName();
}

void SelectSlotAssignment::hostChildElementDidChange(const Element& childElement, ShadowRoot& shadowRoot)
{
    Ref host = *shadowRoot.host();
    bool isInserted = childElement.parentNode() == host.ptr();

    auto previousButton = firstAssignedNodeBeforeChange(buttonSlotName());

    // Don't check whether this is the first button element
    // since we don't know the answer when this function is called inside Element::removedFrom.
    didChangeSlot(is<HTMLButtonElement>(childElement) ? buttonSlotName() : optionSlotName(host.ptr()), shadowRoot, RenderTreeUpdate::ByCaller);

    if (isInserted)
        didInsertSlottable(slotNameForHostChild(childElement), shadowRoot);
    else {
        didRemoveSlottable(buttonSlotName(), shadowRoot);
        didRemoveSlottable(optionSlotName(host.ptr()), shadowRoot);
    }

    // A first element child button is assigned to the button slot. Rebuild the buttons the change moved between the slots.
    // The changed element itself is rebuilt by the insertion or removal.
    auto reassign = [&](RefPtr<Element> button, const AtomString& oldSlotName) {
        if (button && button != &childElement && button->parentNode() == host.ptr())
            didReassignSlottable(*button, oldSlotName, shadowRoot);
    };
    RefPtr firstElementChild = host->firstElementChild();
    RefPtr button = firstElementChild && is<HTMLButtonElement>(*firstElementChild) ? firstElementChild : nullptr;
    if (previousButton) {
        if (previousButton->get() != button.get()) {
            reassign(dynamicDowncast<Element>(previousButton->get()), buttonSlotName());
            reassign(button, optionSlotName(host.ptr()));
        }
    } else {
        // The previous button is not known so rebuild both candidates.
        reassign(button, optionSlotName(host.ptr()));
        if (firstElementChild == &childElement) {
            if (RefPtr next = firstElementChild->nextElementSibling(); next && is<HTMLButtonElement>(*next))
                reassign(WTF::move(next), buttonSlotName());
        }
    }
}

void SelectSlotAssignment::didChangeSlotNamesOfShadowHostChildren(ShadowRoot& shadowRoot)
{
    didChangeSlot(NamedSlotAssignment::defaultSlotName(), shadowRoot);
    didChangeSlot(listBoxSlotName(), shadowRoot);
}

SUPPRESS_NODELETE const AtomString& SelectSlotAssignment::slotNameForHostChild(const Node& child) const
{
    return isFirstElementChildButton(child) ? buttonSlotName() : optionSlotName(child.parentNode());
}

// https://html.spec.whatwg.org/#dom-htmloptionscollection-length
static constexpr unsigned maxSelectItems = 100000;

HTMLSelectElement::HTMLSelectElement(const QualifiedName& tagName, Document& document)
    : HTMLFormControlElement(tagName, document, TypeFlag::HasCustomStyleResolveCallbacks)
    , m_typeAhead(this)
    , m_size(0)
    , m_lastOnChangeIndex(-1)
    , m_activeSelectionAnchorIndex(-1)
    , m_activeSelectionEndIndex(-1)
    , m_isProcessingUserDrivenChange(false)
    , m_multiple(false)
    , m_activeSelectionState(false)
    , m_allowsNonContiguousSelection(false)
    , m_shouldRecalcListItems(false)
{
    ASSERT(hasTagName(selectTag));
    setIsInSelectOrDataListSubtree();
}

Ref<HTMLSelectElement> HTMLSelectElement::create(const QualifiedName& tagName, Document& document)
{
    ASSERT(tagName.matches(selectTag));
    Ref select = adoptRef(*new HTMLSelectElement(tagName, document));
    select->addShadowRoot(ShadowRoot::create(document, makeUnique<SelectSlotAssignment>()));
    return select;
}

Ref<HTMLSelectElement> HTMLSelectElement::create(Document& document)
{
    return HTMLSelectElement::create(selectTag, document);
}

HTMLSelectElement::~HTMLSelectElement() = default;

void HTMLSelectElement::didDetachRenderers()
{
#if !PLATFORM(IOS_FAMILY)
    if (RefPtr popup = m_popup)
        popup->hide();
    m_popup = nullptr;
    setPopupIsVisible(false);
#endif
}

void HTMLSelectElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    Ref document = this->document();

    ScriptDisallowedScope::EventAllowedScope rootScope { root };

    Ref buttonSlot = HTMLSlotElement::create(slotTag, document);
    ScriptDisallowedScope::EventAllowedScope buttonSlotScope { buttonSlot };
    buttonSlot->setAttributeWithoutSynchronization(inertAttr, emptyAtom());
    buttonSlot->setAttributeWithoutSynchronization(nameAttr, buttonSlotName());
    buttonSlot->setUserAgentPart(UserAgentParts::internalSelectButtonSlot());
    root.appendChild(buttonSlot);
    m_buttonSlot = WTF::move(buttonSlot);

    Ref fallbackButton = SelectFallbackButtonElement::create(document);
    ScriptDisallowedScope::EventAllowedScope fallbackButtonScope { fallbackButton };
    fallbackButton->setAttributeWithoutSynchronization(inertAttr, emptyAtom());
    root.appendChild(fallbackButton);
    m_fallbackButton = WTF::move(fallbackButton);

    if (!document->settings().htmlEnhancedSelectEnabled()) {
        root.appendChild(HTMLSlotElement::create(slotTag, document));
        return;
    }

    Ref popover = SelectPopoverElement::create(document);
    ScriptDisallowedScope::EventAllowedScope popoverScope { popover };
    popover->setAttributeWithoutSynchronization(popoverAttr, autoAtom());
    popover->setUserAgentPart(pickerSelectAtom());

    popover->appendChild(HTMLSlotElement::create(slotTag, document));

    root.appendChild(popover);
    m_popover = WTF::move(popover);

    if (!document->settings().htmlEnhancedSelectMultipleAndListBoxEnabled())
        return;

    Ref listBoxSlot = HTMLSlotElement::create(slotTag, document);
    ScriptDisallowedScope::EventAllowedScope listBoxSlotScope { listBoxSlot };
    listBoxSlot->setAttributeWithoutSynchronization(nameAttr, listBoxSlotName());
    // Options in the picker inherit read-only from its user agent part. Match that here.
    listBoxSlot->setInlineStyleProperty(CSSPropertyID::WebkitUserModify, CSSValueID::ReadOnly);
    root.appendChild(listBoxSlot);
    m_listBoxSlot = WTF::move(listBoxSlot);
}

HTMLSelectElement* HTMLSelectElement::findOwnerSelect(ContainerNode* startNode, ExcludeOptGroup excludeOptGroup)
{
    if (!startNode)
        return nullptr;
    if (auto* select = dynamicDowncast<HTMLSelectElement>(*startNode))
        return select;
    if (is<HTMLOptGroupElement>(*startNode)) {
        if (excludeOptGroup == ExcludeOptGroup::Yes)
            return nullptr;
        return findOwnerSelect(startNode->parentNode(), ExcludeOptGroup::Yes);
    }
    if (isAnyOf<HTMLDataListElement, HTMLHRElement, HTMLOptionElement, HTMLSelectedContentElement>(*startNode))
        return nullptr;
    return findOwnerSelect(startNode->parentNode(), excludeOptGroup);
}

NODELETE static bool hasBaseAppearance(const Style::ComputedStyle* style)
{
    return style && style->usedAppearance() == StyleAppearance::Base;
}

void HTMLSelectElement::didAttachRenderers()
{
    // Switching base appearance rebuilds the renderers, and didRecalcStyle() would still see the old style.
    closePickerIfNoLongerBaseAppearance();
}

void HTMLSelectElement::closePickerIfNoLongerBaseAppearance()
{
    if (pickerPopoverIsShowing() && supportsBaseAppearancePicker() && !usesBaseAppearancePicker())
        queuePickerClose(PickerCloseReason::Appearance);
}

void HTMLSelectElement::didRecalcStyle(OptionSet<Style::Change> styleChange)
{
    updatePopupIfVisible();

    // When the select's style changes, invalidate the fallback button's style since it depends on
    // the host's usedAppearance() to compute the padding and whether it is rendered at all.
    if (styleChange.contains(Style::Change::NonInherited)) {
        if (RefPtr fallbackButton = m_fallbackButton)
            fallbackButton->invalidateStyle();
    }
}

const AtomString& HTMLSelectElement::formControlType() const
{
    static MainThreadNeverDestroyed<const AtomString> selectMultiple("select-multiple"_s);
    static MainThreadNeverDestroyed<const AtomString> selectOne("select-one"_s);
    return m_multiple ? selectMultiple : selectOne;
}

void HTMLSelectElement::optionSelectedByUser(int optionIndex, bool fireOnChangeNow, bool allowMultipleSelection)
{
    // User interaction such as mousedown events can cause list box select elements to send change events.
    // This produces that same behavior for changes triggered by other code running on behalf of the user.
    if (!isSingleSelectDropdownBox()) {
        updateSelectedState(optionToListIndex(optionIndex), allowMultipleSelection, false);
        updateValidity();
        if (fireOnChangeNow)
            listBoxOnChange();
        return;
    }

    // Bail out if this index is already the selected one, to avoid running unnecessary JavaScript that can mess up
    // autofill when there is no actual change (see https://bugs.webkit.org/show_bug.cgi?id=35256 and <rdar://7467917>).
    // The selectOption function does not behave this way, possibly because other callers need a change event even
    // in cases where the selected option is not change.
    if (optionIndex == selectedIndex()) {
        if (RefPtr option = selectedOption())
            option->setDirty(true);
        return;
    }

    OptionSet flags = { SelectOptionFlag::DeselectOtherOptions, SelectOptionFlag::UserDriven, SelectOptionFlag::MakeOptionDirty };
    if (fireOnChangeNow)
        flags.add(SelectOptionFlag::DispatchChangeEvent);
    selectOption(optionIndex, flags);
}

// https://html.spec.whatwg.org/multipage/form-elements.html#concept-select-pick
void HTMLSelectElement::pickOrToggleOption(HTMLOptionElement& option)
{
    // Callers run script before getting here, which may have moved the option elsewhere.
    if (option.ownerSelectElement() != this)
        return;

    if (isDisabledFormControl() || option.isDisabledFormControl())
        return;

    // That script may also have taken the renderer away, which updateListBoxSelection() needs.
    if (!renderer() && !isSingleSelectDropdownBox())
        return;

    // Toggling rather than picking is not yet in the specification.
    optionSelectedByUser(option.index(), true, m_multiple);

    if (!m_multiple && usesBaseAppearancePicker())
        hidePickerPopoverElement();
}

bool HTMLSelectElement::hasPlaceholderLabelOption() const
{
    // The select element has no placeholder label option if it has an attribute "multiple" specified or a preferred size of non-1.
    // 
    // The condition "size() > 1" is not compliant with the HTML5 spec as of Dec 3, 2010. "size() != 1" is correct.
    // Using "size() > 1" here because size() may be 0 in WebKit.
    // See the discussion at https://bugs.webkit.org/show_bug.cgi?id=43887
    //
    // "0 size()" happens when an attribute "size" is absent or an invalid size attribute is specified.
    // In this case, the preferred size should be assumed as the default.
    // The default preferred size is 1 for non-multiple select elements, and 4 for multiple select elements.
    //
    // Finally, if size() == 0 and non-multiple, the preferred size can be assumed as 1.
    if (multiple() || size() > 1)
        return false;

    for (auto& element : listItems()) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        if (!option)
            continue;
        for (auto* ancestor = option->parentElement(); ancestor && ancestor != this; ancestor = ancestor->parentElement()) {
            if (is<HTMLOptGroupElement>(*ancestor))
                return false;
        }
        return option->value().isEmpty();
    }
    return false;
}

String HTMLSelectElement::validationMessage() const
{
    if (!willValidate())
        return String();

    if (customError())
        return customValidationMessage();

    return valueMissing() ? validationMessageValueMissingForSelectText() : String();
}

bool HTMLSelectElement::valueMissing() const
{
    if (!isRequired())
        return false;

    int firstSelectionIndex = selectedIndex();

    // If a non-placeholer label option is selected (firstSelectionIndex > 0), it's not value-missing.
    return firstSelectionIndex < 0 || (!firstSelectionIndex && hasPlaceholderLabelOption());
}

RefPtr<HTMLSelectElement> HTMLSelectElement::listBoxSelectForContent(const Element& element)
{
    RefPtr<const Element> content = &element;
    if (!content->isInSelectOrDataListSubtree()) {
        RefPtr shadowRoot = content->containingShadowRoot();
        content = shadowRoot ? shadowRoot->host() : nullptr;
        if (!content || !content->isInSelectOrDataListSubtree())
            return nullptr;
    }
    for (RefPtr ancestor = content; ancestor; ancestor = ancestor->parentElement()) {
        if (RefPtr select = dynamicDowncast<HTMLSelectElement>(*ancestor)) {
            if (select->usesMenuList())
                return nullptr;
            return const_cast<HTMLSelectElement*>(select.get());
        }
        // The descendants of a <datalist> are never resolved since it is display:none.
        if (is<HTMLDataListElement>(*ancestor))
            return nullptr;
    }
    return nullptr;
}

void HTMLSelectElement::invalidateListBoxRendererState()
{
    // RenderTreeUpdater transfers the list items and the select state to a list box.
    if (!usesMenuList())
        invalidateRendererState();
}

bool HTMLSelectElement::isListBoxContentRequiringDescendantStyles(const Element& element)
{
    // A list box paints the options in a display:none group or other element. The shadow trees and the <select>
    // itself are not included.
    return element.isInSelectOrDataListSubtree() && !is<HTMLSelectElement>(element) && listBoxSelectForContent(element);
}

bool HTMLSelectElement::usesMenuList() const
{
#if PLATFORM(IOS_FAMILY)
    return true;
#elif PLATFORM(MAC)
    if (m_multiple)
        return m_size == 1 && document().settings().htmlEnhancedSelectMultipleDropdownBoxEnabled();
    return m_size <= 1;
#else
    return !m_multiple && m_size <= 1;
#endif
}

bool HTMLSelectElement::isSingleSelectDropdownBox() const
{
    return !m_multiple && isDropdownBox();
}

// https://html.spec.whatwg.org/multipage/form-elements.html#concept-select-size
unsigned HTMLSelectElement::preferredSize(unsigned size, bool multiple)
{
    if (size >= 1)
        return size;
    return multiple ? 4 : 1;
}

unsigned HTMLSelectElement::preferredSize() const
{
    return preferredSize(m_size, m_multiple);
}

auto HTMLSelectElement::boxType(const Style::ComputedStyle* style) const -> BoxType
{
    if (document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled() && hasBaseAppearance(style ? style : existingComputedStyle()))
        return preferredSize() == 1 ? BoxType::DropdownBox : BoxType::ListBox;
    return usesMenuList() ? BoxType::DropdownBox : BoxType::ListBox;
}

bool HTMLSelectElement::isDropdownBox(const Style::ComputedStyle* style) const
{
    return boxType(style) == BoxType::DropdownBox;
}

bool HTMLSelectElement::isBaseListBox(const Style::ComputedStyle* style) const
{
    return document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled()
        && hasBaseAppearance(style ? style : existingComputedStyle())
        && preferredSize() > 1;
}

bool HTMLSelectElement::supportsPickerPseudoElement() const
{
    return preferredSize() == 1;
}

bool HTMLSelectElement::supportsBaseAppearancePicker(unsigned size, bool multiple) const
{
    return preferredSize(size, multiple) == 1 && (!multiple || document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled());
}

bool HTMLSelectElement::usesBaseAppearancePicker() const
{
    if (!supportsBaseAppearancePicker())
        return false;

    RefPtr popover = m_popover;
    if (!popover)
        return false;

    ASSERT(document().settings().htmlEnhancedSelectEnabled());

    if (CheckedPtr style = existingComputedStyle(); !style || style->usedAppearance() != StyleAppearance::Base)
        return false;

    CheckedPtr pickerStyle = popover->computedStyle();
    return pickerStyle && pickerStyle->usedAppearance() == StyleAppearance::Base;
}

// https://html.spec.whatwg.org/#select's-options-are-being-rendered-with-base-appearance
bool HTMLSelectElement::optionsAreRenderedWithBaseAppearance() const
{
    return usesBaseAppearancePicker() || isBaseListBox();
}

Element* HTMLSelectElement::optionContainer() const
{
    if (isBaseListBox()) {
        return const_cast<HTMLSelectElement*>(this);
    }
    return m_popover.get();
}

SelectPopoverElement* HTMLSelectElement::pickerPopoverElement() const
{
    return m_popover;
}

static constexpr double pickerOpeningPressMovementThreshold = 5;

bool HTMLSelectElement::consumePickerOpeningPress(const MouseEvent& event)
{
    auto location = m_pickerOpeningMouseLocation;
    m_pickerOpeningMouseLocation = { };
    if (!location)
        return false;
    auto dx = event.absoluteLocation().x() - location->x();
    auto dy = event.absoluteLocation().y() - location->y();
    return dx * dx + dy * dy <= pickerOpeningPressMovementThreshold * pickerOpeningPressMovementThreshold;
}

Element* HTMLSelectElement::buttonElement() const
{
    auto* first = firstElementChild();
    return is<HTMLButtonElement>(first) ? first : nullptr;
}

String HTMLSelectElement::buttonLabelText(StringView selectedContentText) const
{
    RefPtr button = buttonElement();
    if (!button)
        return { };

    StringBuilder text;
    for (RefPtr node = button->firstChild(); node;) {
        if (!selectedContentText.isNull() && is<HTMLSelectedContentElement>(*node)) {
            text.append(selectedContentText);
            node = NodeTraversal::nextSkippingChildren(*node, button.get());
            continue;
        }
        if (isScriptElement(*node)) {
            node = NodeTraversal::nextSkippingChildren(*node, button.get());
            continue;
        }
        if (RefPtr textNode = dynamicDowncast<Text>(*node))
            text.append(textNode->data());
        node = NodeTraversal::next(*node, button.get());
    }
    return text.toString().trim(isASCIIWhitespace).simplifyWhiteSpace(isASCIIWhitespace);
}

static size_t selectedOptionCount(const HTMLSelectElement& selectElement)
{
    size_t count = 0;
    for (auto& item : selectElement.listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(item.get()); option && option->selected())
            ++count;
    }
    return count;
}

String HTMLSelectElement::buttonText(ForAccessibility forAccessibility, HTMLOptionElement* selectedOption, int optionIndex) const
{
    if (!buttonElement())
        return selectedOptionsText(forAccessibility, selectedOption, optionIndex);

    // Its selectedcontent elements hold a clone of every option, so the text without a button stands in for them.
    if (shouldCloneOptionsToSelectedContent() && updatesSelectedContent())
        return buttonLabelText(selectedOptionsText(forAccessibility, selectedOption, optionIndex));

    return buttonLabelText({ });
}

String HTMLSelectElement::selectedOptionsText(ForAccessibility forAccessibility, HTMLOptionElement* selectedOption, int optionIndex) const
{
    if (m_multiple) {
        size_t count = selectedOptionCount(*this);
        if (count != 1)
            return htmlSelectMultipleItems(count);
    }

    if (optionIndex < 0)
        optionIndex = selectedIndex();

    RefPtr option = selectedOption;
    if (!option) {
        auto& listItems = this->listItems();
        int i = optionToListIndex(optionIndex);
        if (i >= 0 && static_cast<unsigned>(i) < listItems.size())
            option = dynamicDowncast<HTMLOptionElement>(*listItems[i]);
    }

    if (!option)
        return emptyString();

    if (forAccessibility == ForAccessibility::Yes) {
        // FIXME: Perhaps reconcile with the text the button shows, which ignores aria-label and uses displayLabel().
        auto ariaLabel = option->attributeTrimmedWithDefaultARIA(aria_labelAttr);
        return ariaLabel.isEmpty() ? option->label() : ariaLabel;
    }

    return option->textIndentedToRespectGroupLabel().trim(deprecatedIsSpaceOrNewline);
}

void HTMLSelectElement::buttonElementChildrenChanged()
{
    setOptionsChangedOnRenderer();
    invalidateStyle();
    invalidateButtonText();
    if (CheckedPtr cache = protect(document())->existingAXObjectCache())
        cache->onSelectButtonContentChanged(*this);
}

void HTMLSelectElement::hidePickerPopoverElement()
{
    // On iOS a lost close from the UI process can leave the native popup state set.
    setPopupIsVisible(false);
    if (RefPtr popover = m_popover)
        popover->hidePopover();
}

void HTMLSelectElement::updateOptionSlotIfNeeded(bool usedListBoxSlot)
{
    if (usedListBoxSlot == usesListBoxSlot(*this))
        return;
    if (RefPtr root = userAgentShadowRoot())
        root->didChangeSlotNamesOfShadowHostChildren();
}

void HTMLSelectElement::setSizeAndMultiple(unsigned size, bool multiple)
{
    bool pickerIsShowing = pickerPopoverIsShowing();
    bool supportsPicker = supportsBaseAppearancePicker();
    bool willSupportPicker = supportsBaseAppearancePicker(size, multiple);
    bool usedListBoxSlot = usesListBoxSlot(*this);
    {
        // An open picker only makes this match :open while the picker is supported.
        std::optional<Style::PseudoClassChangeInvalidation> styleInvalidation;
        if (pickerIsShowing && willSupportPicker != supportsPicker)
            styleInvalidation.emplace(*this, CSSSelector::PseudoClass::Open, willSupportPicker);
        m_size = size;
        m_multiple = multiple;
    }
    // A menu list shows the number of selected options of a multiple select.
    invalidateRendererState();
    updateValidity();
    if (pickerIsShowing && supportsPicker && !willSupportPicker)
        queuePickerClose(PickerCloseReason::PickerSupport);
    updateOptionSlotIfNeeded(usedListBoxSlot);
}

void HTMLSelectElement::queuePickerClose(PickerCloseReason reason)
{
    protect(document())->queueTask(TaskSource::DOMManipulation, [weakThis = WeakPtr { *this }, reason] {
        RefPtr select = weakThis.get();
        if (!select)
            return;
        // The picker might have closed, or become usable again, since this was queued.
        protect(select->document())->updateStyleIfNeeded();
        if (!select->pickerPopoverIsShowing() || select->usesBaseAppearancePicker())
            return;
        auto message = reason == PickerCloseReason::Appearance
            ? "The select element's appearance property changed while its picker was open. The picker has been closed."_s
            : "The select element stopped being a dropdown box while its picker was open. The picker has been closed."_s;
        protect(select->document())->addConsoleMessage(MessageSource::Rendering, MessageLevel::Warning, message);
        select->hidePickerPopoverElement();
    });
}

static inline auto navigationKeyIdentifiersForWritingMode(WritingMode writingMode) -> HTMLSelectElement::NavigationKeyIdentifiers
{
    bool isHorizontal = writingMode.isHorizontal();

    auto next = isHorizontal ? "Down"_s : "Right"_s;
    auto previous = isHorizontal ? "Up"_s : "Left"_s;
    if (writingMode.isBlockFlipped())
        std::swap(next, previous);

    return { next, previous, writingMode };
}

auto HTMLSelectElement::navigationKeyIdentifiers() const -> NavigationKeyIdentifiers
{
    CheckedPtr renderer = this->renderer();
    return navigationKeyIdentifiersForWritingMode(renderer ? renderer->writingMode() : WritingMode { });
}

auto HTMLSelectElement::optionNavigationKeyIdentifiers() const -> NavigationKeyIdentifiers
{
    RefPtr container = optionContainer();
    CheckedPtr renderer = container ? container->renderer() : nullptr;
    auto writingMode = renderer ? renderer->writingMode() : WritingMode { };
    return navigationKeyIdentifiersForWritingMode(writingMode);
}

int HTMLSelectElement::computeNavigationIndex(const String& keyIdentifier, int currentListIndex, NavigationKeyIdentifiers navigationKeys) const
{
    if (navigationKeys.isNext(keyIdentifier))
        return nextSelectableListIndex(currentListIndex);
    if (navigationKeys.isPrevious(keyIdentifier))
        return previousSelectableListIndex(currentListIndex);

    if (keyIdentifier == "Home"_s)
        return firstSelectableListIndex();
    if (keyIdentifier == "End"_s)
        return lastSelectableListIndex();
    if (keyIdentifier == "PageDown"_s || keyIdentifier == "PageUp"_s) {
        auto direction = keyIdentifier == "PageDown"_s ? SkipDirection::Forwards : SkipDirection::Backwards;
        if (usesBaseAppearancePicker())
            return nextSelectableListIndexForPickerPageMove(currentListIndex, direction, navigationKeys.writingMode);
        // A base list box shows its preferred size in rows, less one to keep some context.
        int skip = isBaseListBox() ? static_cast<int>(preferredSize()) - 1 : 3;
        return nextValidIndex(currentListIndex, direction, skip);
    }

    return -1;
}

int HTMLSelectElement::activeSelectionStartListIndex() const
{
    if (m_activeSelectionAnchorIndex >= 0)
        return m_activeSelectionAnchorIndex;
    return optionToListIndex(selectedIndex());
}

int HTMLSelectElement::activeSelectionEndListIndex() const
{
    if (m_activeSelectionEndIndex >= 0)
        return m_activeSelectionEndIndex;
    return lastSelectedListIndex();
}

ExceptionOr<void> HTMLSelectElement::add(const OptionOrOptGroupElement& element, const std::optional<HTMLElementOrInt>& before)
{
    RefPtr<HTMLElement> beforeElement;
    Ref<ContainerNode> parent = *this;
    if (before) {
        beforeElement = WTF::switchOn(before.value(),
            [](const Ref<HTMLElement>& element) -> RefPtr<HTMLElement> { return element.ptr(); },
            [this](int index) -> RefPtr<HTMLElement> { return item(index); }
        );
        if (std::holds_alternative<int>(before.value()) && beforeElement && beforeElement->parentNode())
            parent = *beforeElement->parentNode();
    }
    Ref toInsert = WTF::switchOn(element,
        [](const auto& htmlElement) -> HTMLElement& { return htmlElement; }
    );

    return parent->insertBefore(toInsert, WTF::move(beforeElement));
}

void HTMLSelectElement::remove(int optionIndex)
{
    int listIndex = optionToListIndex(optionIndex);
    if (listIndex < 0)
        return;

    Ref { *listItems()[listIndex] }->remove();
}

String HTMLSelectElement::value() const
{
    if (protect(document())->requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::FormControls))
        return emptyString();
    for (auto& item : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(item.get())) {
            if (option->selected())
                return option->value();
        }
    }
    return emptyString();
}

String HTMLSelectElement::collectOptionInnerText(EmitNewlineForEmptyItems emitNewlineForEmptyItems) const
{
    StringBuilder builder;
    for (auto& item : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(item.get())) {
            if (!builder.isEmpty())
                builder.append('\n');
            builder.append(option->text());
        }
    }
    // Even when options/optgroups have no text, their presence as block-level
    // elements should generate a required line break per the innerText spec.
    if (builder.isEmpty() && emitNewlineForEmptyItems == EmitNewlineForEmptyItems::Yes && !listItems().isEmpty())
        return "\n"_s;
    return builder.toString();
}

void HTMLSelectElement::setValue(const String& value)
{
    // Find the option with value() matching the given parameter and make it the current selection.
    unsigned optionIndex = 0;
    for (auto& item : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(item.get())) {
            if (option->value() == value) {
                selectOption(optionIndex, { SelectOptionFlag::DeselectOtherOptions, SelectOptionFlag::MakeOptionDirty });
                return;
            }
            ++optionIndex;
        }
    }

    setSelectedIndex(-1);
}

bool HTMLSelectElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == alignAttr) {
        // Don't map 'align' attribute. This matches what Firefox, Opera and IE do.
        // See http://bugs.webkit.org/show_bug.cgi?id=12072
        return false;
    }

    return HTMLFormControlElement::hasPresentationalHintsForAttribute(name);
}

void HTMLSelectElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::sizeAttr: {
        unsigned oldSize = m_size;
        unsigned size = limitToOnlyHTMLNonNegative(newValue);

        // Ensure that we've determined selectedness of the items at least once prior to changing the size.
        RefPtr<HTMLOptionElement> oldSelectedOption;
        if (oldSize != size) {
            updateListItemSelectedStates();
            oldSelectedOption = selectedOptionForSelectedContent();
        }

        setSizeAndMultiple(size, m_multiple);
        if (m_size != oldSize) {
            invalidateStyleAndRenderersForSubtree();
            resetSelectedness(oldSelectedOption.get());
            invalidateButtonText();
        }
        break;
    }
    case AttributeNames::multipleAttr:
        parseMultipleAttribute(newValue);
        break;
    default:
        HTMLFormControlElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
        break;
    }
}

void HTMLSelectElement::setDisabledInternal(bool disabled, bool disabledByAncestorFieldset)
{
    bool newDisabledState = disabled || disabledByAncestorFieldset;
    if (newDisabledState == isDisabled()) {
        ValidatedFormListedElement::setDisabledInternal(disabled, disabledByAncestorFieldset);
        return;
    }

    Vector<Style::PseudoClassChangeInvalidation> descendantInvalidations;
    for (Ref descendant : descendantsOfType<HTMLElement>(*this)) {
        if (!isAnyOf<HTMLOptionElement, HTMLOptGroupElement>(descendant.get()))
            continue;
        bool newDescendantDisabled = newDisabledState || descendant->isDisabledFormControl();
        descendantInvalidations.append({ descendant.get(), {
            { CSSSelector::PseudoClass::Disabled, newDescendantDisabled },
            { CSSSelector::PseudoClass::Enabled, !newDescendantDisabled },
        } });
    }

    ValidatedFormListedElement::setDisabledInternal(disabled, disabledByAncestorFieldset);
}

int HTMLSelectElement::defaultTabIndex() const
{
    return 0;
}

bool HTMLSelectElement::isKeyboardFocusable(const FocusEventData& focusEventData) const
{
    if (renderer())
        return isFocusable();
    return HTMLFormControlElement::isKeyboardFocusable(focusEventData);
}

bool HTMLSelectElement::isMouseFocusable() const
{
    if (renderer())
        return isFocusable();
    return HTMLFormControlElement::isMouseFocusable();
}

bool HTMLSelectElement::canHaveBaseAppearance() const
{
    if (m_multiple && usesMenuList())
        return document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled();
    return true;
}

bool HTMLSelectElement::supportsBaseAppearance(StyleAppearance appearance) const
{
    return (appearance == StyleAppearance::Base || appearance == StyleAppearance::BaseSelect) && canHaveBaseAppearance();
}

RenderPtr<RenderElement> HTMLSelectElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition& position)
{
    if (isBaseListBox(&style))
        return HTMLElement::createElementRenderer(WTF::move(style), position);
    if (boxType(&style) == BoxType::DropdownBox) {
        if (hasBaseAppearance(&style))
            return HTMLElement::createElementRenderer(WTF::move(style), position);
        return createRenderer<RenderMenuList>(*this, WTF::move(style));
    }
    return createRenderer<RenderListBox>(*this, WTF::move(style));
}

bool HTMLSelectElement::childShouldCreateRenderer(const Node& child) const
{
    if (!HTMLFormControlElement::childShouldCreateRenderer(child))
        return false;
    if (isBaseListBox())
        return &child != m_buttonSlot && &child != m_fallbackButton;
    if (boxType() == BoxType::ListBox)
        return isAnyOf<HTMLOptionElement, HTMLOptGroupElement>(child) || validationMessageShadowTreeContains(child);
    if (&child == m_listBoxSlot.get())
        return false;
    if (child.isInShadowTree() && child.containingShadowRoot() == userAgentShadowRoot())
        return true;
    if (isFirstElementChildButton(child))
        return true;
    if (child.isBeforePseudoElement() || child.isAfterPseudoElement())
        return true;
    // When the first-child author button has display:contents, its descendant nodes become
    // rendering children of the select. Allow those through based on the select's own
    // appearance rather than usesBaseAppearancePicker(), because during render tree updates
    // the popover may not have its updated style yet (it comes after the button slot in the
    // composed tree).
    if (hasBaseAppearance(existingComputedStyle())) {
        for (auto* ancestor = child.parentElement(); ancestor && ancestor != this; ancestor = ancestor->parentElement()) {
            if (isFirstElementChildButton(*ancestor))
                return true;
            if (!ancestor->hasDisplayContents())
                break;
        }
    }
    if (usesBaseAppearancePicker())
        return true;
    return validationMessageShadowTreeContains(child);
}

Ref<HTMLCollection> HTMLSelectElement::selectedOptions()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLSelectedOptionsCollection>(*this);
}

Ref<HTMLOptionsCollection> HTMLSelectElement::options()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLOptionsCollection>(*this);
}

void HTMLSelectElement::updateListItemSelectedStates(AllowStyleInvalidation allowStyleInvalidation)
{
    if (m_shouldRecalcListItems)
        recalcListItems(true, allowStyleInvalidation);
}

// FIXME: we should really make this disappear, but https://github.com/whatwg/html/issues/11825
// needs to be resolved. It might not be possible without a risky behavioral change.
void HTMLSelectElement::childrenChanged(const ChildChange& change)
{
    ASSERT(change.affectsElements != ChildChange::AffectsElements::Unknown);

    if (change.affectsElements == ChildChange::AffectsElements::No) {
        HTMLFormControlElement::childrenChanged(change);
        return;
    }

    setRecalcListItems();
    m_lastOnChangeSelection.clear();

    HTMLFormControlElement::childrenChanged(change);

    // Changes made while cloning skip descendantsChanged().
    if (change.source == ChildChange::Source::Clone)
        descendantsChanged();

    invalidateButtonText();

    if (!multiple() && change.isInsertion())
        scrollToSelection();
}

void HTMLSelectElement::descendantsChanged()
{
    updateValidity();
}

// Select the given option as the default if no option is explicitly selected.
// This maintains m_isSelected incrementally during option insertion so that
// HTMLOptionElement::finishParsingChildren() can use selectedWithoutUpdate()
// (O(1)) instead of selected() which triggers O(n) recalcListItems().
void HTMLSelectElement::selectDefaultOptionIfNeeded(HTMLOptionElement& candidate)
{
    // The HTML spec only requires a default selection for single-select elements
    // with size <= 1 (dropdowns). Listboxes (size > 1) and multiple-select
    // elements may have no selection.
    // https://html.spec.whatwg.org/C/#selectedness-setting-algorithm
    if (multiple() || m_size > 1)
        return;

    // Walk existing options to check if any is already selected, and whether
    // the candidate is the first non-disabled option. Once any option is
    // default-selected, subsequent calls find it and return immediately (O(1)).
    // Use traverseNextSkippingChildren() since <option> elements cannot nest.
    for (auto it = descendantsOfType<HTMLOptionElement>(*this).begin(); it; it.traverseNextSkippingChildren()) {
        if (it->selectedWithoutUpdate())
            return;
        if (&*it == &candidate) {
            candidate.setSelectedState(true);
            return;
        }
        // A non-disabled option before the candidate exists — the candidate
        // is not the first non-disabled option.
        if (!protect(*it)->isDisabledFormControl())
            return;
    }
}

// recalcListItems() deselects the other options, so that adding options one by one doesn't recalculate the list each time.
void HTMLSelectElement::selectedOptionAdded(HTMLOptionElement& option)
{
    if (m_multiple)
        return;
    m_addedSelectedOption = option;
    m_addedSelectedOptionWasRemoved = false;
}

// Adding the pending option deselected the other options, including those removed before recalcListItems() runs.
void HTMLSelectElement::selectedOptionRemoved(HTMLOptionElement& option)
{
    if (!m_addedSelectedOption)
        return;
    if (m_addedSelectedOption.get() != &option) {
        option.setSelectedState(false);
        return;
    }
    m_addedSelectedOption = nullptr;
    m_addedSelectedOptionWasRemoved = true;
}

auto HTMLSelectElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree) -> NeedsPostConnectionSteps
{
    auto result = HTMLFormControlElement::insertionSteps(insertionType, parentOfInsertedTree);

    if (insertionType.connectedToDocument) {
        if (m_buttonTextNeedsUpdate)
            protect(document())->addElementWithPendingUserAgentShadowTreeUpdate(*this);
        else
            invalidateButtonText();
    }

    return result;
}

void HTMLSelectElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    HTMLFormControlElement::removingSteps(removalType, oldParentOfRemovedTree);

    if (removalType.disconnectedFromDocument && m_buttonTextNeedsUpdate)
        protect(document())->removeElementWithPendingUserAgentShadowTreeUpdate(*this);
}

void HTMLSelectElement::finishParsingChildren()
{
    HTMLFormControlElement::finishParsingChildren();

    cloneOptionsIntoSelectedContent();
}

void HTMLSelectElement::optionElementChildrenChanged()
{
    setOptionsChangedOnRenderer();
    invalidateStyleForSubtree();
    invalidateButtonText();
}

void HTMLSelectElement::updateButtonText(HTMLOptionElement* selectedOption, int optionIndex)
{
    if (m_buttonTextNeedsUpdate) {
        m_buttonTextNeedsUpdate = false;
        protect(document())->removeElementWithPendingUserAgentShadowTreeUpdate(*this);
    }
    protect(*m_fallbackButton)->updateText(selectedOption, optionIndex);
}

void HTMLSelectElement::invalidateButtonText()
{
    if (m_buttonTextNeedsUpdate)
        return;
    m_buttonTextNeedsUpdate = true;
    if (isConnected())
        protect(document())->addElementWithPendingUserAgentShadowTreeUpdate(*this);
}

void HTMLSelectElement::updateUserAgentShadowTree()
{
    ASSERT(m_buttonTextNeedsUpdate);
    updateButtonText();
}

void HTMLSelectElement::setSize(unsigned size)
{
    setUnsignedIntegralAttribute(sizeAttr, limitToOnlyHTMLNonNegative(size));
}

HTMLOptionElement* HTMLSelectElement::namedItem(const AtomString& name)
{
    return options()->namedItem(name);
}

HTMLOptionElement* HTMLSelectElement::item(unsigned index)
{
    return options()->item(index);
}

bool HTMLSelectElement::isSupportedPropertyIndex(unsigned index)
{
    return options()->isSupportedPropertyIndex(index);
}

ExceptionOr<void> HTMLSelectElement::setItem(unsigned index, HTMLOptionElement* option)
{
    if (!option) {
        remove(index);
        return { };
    }

    // If we are adding options, we should check 'index > maxSelectItems' first to avoid integer overflow.
    if (index > length() && index >= maxSelectItems) {
        protect(document())->addConsoleMessage(MessageSource::Other, MessageLevel::Warning, makeString("Unable to expand the option list and set an option at index. The maximum list length is "_s, maxSelectItems, '.'));
        return { };
    }

    int diff = index - length();
    
    std::optional<HTMLElementOrInt> before;
    // Out of array bounds? First insert empty dummies.
    if (diff > 0) {
        auto result = setLength(index);
        if (result.hasException())
            return result;
        // Replace an existing entry?
    } else if (diff < 0) {
        if (RefPtr itemBefore = item(index + 1))
            before = itemBefore.releaseNonNull();
        remove(index);
    }

    // Finally add the new element.
    auto result = add(*option, before);
    if (result.hasException())
        return result;

    if (diff >= 0 && option->selected())
        optionSelectionStateChanged(*option, true);

    return { };
}

ExceptionOr<void> HTMLSelectElement::setLength(unsigned newLength)
{
    // If we are adding options, we should check 'index > maxSelectItems' first to avoid integer overflow.
    if (newLength > length() && newLength > maxSelectItems) {
        protect(document())->addConsoleMessage(MessageSource::Other, MessageLevel::Warning, makeString("Unable to expand the option list to length "_s, newLength, " items. The maximum number of items allowed is "_s, maxSelectItems, '.'));
        return { };
    }

    int diff = length() - newLength;

    if (diff < 0) { // Add dummy elements.
        do {
            auto result = add(HTMLOptionElement::create(protect(document())), std::nullopt);
            if (result.hasException())
                return result;
        } while (++diff);
    } else {
        auto& items = listItems();

        // Removing children fires mutation events, which might mutate the DOM further, so we first copy out a list
        // of elements that we intend to remove then attempt to remove them one at a time.
        Vector<Ref<HTMLOptionElement>> itemsToRemove;
        size_t optionIndex = 0;
        for (auto& item : items) {
            RefPtr option = dynamicDowncast<HTMLOptionElement>(*item);
            if (option && optionIndex++ >= newLength) {
                ASSERT(item->parentNode());
                itemsToRemove.append(option.releaseNonNull());
            }
        }

        // FIXME: Clients can detect what order we remove the options in; is it good to remove them in ascending order?
        // FIXME: This ignores exceptions. A previous version passed through the exception only for the last item removed.
        // What exception behavior do we want?
        for (auto& item : itemsToRemove)
            item->remove();
    }
    return { };
}

bool HTMLSelectElement::isRequiredFormControl() const
{
    return isRequired();
}

bool HTMLSelectElement::willRespondToMouseClickEventsWithEditability(Editability editability) const
{
#if PLATFORM(IOS_FAMILY)
    UNUSED_PARAM(editability);
    return !isDisabledFormControl();
#else
    return HTMLFormControlElement::willRespondToMouseClickEventsWithEditability(editability);
#endif
}

// Returns the 1st valid item |skip| items from |listIndex| in direction |direction| if there is one.
// Otherwise, it returns the valid item closest to that boundary which is past |listIndex| if there is one.
// Otherwise, it returns |listIndex|.
// Valid means that it is enabled and an option element.
int HTMLSelectElement::nextValidIndex(int listIndex, SkipDirection direction, int skip) const
{
    auto& listItems = this->listItems();
    int lastGoodIndex = listIndex;
    int size = listItems.size();
    int step = direction == SkipDirection::Forwards ? 1 : -1;
    bool skipHiddenOptions = optionsAreRenderedWithBaseAppearance();
    for (listIndex += step; listIndex >= 0 && listIndex < size; listIndex += step) {
        --skip;
        RefPtr listItem = listItems[listIndex].get();
        if (!listItem->isDisabledFormControl() && is<HTMLOptionElement>(*listItem)) {
            if (skipHiddenOptions && !listItem->isFocusable())
                continue;
            lastGoodIndex = listIndex;
            if (skip <= 0)
                break;
        }
    }
    return lastGoodIndex;
}

int HTMLSelectElement::nextSelectableListIndex(int startIndex) const
{
    return nextValidIndex(startIndex, SkipDirection::Forwards, 1);
}

int HTMLSelectElement::previousSelectableListIndex(int startIndex) const
{
    if (startIndex == -1)
        startIndex = listItems().size();
    return nextValidIndex(startIndex, SkipDirection::Backwards, 1);
}

int HTMLSelectElement::firstSelectableListIndex() const
{
    auto& items = listItems();
    int index = nextValidIndex(items.size(), SkipDirection::Backwards, INT_MAX);
    if (static_cast<size_t>(index) == items.size())
        return -1;
    return index;
}

int HTMLSelectElement::lastSelectableListIndex() const
{
    return nextValidIndex(-1, SkipDirection::Forwards, INT_MAX);
}

// Returns the index of the next valid item one page away from |startIndex| in direction |direction|.
int HTMLSelectElement::nextSelectableListIndexPageAway(int startIndex, SkipDirection direction) const
{
    auto& items = listItems();

    // Can't use m_size because renderer forces a minimum size.
    int pageSize = 0;
    if (CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(*renderer()))
        pageSize = renderListBox->size() - 1; // -1 so we still show context.

    // One page away, but not outside valid bounds.
    // If there is a valid option item one page away, the index is chosen.
    // If there is no exact one page away valid option, returns startIndex or the most far index.
    int edgeIndex = direction == SkipDirection::Forwards ? 0 : items.size() - 1;
    int skipAmount = pageSize + (direction == SkipDirection::Forwards ? startIndex : edgeIndex - startIndex);
    return nextValidIndex(edgeIndex, direction, skipAmount);
}

int HTMLSelectElement::nextSelectableListIndexForPickerPageMove(int startIndex, SkipDirection direction, WritingMode writingMode) const
{
    RefPtr popover = m_popover;
    if (!popover)
        return startIndex;

    bool isHorizontal = writingMode.isHorizontal();
    int pageSize = isHorizontal ? popover->clientHeight() : popover->clientWidth();
    if (pageSize <= 0)
        return startIndex;

    auto& items = listItems();
    int size = items.size();
    if (startIndex < 0 || startIndex >= size)
        return startIndex;

    int scrollPos = isHorizontal ? popover->scrollTop() : popover->scrollLeft();
    bool physicallyForward = (direction == SkipDirection::Forwards) != writingMode.isBlockFlipped();
    int boundary = physicallyForward ? scrollPos + 2 * pageSize : scrollPos - pageSize;

    int step = direction == SkipDirection::Forwards ? 1 : -1;
    int lastGoodIndex = startIndex;

    for (int i = startIndex + step; i >= 0 && i < size; i += step) {
        RefPtr listItem = items[i].get();
        if (!is<HTMLOptionElement>(*listItem) || listItem->isDisabledFormControl() || !listItem->isFocusable())
            continue;

        int itemStart = isHorizontal ? listItem->offsetTop() : listItem->offsetLeft();
        int itemEnd = itemStart + (isHorizontal ? listItem->offsetHeight() : listItem->offsetWidth());

        if (physicallyForward) {
            if (itemEnd > boundary)
                break;
        } else {
            if (itemStart < boundary)
                break;
        }
        lastGoodIndex = i;
    }

    return lastGoodIndex;
}

void HTMLSelectElement::selectAll()
{
    ASSERT(m_multiple);
    if (!renderer() || !m_multiple)
        return;

    // Save the selection so it can be compared to the new selectAll selection
    // when dispatching change events.
    saveLastSelection();

    m_activeSelectionState = true;
    setActiveSelectionAnchorIndex(nextSelectableListIndex(-1));
    setActiveSelectionEndIndex(previousSelectableListIndex(-1));
    if (m_activeSelectionAnchorIndex < 0)
        return;

    updateListBoxSelection(false);
    listBoxOnChange();
    updateValidity();
}

void HTMLSelectElement::saveLastSelection()
{
    if (isSingleSelectDropdownBox()) {
        m_lastOnChangeIndex = selectedIndex();
        return;
    }

    m_lastOnChangeSelection = listItems().map([](auto& element) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        return option && option->selected();
    });
}

void HTMLSelectElement::setActiveSelectionAnchorIndex(int index)
{
    m_activeSelectionAnchorIndex = index;
    invalidateListBoxRendererState();

    // Cache the selection state so we can restore the old selection as the new
    // selection pivots around this anchor index.
    m_cachedStateForActiveSelection = listItems().map([](auto& element) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        return option && option->selected();
    });
}

void HTMLSelectElement::setActiveSelectionEndIndex(int index)
{
    m_activeSelectionEndIndex = index;
    invalidateListBoxRendererState();
}

void HTMLSelectElement::updateListBoxSelection(bool deselectOtherOptions)
{
    ASSERT(renderer());

#if !PLATFORM(IOS_FAMILY)
    ASSERT(renderer()->isRenderListBox() || m_multiple || isBaseListBox());
#else
    ASSERT(renderer()->isRenderMenuList() || m_multiple || isBaseListBox());
#endif

    ASSERT(!listItems().size() || m_activeSelectionAnchorIndex >= 0);

    unsigned start = std::min(m_activeSelectionAnchorIndex, m_activeSelectionEndIndex);
    unsigned end = std::max(m_activeSelectionAnchorIndex, m_activeSelectionEndIndex);

    auto& items = listItems();
    for (unsigned i = 0; i < items.size(); ++i) {
        RefPtr element = dynamicDowncast<HTMLOptionElement>(*items[i]);
        if (!element || element->isDisabledFormControl())
            continue;

        if (i >= start && i <= end) {
            element->setSelectedState(m_activeSelectionState);
            element->setDirty(true);
        } else if (deselectOtherOptions || i >= m_cachedStateForActiveSelection.size())
            element->setSelectedState(false);
        else
            element->setSelectedState(m_cachedStateForActiveSelection[i]);
    }

    invalidateSelectedItems();
    invalidateButtonText();
    scrollToSelection();
    updateValidity();
}

bool HTMLSelectElement::updateListBoxSelectionForDrag(int listIndex)
{
    if (m_lastOnChangeSelection.isEmpty())
        return false;

    // Only extend selection if there is something selected.
    if (m_multiple && m_activeSelectionAnchorIndex < 0)
        return false;

    if (!m_multiple)
        setActiveSelectionAnchorIndex(listIndex);
    setActiveSelectionEndIndex(listIndex);
    updateListBoxSelection(!m_multiple);
    return true;
}

void HTMLSelectElement::listBoxOnChange()
{
    ASSERT(!isSingleSelectDropdownBox());

    updateSelectedContentIfEnabled();

    auto& items = listItems();

    // If the cached selection list is empty, or the size has changed, then fire
    // dispatchFormControlChangeEvent, and return early.
    if (m_lastOnChangeSelection.isEmpty() || m_lastOnChangeSelection.size() != items.size()) {
        dispatchFormControlChangeEvent();
        return;
    }

    // Update m_lastOnChangeSelection and fire dispatchFormControlChangeEvent.
    bool fireOnChange = false;
    for (unsigned i = 0; i < items.size(); ++i) {
        bool selected = [&] {
            RefPtr option = dynamicDowncast<HTMLOptionElement>(*items[i]);
            return option && option->selected();
        }();
        if (selected != m_lastOnChangeSelection[i])
            fireOnChange = true;
        m_lastOnChangeSelection[i] = selected;
    }

    if (fireOnChange) {
        dispatchInputEvent();
        dispatchFormControlChangeEvent();
    }
}

void HTMLSelectElement::handleListBoxMouseRelease()
{
    if (m_lastOnChangeSelection.isEmpty())
        return;

    listBoxOnChange();
}

void HTMLSelectElement::autoscrollListBox()
{
    CheckedPtr listBox = dynamicDowncast<RenderListBox>(renderer());
    RefPtr frame = document().frame();
    if (!listBox || !frame)
        return;

    auto mousePosition = flooredIntPoint(protect(frame->view())->windowToContents(frame->eventHandler().lastKnownMousePosition()));
    int endIndex = listBox->scrollToward(mousePosition);
    if (endIndex < 0 || isDisabledFormControl())
        return;

    SetForScope isAutoscrollingListBox { m_isAutoscrollingListBox, true };
    updateListBoxSelectionForDrag(endIndex);
}

void HTMLSelectElement::panScrollListBox(const IntPoint& panStartMousePosition)
{
    CheckedPtr listBox = dynamicDowncast<RenderListBox>(renderer());
    if (!listBox || listBox->panScrollToward(panStartMousePosition) < 0)
        return;

    SetForScope isAutoscrollingListBox { m_isAutoscrollingListBox, true };
    updateListBoxSelection(!multiple());
}

void HTMLSelectElement::stopListBoxAutoscroll()
{
    if (isDisabledFormControl())
        return;

    handleListBoxMouseRelease();
}

void HTMLSelectElement::dispatchChangeEventForMenuList()
{
    ASSERT(isSingleSelectDropdownBox());

    int selected = selectedIndex();
    if (m_lastOnChangeIndex != selected && m_isProcessingUserDrivenChange) {
        m_lastOnChangeIndex = selected;
        m_isProcessingUserDrivenChange = false;
        dispatchInputEvent();
        dispatchFormControlChangeEvent();
    }
}

void HTMLSelectElement::scrollToSelection()
{
#if !PLATFORM(IOS_FAMILY)
    if (usesMenuList())
        return;

    // Autoscrolling has already scrolled to the selection.
    if (m_isAutoscrollingListBox)
        return;

    if (CheckedPtr renderer = dynamicDowncast<RenderListBox>(this->renderer()))
        renderer->selectionChanged();
#else
    if (CheckedPtr renderer = this->renderer())
        renderer->repaint();
#endif
}

void HTMLSelectElement::setOptionsChangedOnRenderer()
{
    // RenderTreeUpdater transfers the list items to a list box and their labels to a menu list.
    invalidateRendererState();
    updatePopupIfVisible();
}

void HTMLSelectElement::updatePopupIfVisible()
{
#if !PLATFORM(IOS_FAMILY)
    if (!m_popupIsVisible)
        return;

    if (RefPtr popup = m_popup)
        popup->updateFromElement();
#endif
}

const Vector<WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData>>& HTMLSelectElement::listItems() const
{
    if (m_shouldRecalcListItems)
        recalcListItems();
    else {
#if ASSERT_ENABLED
        Vector<WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData>> items = m_listItems;
        recalcListItems(false);
        ASSERT(items == m_listItems);
#endif
    }

    return m_listItems;
}

void HTMLSelectElement::invalidateSelectedItems()
{
    if (RefPtr collection = cachedHTMLCollection(CollectionType::SelectedOptions))
        collection->invalidateCache();
}

void HTMLSelectElement::setRecalcListItems()
{
    m_shouldRecalcListItems = true;
    // Manual selection state is reset when manipulating the select programmatically.
    m_activeSelectionAnchorIndex = -1;
    m_activeSelectionEndIndex = -1;
    m_allowsNonContiguousSelection = false;
    setOptionsChangedOnRenderer();
    invalidateStyleForSubtree();
    if (!isConnected()) {
        if (RefPtr collection = cachedHTMLCollection(CollectionType::SelectOptions))
            collection->invalidateCache();
        invalidateSelectedItems();
    }

    Ref document = this->document();
    // A RenderListBox paints the list items itself, so the render tree does not report changes to them.
    if (CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(this->renderer())) {
        if (CheckedPtr cache = document->existingAXObjectCache())
            cache->childrenChanged(*renderListBox);
    }

    if (this == document->focusedElement()) {
        if (RefPtr page = document->page())
            page->chrome().client().focusedSelectElementDidChangeOptions(*this);
    }
}

void HTMLSelectElement::recalcListItems(bool updateSelectedStates, AllowStyleInvalidation allowStyleInvalidation) const
{
    m_listItems.shrink(0);
    m_optionListIndices.shrink(0);

    m_shouldRecalcListItems = false;

    RefPtr<HTMLOptionElement> addedSelectedOption;
    bool addedSelectedOptionWasRemoved = false;
    if (updateSelectedStates) {
        addedSelectedOption = std::exchange(m_addedSelectedOption, nullptr).get();
        addedSelectedOptionWasRemoved = std::exchange(m_addedSelectedOptionWasRemoved, false);
    }

    RefPtr<HTMLOptionElement> foundSelected;
    auto handleOptionElement = [&](HTMLOptionElement& option) {
        option.setCachedIndex(m_optionListIndices.size());
        m_optionListIndices.append(m_listItems.size());
        m_listItems.append(&option);
        if (updateSelectedStates && !m_multiple) {
            if (addedSelectedOptionWasRemoved)
                option.setSelectedState(false, allowStyleInvalidation);
            if (option.selected()) {
                if (foundSelected && foundSelected == addedSelectedOption)
                    option.setSelectedState(false, allowStyleInvalidation);
                else {
                    if (foundSelected)
                        foundSelected->setSelectedState(false, allowStyleInvalidation);
                    foundSelected = option;
                }
            } else if (m_size <= 1 && !foundSelected && !option.isDisabledFormControl()) {
                foundSelected = option;
                foundSelected->setSelectedState(true, allowStyleInvalidation);
            }
        }
    };

    for (auto it = descendantsOfType<HTMLElement>(*const_cast<HTMLSelectElement*>(this)).begin(); it;) {
        Ref descendant = *it;
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(descendant)) {
            handleOptionElement(*option);
            it.traverseNextSkippingChildren();
            continue;
        }
        if (is<HTMLOptGroupElement>(descendant)) {
            m_listItems.append(descendant.ptr());
            for (auto optGroupIt = descendantsOfType<HTMLElement>(descendant).begin(); optGroupIt;) {
                Ref optGroupDescendant = *optGroupIt;
                if (RefPtr option = dynamicDowncast<HTMLOptionElement>(optGroupDescendant)) {
                    handleOptionElement(*option);
                    optGroupIt.traverseNextSkippingChildren();
                    continue;
                }
                if (isAnyOf<HTMLDataListElement, HTMLHRElement, HTMLOptGroupElement, HTMLSelectElement, HTMLSelectedContentElement>(optGroupDescendant)) {
                    optGroupIt.traverseNextSkippingChildren();
                    continue;
                }
                optGroupIt.traverseNext();
            }
            it.traverseNextSkippingChildren();
            continue;
        }
        if (is<HTMLHRElement>(descendant)) {
            m_listItems.append(descendant.ptr());
            it.traverseNextSkippingChildren();
            continue;
        }
        if (isAnyOf<HTMLDataListElement, HTMLSelectElement, HTMLSelectedContentElement>(descendant)) {
            it.traverseNextSkippingChildren();
            continue;
        }
        it.traverseNext();
    }
}

int HTMLSelectElement::selectedIndex() const
{
    unsigned index = 0;

    // Return the number of the first option selected.
    for (auto& element : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(*element)) {
            if (option->selected())
                return index;
            ++index;
        }
    }

    return -1;
}

HTMLOptionElement* HTMLSelectElement::selectedOption()
{
    int index = selectedIndex();
    return index >= 0 ? item(index) : nullptr;
}

void HTMLSelectElement::setSelectedIndex(int index)
{
    selectOption(index, SelectOptionFlag::DeselectOtherOptions);
}

void HTMLSelectElement::setSelectedIndexForBindings(int index)
{
    selectOption(index, { SelectOptionFlag::DeselectOtherOptions, SelectOptionFlag::MakeOptionDirty });
}

void HTMLSelectElement::optionSelectionStateChanged(HTMLOptionElement& option, bool optionIsSelected)
{
    ASSERT(option.ownerSelectElement() == this);
    if (optionIsSelected) {
        selectOption(option.index());
        return;
    }

    if (!isSingleSelectDropdownBox()) {
        selectOption(-1);
        return;
    }

    for (auto& item : listItems()) {
        if (RefPtr candidate = dynamicDowncast<HTMLOptionElement>(item); candidate && !candidate->isDisabledFormControl()) {
            selectOption(candidate->index());
            return;
        }
    }
    selectOption(-1);
}

void HTMLSelectElement::selectOption(int optionIndex, OptionSet<SelectOptionFlag> flags)
{
    bool shouldDeselect = !m_multiple || flags.contains(SelectOptionFlag::DeselectOtherOptions);

    auto& items = listItems();
    int listIndex = optionToListIndex(optionIndex);

    RefPtr<HTMLElement> element;
    if (listIndex >= 0)
        element = items[listIndex].get();

    if (shouldDeselect)
        deselectItemsWithoutValidation(element.get());

    RefPtr<HTMLOptionElement> selectedOption;
    if (RefPtr option = dynamicDowncast<HTMLOptionElement>(element)) {
        if (m_activeSelectionAnchorIndex < 0 || shouldDeselect)
            setActiveSelectionAnchorIndex(listIndex);
        if (m_activeSelectionEndIndex < 0 || shouldDeselect)
            setActiveSelectionEndIndex(listIndex);
        option->setSelectedState(true);
        if (flags.contains(SelectOptionFlag::MakeOptionDirty))
            option->setDirty(true);
        selectedOption = option;
    }

    invalidateSelectedItems();
    updateValidity();

    // Update the button text element to display the new selection and ensure it picks up the new
    // selection's direction and unicode-bidi.
    if (m_multiple)
        invalidateButtonText();
    else
        updateButtonText(selectedOption.get(), optionIndex);
    updateSelectedContentIfEnabled(selectedOption.get());

    scrollToSelection();

    if (isSingleSelectDropdownBox()) {
        m_isProcessingUserDrivenChange = flags.contains(SelectOptionFlag::UserDriven);
        if (flags.contains(SelectOptionFlag::DispatchChangeEvent))
            dispatchChangeEventForMenuList();
        didUpdateActiveOption(optionIndex);
    }
}

int HTMLSelectElement::optionToListIndex(int optionIndex) const
{
    listItems();
    if (optionIndex < 0 || static_cast<unsigned>(optionIndex) >= m_optionListIndices.size())
        return -1;

    return m_optionListIndices[optionIndex];
}

int HTMLSelectElement::listToOptionIndex(int listIndex) const
{
    auto& items = listItems();
    if (listIndex < 0 || listIndex >= static_cast<int>(items.size()) || !is<HTMLOptionElement>(*items[listIndex]))
        return -1;

    return protect(downcast<HTMLOptionElement>(*items[listIndex]))->index();
}

void HTMLSelectElement::disabledStateChanged()
{
    HTMLFormControlElement::disabledStateChanged();
    invalidateListBoxRendererState();
}

void HTMLSelectElement::setFocus(bool shouldBeFocused, FocusVisibility visibility)
{
    HTMLFormControlElement::setFocus(shouldBeFocused, visibility);

    // The focus ring of a list box without a selection is on the first enabled option, and keyboard navigation starts there.
    if (shouldBeFocused && allowsNonContiguousSelection() && activeSelectionEndListIndex() < 0) {
        auto firstEnabledIndex = listItems().findIf([](auto& item) {
            RefPtr option = dynamicDowncast<HTMLOptionElement>(item);
            return option && !option->isDisabledFormControl();
        });
        if (firstEnabledIndex != notFound)
            setActiveSelectionEndIndex(firstEnabledIndex);
    }
    // A focused list box paints the selection in the active color.
    invalidateListBoxRendererState();
}

void HTMLSelectElement::dispatchFocusEvent(RefPtr<Element>&& oldFocusedElement, const FocusOptions& options)
{
    // Save the selection so it can be compared to the new selection when
    // dispatching change events during blur event dispatch.
    if (isSingleSelectDropdownBox())
        saveLastSelection();
    HTMLFormControlElement::dispatchFocusEvent(WTF::move(oldFocusedElement), options);
}

void HTMLSelectElement::dispatchBlurEvent(RefPtr<Element>&& newFocusedElement)
{
    // We only need to fire change events here for menu lists, because we fire
    // change events for list boxes whenever the selection change is actually made.
    // This matches other browsers' behavior.
    if (isSingleSelectDropdownBox())
        dispatchChangeEventForMenuList();
    HTMLFormControlElement::dispatchBlurEvent(WTF::move(newFocusedElement));
}

void HTMLSelectElement::deselectItemsWithoutValidation(HTMLElement* excludeElement)
{
    for (auto& element : listItems()) {
        if (element == excludeElement)
            continue;
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(*element))
            option->setSelectedState(false);
    }
    invalidateSelectedItems();
}

FormControlState HTMLSelectElement::saveFormControlState() const
{
    auto& items = listItems();
    FormControlState state(ReserveCapacityTag { }, items.size());
    for (auto& element : items) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        if (!option || !option->selected())
            continue;
        state.append(option->value());
        if (!multiple())
            break;
    }
    return state;
}

size_t HTMLSelectElement::searchOptionsForValue(const String& value, size_t listIndexStart, size_t listIndexEnd) const
{
    auto& items = listItems();
    size_t loopEndIndex = std::min(items.size(), listIndexEnd);
    for (size_t i = listIndexStart; i < loopEndIndex; ++i) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*items[i]);
        if (!option)
            continue;
        if (option->value() == value)
            return i;
    }
    return notFound;
}

void HTMLSelectElement::restoreFormControlState(const FormControlState& state)
{
    recalcListItems();

    auto& items = listItems();
    size_t itemsSize = items.size();
    if (!itemsSize)
        return;

    for (auto& element : items) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(*element))
            option->setSelectedState(false);
    }

    if (!multiple()) {
        size_t foundIndex = searchOptionsForValue(state[0], 0, itemsSize);
        if (foundIndex != notFound)
            Ref { downcast<HTMLOptionElement>(*items[foundIndex]) }->setSelectedState(true);
    } else {
        size_t startIndex = 0;
        for (auto& value : state) {
            size_t foundIndex = searchOptionsForValue(value, startIndex, itemsSize);
            if (foundIndex == notFound)
                foundIndex = searchOptionsForValue(value, 0, startIndex);
            if (foundIndex == notFound)
                continue;
            Ref { downcast<HTMLOptionElement>(*items[foundIndex]) }->setSelectedState(true);
            startIndex = foundIndex + 1;
        }
    }

    invalidateSelectedItems();
    setOptionsChangedOnRenderer();
    updateValidity();
    invalidateButtonText();
    updateSelectedContentIfEnabled();
}

void HTMLSelectElement::parseMultipleAttribute(const AtomString& value)
{
    auto oldBoxType = boxType();
    bool oldMultiple = m_multiple;
    bool clonedOptions = shouldCloneOptionsToSelectedContent();
    bool couldHaveBaseAppearance = canHaveBaseAppearance();
    int oldSelectedIndex = selectedIndex();
    setSizeAndMultiple(m_size, !value.isNull());
    if (oldBoxType != boxType() || couldHaveBaseAppearance != canHaveBaseAppearance())
        invalidateStyleAndRenderersForSubtree();
    if (oldMultiple != m_multiple) {
        if (oldSelectedIndex >= 0)
            setSelectedIndex(oldSelectedIndex);
        else {
            setRecalcListItems();
            updateValidity();
            invalidateSelectedItems();
            invalidateButtonText();
            updateSelectedContentIfEnabled();
        }
        if (!clonedOptions && shouldCloneOptionsToSelectedContent())
            cloneOptionsIntoSelectedContent();
    }
}

bool HTMLSelectElement::appendFormData(DOMFormData& formData)
{
    const AtomString& name = this->name();
    if (name.isEmpty())
        return false;

    bool successful = false;
    for (auto& element : listItems()) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        if (option && option->selected() && !option->isDisabledFormControl()) {
            formData.append(name, option->value());
            successful = true;
        }
    }

    // It's possible that this is a menulist with multiple options and nothing
    // will be submitted (!successful). We won't send a unselected non-disabled
    // option as fallback. This behavior matches to other browsers.
    return successful;
} 

void HTMLSelectElement::reset()
{
    RefPtr<HTMLOptionElement> firstOption;
    RefPtr<HTMLOptionElement> selectedOption;

    for (auto& element : listItems()) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(*element);
        if (!option)
            continue;

        option->setDirty(false);

        if (option->hasAttributeWithoutSynchronization(selectedAttr)) {
            if (selectedOption && !m_multiple)
                selectedOption->setSelectedState(false);
            option->setSelectedState(true);
            selectedOption = option;
        } else
            option->setSelectedState(false);

        if (!firstOption && !option->isDisabledFormControl())
            firstOption = WTF::move(option);
    }

    if (!selectedOption && firstOption && !m_multiple && m_size <= 1)
        firstOption->setSelectedState(true);

    setInteractedWithSinceLastFormSubmitEvent(false);
    invalidateSelectedItems();
    setOptionsChangedOnRenderer();
    invalidateStyleForSubtree();
    updateValidity();
    invalidateButtonText();
    updateSelectedContentIfEnabled();
}

#if !PLATFORM(WIN)

bool HTMLSelectElement::platformHandleKeydownEvent(KeyboardEvent* event)
{
    if (!RenderTheme::singleton().popsMenuByArrowKeys())
        return false;

    if (!document().settings().spatialNavigationEnabled()) {
        auto navigationKeys = navigationKeyIdentifiers();
        if (navigationKeys.isNext(event->keyIdentifier()) || navigationKeys.isPrevious(event->keyIdentifier())) {
            focus();
            protect(document())->updateStyleIfNeeded();
            // Calling focus() may cause us to lose our renderer. Return true so
            // that our caller doesn't process the event further, but don't set
            // the event as handled.
            if (!renderer() || !isDropdownBox())
                return true;

            openPickerForUserInteraction();

            event->setDefaultHandled();
        }
        return true;
    }

    return false;
}

#endif

static bool isClickInsidePopover(SelectPopoverElement* popover, Event& event)
{
    if (!popover)
        return false;
    RefPtr targetNode = dynamicDowncast<Node>(event.target());
    if (!targetNode)
        return false;
    RefPtr select = popover->selectElement();
    for (RefPtr element = dynamicDowncast<Element>(targetNode); element; element = element->parentElementInComposedTree()) {
        if (element == popover)
            return true;
        if (element == select)
            return false;
    }
    return false;
}

void HTMLSelectElement::menuListDefaultEventHandler(Event& event)
{
    ASSERT(renderer());
    ASSERT(isDropdownBox());

    if (!event.isTrusted())
        return;

    auto& eventNames = WebCore::eventNames();

    bool isBaseSelectPicker = usesBaseAppearancePicker();
    bool popoverOpen = isBaseSelectPicker && pickerPopoverIsShowing();

    if (event.type() == eventNames.keydownEvent) {
        RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event);
        if (!keyboardEvent)
            return;

        // When popover is open in base-select mode, let focused option handle navigation.
        if (popoverOpen)
            return;

        if (platformHandleKeydownEvent(keyboardEvent.get()))
            return;

        // When using spatial navigation, we want to be able to navigate away
        // from the select element when the user hits any of the arrow keys,
        // instead of changing the selection.
        if (document().settings().spatialNavigationEnabled()) {
            if (!m_activeSelectionState)
                return;
        }

        const String& keyIdentifier = keyboardEvent->keyIdentifier();
        auto& listItems = this->listItems();
        int listIndex = optionToListIndex(selectedIndex());

        // When using caret browsing, we want to be able to move the focus
        // out of the select element when user hits a left or right arrow key.
        if (document().settings().caretBrowsingEnabled()) {
            if (keyIdentifier == "Left"_s || keyIdentifier == "Right"_s)
                return;
        }

        listIndex = computeNavigationIndex(keyIdentifier, listIndex, navigationKeyIdentifiers());
        if (listIndex < 0)
            return;

        if (static_cast<size_t>(listIndex) < listItems.size())
            selectOption(listToOptionIndex(listIndex), { SelectOptionFlag::DeselectOtherOptions, SelectOptionFlag::DispatchChangeEvent, SelectOptionFlag::UserDriven, SelectOptionFlag::MakeOptionDirty });

        keyboardEvent->setDefaultHandled();
        return;
    }

    // Use key press event here since sending simulated mouse events
    // on key down blocks the proper sending of the key press event.
    if (event.type() == eventNames.keypressEvent) {
        RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event);
        if (!keyboardEvent)
            return;

        // When popover is open in base-select mode, let focused option handle key presses. Nothing
        // is focused when every option is hidden or disabled, so type-ahead is handled here too.
        if (popoverOpen) {
            handleTypeAheadKeypress(*keyboardEvent);
            return;
        }

        int keyCode = keyboardEvent->keyCode();
        bool handled = false;

        if (keyCode == ' ' && document().settings().spatialNavigationEnabled()) {
            // Use space to toggle arrow key handling for selection change or spatial navigation.
            m_activeSelectionState = !m_activeSelectionState;
            keyboardEvent->setDefaultHandled();
            return;
        }

        if (RenderTheme::singleton().popsMenuBySpaceOrReturn()) {
            if (keyCode == ' ' || keyCode == '\r') {
                focus();
                protect(document())->updateStyleIfNeeded();

                // Calling focus() may remove the renderer or change the renderer type.
                if (!renderer() || !isDropdownBox())
                    return;

                openPickerForUserInteraction();

                handled = true;
            }
        } else if (RenderTheme::singleton().popsMenuByArrowKeys()) {
            if (keyCode == ' ') {
                focus();
                protect(document())->updateStyleIfNeeded();

                // Calling focus() may remove the renderer or change the renderer type.
                if (!renderer() || !isDropdownBox())
                    return;

                openPickerForUserInteraction();

                handled = true;
            } else if (keyCode == '\r') {
                if (RefPtr form = this->form())
                    form->submitImplicitly(*keyboardEvent, false);
                if (isSingleSelectDropdownBox())
                    dispatchChangeEventForMenuList();
                else
                    listBoxOnChange();
                handled = true;
            }
        }

        if (handled)
            keyboardEvent->setDefaultHandled();
        return;
    }

    if (RefPtr mouseEvent = dynamicDowncast<MouseEvent>(event); event.type() == eventNames.mousedownEvent && mouseEvent && mouseEvent->button() == MouseButton::Left) {
        focus();
        protect(document())->updateStyleIfNeeded();
#if !PLATFORM(IOS_FAMILY)
        if (!renderer() || !isDropdownBox()) {
#else
        if (!usesBaseAppearancePicker()) {
#endif
            event.setDefaultHandled();
            return;
        }
        if (isOpen()) {
            m_pickerOpeningMouseLocation = { };
            if (!usesBaseAppearancePicker()) {
#if !PLATFORM(IOS_FAMILY)
                hidePopup();
#endif
                hidePickerPopoverElement();
            } else if (!isClickInsidePopover(protect(m_popover), event))
                hidePickerPopoverElement();
        } else {
            if (usesBaseAppearancePicker())
                m_pickerOpeningMouseLocation = mouseEvent->absoluteLocation();
            openPickerForUserInteraction(false);
        }

        event.setDefaultHandled();
        return;
    }

#if !PLATFORM(IOS_FAMILY)
    if (event.type() == eventNames.blurEvent && !focused()) {
        if (m_popupIsVisible)
            hidePopup();
    }
#endif
}

void HTMLSelectElement::updateSelectedState(int listIndex, bool multi, bool shift)
{
    auto& items = listItems();
    int listSize = static_cast<int>(items.size());
    if (listIndex < 0 || listIndex >= listSize)
        return;

    Ref clickedElement = *items[listIndex];
    if (is<HTMLOptGroupElement>(clickedElement))
        return;

    // Save the selection so it can be compared to the new selection when
    // dispatching change events during mouseup, or after autoscroll finishes.
    saveLastSelection();

    m_activeSelectionState = true;

    bool shiftSelect = m_multiple && shift;
    bool multiSelect = m_multiple && multi && !shift;

    if (RefPtr option = dynamicDowncast<HTMLOptionElement>(clickedElement)) {
        // Keep track of whether an active selection (like during drag
        // selection), should select or deselect.
        if (option->selected() && multiSelect)
            m_activeSelectionState = false;
        if (!m_activeSelectionState)
            option->setSelectedState(false);
    }

    // If we're not in any special multiple selection mode, then deselect all
    // other items, excluding the clicked option. If no option was clicked, then
    // this will deselect all items in the list.
    if (!shiftSelect && !multiSelect)
        deselectItemsWithoutValidation(clickedElement.ptr());

    // If the anchor hasn't been set, and we're doing a single selection or a
    // shift selection, then initialize the anchor to the first selected index.
    if (m_activeSelectionAnchorIndex < 0 && !multiSelect)
        setActiveSelectionAnchorIndex(optionToListIndex(selectedIndex()));

    // Set the selection state of the clicked option.
    if (RefPtr option = dynamicDowncast<HTMLOptionElement>(clickedElement); option && !option->isDisabledFormControl())
        option->setSelectedState(true);

    // If there was no selectedIndex() for the previous initialization, or If
    // we're doing a single selection, or a multiple selection (using cmd or
    // ctrl), then initialize the anchor index to the listIndex that just got
    // clicked.
    if (m_activeSelectionAnchorIndex < 0 || !shiftSelect)
        setActiveSelectionAnchorIndex(listIndex);

    invalidateSelectedItems();
    setActiveSelectionEndIndex(listIndex);
    updateListBoxSelection(!multiSelect);
}

void HTMLSelectElement::listBoxDefaultEventHandler(Event& event)
{
    auto& listItems = this->listItems();

    auto& eventNames = WebCore::eventNames();
    RefPtr mouseEvent = dynamicDowncast<MouseEvent>(event);
    RefPtr frame = document().frame();
    if (event.type() == eventNames.mousedownEvent && mouseEvent && mouseEvent->button() == MouseButton::Left) {
        focus();
        protect(document())->updateStyleIfNeeded();

        // Calling focus() may remove or change our renderer, in which case we don't want to handle the event further.
        CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(this->renderer());
        if (!renderListBox)
            return;

        // Convert to coords relative to the list box if needed.
        IntPoint localOffset = roundedIntPoint(renderListBox->absoluteToLocal(mouseEvent->absoluteLocation(), MapCoordinatesMode::UseTransforms));
        int listIndex = renderListBox->listIndexAtOffset(toIntSize(localOffset));
        if (listIndex >= 0) {
            if (!isDisabledFormControl()) {
#if PLATFORM(COCOA)
                updateSelectedState(listIndex, mouseEvent->metaKey(), mouseEvent->shiftKey());
#else
                updateSelectedState(listIndex, mouseEvent->ctrlKey(), mouseEvent->shiftKey());
#endif
            }
            if (frame)
                frame->eventHandler().setMouseDownMayStartAutoscroll();

            mouseEvent->setDefaultHandled();
        }
    } else if (event.type() == eventNames.mousemoveEvent && mouseEvent) {
        CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(*renderer());
        if (!renderListBox)
            return;
        if (renderListBox->canBeScrolledAndHasScrollableArea())
            return;

        if (mouseEvent->button() != MouseButton::Left || !mouseEvent->buttonDown())
            return;

        IntPoint localOffset = roundedIntPoint(renderListBox->absoluteToLocal(mouseEvent->absoluteLocation(), MapCoordinatesMode::UseTransforms));
        int listIndex = renderListBox->listIndexAtOffset(toIntSize(localOffset));
        if (listIndex >= 0) {
            if (!isDisabledFormControl() && !updateListBoxSelectionForDrag(listIndex))
                return;
            if (frame) {
                frame->eventHandler().setCapturingMouseEventsElement(this);
                m_isCapturingMouseEvents = true;
            }

            mouseEvent->setDefaultHandled();
        }
    } else if (event.type() == eventNames.mouseupEvent && mouseEvent && mouseEvent->button() == MouseButton::Left && frame) {
        if (m_isCapturingMouseEvents) {
            frame->eventHandler().setCapturingMouseEventsElement(nullptr);
            m_isCapturingMouseEvents = false;
        }
        // If this select is autoscrolling, stopAutoscroll() will call
        // handleListBoxMouseRelease() when the autoscroll timer stops,
        // so avoid calling it here.
        if (frame->eventHandler().autoscrollRenderer() == renderer())
            return;
        handleListBoxMouseRelease();
    } else if (event.type() == eventNames.keydownEvent) {
        RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event);
        if (!keyboardEvent)
            return;

        auto navigationKeys = navigationKeyIdentifiers();

        const String& keyIdentifier = keyboardEvent->keyIdentifier();

        bool handled = false;
        int endIndex = 0;
        if (m_activeSelectionEndIndex < 0) {
            // Initialize the end index
            if (navigationKeys.isNext(keyIdentifier) || keyIdentifier == "PageDown"_s) {
                int startIndex = lastSelectedListIndex();
                handled = true;
                if (navigationKeys.isNext(keyIdentifier))
                    endIndex = nextSelectableListIndex(startIndex);
                else
                    endIndex = nextSelectableListIndexPageAway(startIndex, SkipDirection::Forwards);
            } else if (navigationKeys.isPrevious(keyIdentifier) || keyIdentifier == "PageUp"_s) {
                int startIndex = optionToListIndex(selectedIndex());
                handled = true;
                if (navigationKeys.isPrevious(keyIdentifier))
                    endIndex = previousSelectableListIndex(startIndex);
                else
                    endIndex = nextSelectableListIndexPageAway(startIndex, SkipDirection::Backwards);
            }
        } else {
            // Set the end index based on the current end index.
            if (navigationKeys.isNext(keyIdentifier)) {
                endIndex = nextSelectableListIndex(m_activeSelectionEndIndex);
                handled = true;
            } else if (navigationKeys.isPrevious(keyIdentifier)) {
                endIndex = previousSelectableListIndex(m_activeSelectionEndIndex);
                handled = true;
            } else if (keyIdentifier == "PageDown"_s) {
                endIndex = nextSelectableListIndexPageAway(m_activeSelectionEndIndex, SkipDirection::Forwards);
                handled = true;
            } else if (keyIdentifier == "PageUp"_s) {
                endIndex = nextSelectableListIndexPageAway(m_activeSelectionEndIndex, SkipDirection::Backwards);
                handled = true;
            }
        }
        if (keyIdentifier == "Home"_s) {
            endIndex = firstSelectableListIndex();
            handled = true;
        } else if (keyIdentifier == "End"_s) {
            endIndex = lastSelectableListIndex();
            handled = true;
        }

        if (document().settings().spatialNavigationEnabled()) {
            // Check if the selection moves to the boundary.
            if (keyIdentifier == "Left"_s || keyIdentifier == "Right"_s || ((keyIdentifier == "Down"_s || keyIdentifier == "Up"_s) && endIndex == m_activeSelectionEndIndex))
                return;
        }

        if (endIndex >= 0 && handled) {
            // Save the selection so it can be compared to the new selection
            // when dispatching change events immediately after making the new
            // selection.
            saveLastSelection();

            ASSERT_UNUSED(listItems, !listItems.size() || static_cast<size_t>(endIndex) < listItems.size());
            setActiveSelectionEndIndex(endIndex);

#if PLATFORM(COCOA)
            m_allowsNonContiguousSelection = m_multiple && document().settings().spatialNavigationEnabled();
#else
            m_allowsNonContiguousSelection = m_multiple && (document().settings().spatialNavigationEnabled() || keyboardEvent->ctrlKey());
#endif
            bool selectNewItem = keyboardEvent->shiftKey() || !m_allowsNonContiguousSelection;

            if (selectNewItem)
                m_activeSelectionState = true;
            // If the anchor is unitialized, or if we're going to deselect all
            // other options, then set the anchor index equal to the end index.
            bool deselectOthers = !m_multiple || (!keyboardEvent->shiftKey() && selectNewItem);
            if (m_activeSelectionAnchorIndex < 0 || deselectOthers) {
                if (deselectOthers)
                    deselectItemsWithoutValidation();
                setActiveSelectionAnchorIndex(m_activeSelectionEndIndex);
            }

            if (selectNewItem)
                updateListBoxSelection(deselectOthers);

            // The list box gets the list items and the selection with the next render tree update.
            protect(document())->updateLayoutIgnorePendingStylesheets();
            if (CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(this->renderer()))
                renderListBox->scrollToRevealElementAtListIndex(endIndex);
            if (selectNewItem)
                listBoxOnChange();

            keyboardEvent->setDefaultHandled();
        }
    } else if (event.type() == eventNames.keypressEvent) {
        RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event);
        if (!keyboardEvent)
            return;

        if (handleImplicitSubmissionKeypress(*keyboardEvent))
            return;

        if (m_multiple && keyboardEvent->keyCode() == ' ' && m_allowsNonContiguousSelection) {
            // Use space to toggle selection change.
            m_activeSelectionState = !m_activeSelectionState;
            ASSERT(m_activeSelectionEndIndex >= 0);
            ASSERT(m_activeSelectionEndIndex < static_cast<int>(listItems.size()));
            ASSERT(is<HTMLOptionElement>(*listItems[m_activeSelectionEndIndex]));
            updateSelectedState(m_activeSelectionEndIndex, true /*multi*/, false /*shift*/);
            listBoxOnChange();
            keyboardEvent->setDefaultHandled();
        }
    }
}

void HTMLSelectElement::baseAppearanceListBoxDefaultEventHandler(Event& event)
{
    ASSERT(renderer());
    ASSERT(isBaseListBox());

    if (!event.isTrusted())
        return;

    auto& eventNames = WebCore::eventNames();

    if (RefPtr mouseEvent = dynamicDowncast<MouseEvent>(event); mouseEvent && event.type() == eventNames.mousedownEvent && mouseEvent->button() == MouseButton::Left) {
        focus();
        event.setDefaultHandled();
        return;
    }

    RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event);
    if (!keyboardEvent)
        return;

    if (event.type() == eventNames.keydownEvent) {
        handleNavigationKeydown(*keyboardEvent, optionToListIndex(selectedIndex()));
        return;
    }

    if (event.type() != eventNames.keypressEvent)
        return;

    if (handleImplicitSubmissionKeypress(*keyboardEvent))
        return;

    handleTypeAheadKeypress(*keyboardEvent);
}

void HTMLSelectElement::defaultEventHandler(Event& event)
{
    if (!renderer())
        return;

    if (isDisabledFormControl()) {
        HTMLFormControlElement::defaultEventHandler(event);
        return;
    }

    if (isBaseListBox())
        baseAppearanceListBoxDefaultEventHandler(event);
    else if (isDropdownBox())
        menuListDefaultEventHandler(event);
    else
        listBoxDefaultEventHandler(event);

    if (event.defaultHandled())
        return;

    // Type-ahead moves focus where the options are focusable, which the handlers above do. A
    // dropdown box with its picker closed has none, so it still selects.
    if (event.type() == eventNames().keypressEvent && !isBaseListBox() && !(usesBaseAppearancePicker() && pickerPopoverIsShowing())) {
        if (RefPtr keyboardEvent = dynamicDowncast<KeyboardEvent>(event)) {
            if (!keyboardEvent->ctrlKey() && !keyboardEvent->altKey() && !keyboardEvent->metaKey() && u_isprint(keyboardEvent->charCode())) {
                typeAheadFind(*keyboardEvent);
                event.setDefaultHandled();
                return;
            }
        }
    }
    HTMLFormControlElement::defaultEventHandler(event);
}

int HTMLSelectElement::lastSelectedListIndex() const
{
    auto& items = listItems();
    for (size_t i = items.size(); i;) {
        RefPtr element = dynamicDowncast<HTMLOptionElement>(*items[--i]);
        if (element && element->selected())
            return i;
    }
    return -1;
}

int HTMLSelectElement::indexOfSelectedOption() const
{
    return optionToListIndex(selectedIndex());
}

int HTMLSelectElement::optionCount() const
{
    return listItems().size();
}

String HTMLSelectElement::optionAtIndex(int index) const
{
    RefPtr option = dynamicDowncast<HTMLOptionElement>(*listItems()[index]);
    if (!option || option->isDisabledFormControl())
        return { };
    return option->textIndentedToRespectGroupLabel();
}

void HTMLSelectElement::typeAheadFind(KeyboardEvent& event)
{
    int index = typeAheadMatchIndex(event);
    if (index < 0)
        return;
    selectOption(listToOptionIndex(index), { SelectOptionFlag::DeselectOtherOptions, SelectOptionFlag::DispatchChangeEvent, SelectOptionFlag::UserDriven, SelectOptionFlag::MakeOptionDirty });
    if (!isSingleSelectDropdownBox())
        listBoxOnChange();
}

int HTMLSelectElement::typeAheadMatchIndex(KeyboardEvent& event)
{
    return m_typeAhead.handleEvent(&event, TypeAhead::MatchPrefix | TypeAhead::CycleFirstChar);
}

unsigned HTMLSelectElement::length() const
{
    unsigned options = 0;

    auto& items = listItems();
    for (unsigned i = 0; i < items.size(); ++i) {
        if (is<HTMLOptionElement>(*items[i]))
            ++options;
    }

    return options;
}

#if PLATFORM(IOS_FAMILY)
NO_RETURN_DUE_TO_ASSERT
void HTMLSelectElement::showPopup()
{
    ASSERT_NOT_REACHED();
}
#else
void HTMLSelectElement::showPopup()
{
    if (isOpen())
        return;

    if (!renderer() || !usesMenuList())
        return;

    RefPtr frame = document().frame();
    if (!frame)
        return;

    RefPtr frameView = frame->view();
    if (!frameView)
        return;

    setPopupIsVisible(true);

    // Ensure layout is up-to-date before computing the element location.
    protect(document())->updateLayout();

    // A :open rule can rebuild the renderer, which also hides the popup.
    CheckedPtr renderer = this->renderer();
    if (!renderer || !usesMenuList())
        return;
    setPopupIsVisible(true);
    if (!m_popup)
        m_popup = document().page()->chrome().createPopupMenu(*this);

    // Compute the top left taking transforms into account, but use
    // the actual width of the element to size the popup.
    FloatPoint absTopLeft = renderer->localToAbsolute(FloatPoint(), MapCoordinatesMode::UseTransforms);
    m_lastPopupLocationForTesting = absTopLeft;

    IntRect absBounds = renderer->absoluteBoundingBoxRectIgnoringTransforms();
    absBounds.setLocation(roundedIntPoint(absTopLeft));

    protect(m_popup)->show(absBounds, *frameView, m_multiple ? -1 : optionToListIndex(selectedIndex())); // May run JS.
}

void HTMLSelectElement::hidePopup()
{
    if (RefPtr popup = m_popup)
        popup->hide();
}
#endif

void HTMLSelectElement::setPopupIsVisible(bool visible)
{
    if (m_popupIsVisible == visible)
        return;

    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Open, visible);
    m_popupIsVisible = visible;
}

bool HTMLSelectElement::pickerPopoverIsShowing() const
{
    return m_popover && m_popover->isPopoverShowing();
}

bool HTMLSelectElement::isOpen() const
{
    if (pickerPopoverIsShowing())
        return supportsBaseAppearancePicker();
    return m_popupIsVisible;
}

void HTMLSelectElement::showPickerInternal()
{
    if (!usesBaseAppearancePicker()) {
#if !PLATFORM(IOS_FAMILY)
        showPopup();
#endif
        return;
    }
    if (RefPtr popover = m_popover)
        popover->showPopoverInternal(this);
    if (!pickerPopoverIsShowing())
        return;

    // Script run by hiding other popovers, or a :open rule that now matches, can rule out the picker.
    protect(document())->updateStyleIfNeeded();
    if (!usesBaseAppearancePicker())
        hidePickerPopoverElement();
}

void HTMLSelectElement::openPickerForUserInteraction(std::optional<bool> focusVisible)
{
    // Save the selection so it can be compared to the new selection when
    // dispatching change events during selectOption, which gets called from
    // RenderMenuList::valueChanged, which gets called after the user makes
    // a selection from the menu.
    saveLastSelection();
    showPickerInternal(); // May run JS and cause the renderer to get destroyed.

    if (!pickerPopoverIsShowing())
        return;

    int listIndex = optionToListIndex(selectedIndex());
    if (listIndex < 0)
        listIndex = firstSelectableListIndex();
    focusOptionAtIndex(listIndex, focusVisible);
}

bool HTMLSelectElement::handleNavigationKeydown(KeyboardEvent& event, int currentListIndex)
{
    const String& keyIdentifier = event.keyIdentifier();
    int listIndex = computeNavigationIndex(keyIdentifier, currentListIndex, optionNavigationKeyIdentifiers());
    if (listIndex < 0)
        return false;

    auto scrollMode = OptionScrollMode::Nearest;
    if (keyIdentifier == "PageDown"_s)
        scrollMode = OptionScrollMode::AlignBottom;
    else if (keyIdentifier == "PageUp"_s)
        scrollMode = OptionScrollMode::AlignTop;

    focusOptionAtIndex(listIndex, std::nullopt, scrollMode);
    event.setDefaultHandled();
    return true;
}

bool HTMLSelectElement::handleTypeAheadKeypress(KeyboardEvent& event)
{
    // Type-ahead moves focus rather than selecting, as it does once an option has focus.
    if (event.ctrlKey() || event.altKey() || event.metaKey() || !u_isprint(event.charCode()))
        return false;

    int listIndex = typeAheadMatchIndex(event);
    if (listIndex >= 0)
        focusOptionAtIndex(listIndex);
    event.setDefaultHandled();
    return true;
}

bool HTMLSelectElement::handleImplicitSubmissionKeypress(KeyboardEvent& event)
{
    if (event.keyCode() != '\r')
        return false;

    if (RefPtr form = this->form())
        form->submitImplicitly(event, false);
    event.setDefaultHandled();
    return true;
}

void HTMLSelectElement::focusOptionAtIndex(int listIndex, std::optional<bool> focusVisible, OptionScrollMode scrollMode)
{
    if (!optionsAreRenderedWithBaseAppearance())
        return;

    auto& items = listItems();
    if (listIndex < 0 || static_cast<size_t>(listIndex) >= items.size())
        return;

    RefPtr option = dynamicDowncast<HTMLOptionElement>(items[listIndex].get());
    if (!option)
        return;

    FocusOptions focusOptions;
    focusOptions.preventScroll = true;
    focusOptions.focusVisible = focusVisible;
    option->focus(focusOptions);

    switch (scrollMode) {
    case OptionScrollMode::Nearest:
        option->scrollIntoViewIfNeeded();
        break;
    case OptionScrollMode::AlignTop:
        option->scrollIntoView(true);
        break;
    case OptionScrollMode::AlignBottom:
        option->scrollIntoView(false);
        break;
    }
}

ExceptionOr<void> HTMLSelectElement::showPicker()
{
    RefPtr frame = document().frame();
    if (!frame)
        return { };

    if (!isMutable())
        return Exception { ExceptionCode::InvalidStateError, "Select showPicker() cannot be used on immutable controls."_s };

    // In cross-origin iframes it should throw a "SecurityError" DOMException. In same-origin iframes it should work fine.
    RefPtr localTopFrame = dynamicDowncast<LocalFrame>(frame->tree().top());
    if (!localTopFrame || !protect(protect(frame->document())->securityOrigin())->isSameOriginAs(protect(protect(localTopFrame->document())->securityOrigin())))
        return Exception { ExceptionCode::SecurityError, "Select showPicker() called from cross-origin iframe."_s };

    RefPtr window = frame->window();
    if (!window || !window->consumeTransientActivation())
        return Exception { ExceptionCode::NotAllowedError, "Select showPicker() requires a user gesture."_s };

    protect(document())->updateStyleIfNeeded();
    showPickerInternal(); // showPickerInternal() may run JS and cause the renderer to get destroyed.

    return { };
}

void HTMLSelectElement::updateSelectedContentIfEnabled(HTMLOptionElement* selectedOption)
{
    RELEASE_ASSERT(ScriptDisallowedScope::InMainThread::isScriptAllowed());

    auto& settings = document().settings();
    if (settings.htmlEnhancedSelectEnabled() && !settings.mutationEventsEnabled())
        updateSelectedContent(selectedOption);
}

void HTMLSelectElement::updateSelectedContent(HTMLOptionElement* selectedOption)
{
    RELEASE_ASSERT(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    ASSERT(document().settings().htmlEnhancedSelectEnabled());
    ASSERT(!document().settings().mutationEventsEnabled());

    // If we're cloning options to selected content, then updateSelectedContent only updates
    // the selectedness of the clones, so a queued re-clone (if any) has to stay queued.
    if (!shouldCloneOptionsToSelectedContent())
        m_hasQueuedSelectedContentUpdate = false;
    if (!m_selectedContentDescendantCount || !updatesSelectedContent())
        return;

    if (shouldCloneOptionsToSelectedContent()) {
        updateClonedOptionSelectedStates();
        return;
    }

    RefPtr selectedOptionRef = selectedOption;
    if (!selectedOptionRef)
        selectedOptionRef = firstSelectedOption();
    m_selectedContentShowsOption = !!selectedOptionRef;

    for (Ref selectedContent : selectedContentElements())
        selectedContent->updateFromOption(selectedOptionRef.get());
}

bool HTMLSelectElement::updatesSelectedContent() const
{
    return !m_multiple || document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled();
}

Vector<Ref<HTMLSelectedContentElement>> HTMLSelectElement::selectedContentElements() const
{
    Vector<Ref<HTMLSelectedContentElement>> result;
    for (Ref selectedContent : descendantsOfType<HTMLSelectedContentElement>(*const_cast<HTMLSelectElement*>(this))) {
        if (!selectedContent->isDisabled())
            result.append(selectedContent);
    }
    return result;
}

void HTMLSelectElement::cloneOptionsIntoSelectedContent()
{
    RELEASE_ASSERT(ScriptDisallowedScope::InMainThread::isScriptAllowed());

    if (!shouldCloneOptionsToSelectedContent())
        return;
    m_hasQueuedSelectedContentUpdate = false;
    // finishParsingChildren() clones them all once they're parsed.
    if (!isFinishedParsingChildren() || !m_selectedContentDescendantCount || !updatesSelectedContent())
        return;

    m_selectedContentClones.clear();
    for (Ref selectedContent : selectedContentElements())
        cloneOptionsIntoSelectedContent(selectedContent);
    m_optionsWithInvalidClonedSelectedState.clear();
    m_clonedOptionSelectedStatesAreInvalid = false;
}

void HTMLSelectElement::cloneOptionsIntoSelectedContent(HTMLSelectedContentElement& selectedContent)
{
    ASSERT(document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled());

    Vector<Ref<HTMLOptionElement>> options;
    for (auto& item : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(item.get()))
            options.append(option.releaseNonNull());
    }

    selectedContent.updateFromOptions(options);
    for (Ref clone : childrenOfType<HTMLOptionElement>(selectedContent)) {
        if (RefPtr option = clone->selectedContentSource())
            m_selectedContentClones.add(*option, Vector<WeakPtr<HTMLOptionElement, WeakPtrImplWithEventTargetData>> { }).iterator->value.append(clone.get());
    }
}

void HTMLSelectElement::invalidateClonedOptionSelectedState(HTMLOptionElement& option)
{
    if (m_selectedContentClones.contains(option))
        m_optionsWithInvalidClonedSelectedState.add(option);
}

// Unless a selectedcontent element or its clones changed, or the clones are about to be replaced, only the clones of
// options whose selectedness changed need updating.
void HTMLSelectElement::updateClonedOptionSelectedStates()
{
    if (m_clonedOptionSelectedStatesAreInvalid || m_hasQueuedSelectedContentUpdate) {
        m_optionsWithInvalidClonedSelectedState.clear();
        for (Ref selectedContent : selectedContentElements())
            selectedContent->updateClonedOptionSelectedStates();
        return;
    }

    updateListItemSelectedStates();
    for (Ref option : std::exchange(m_optionsWithInvalidClonedSelectedState, { })) {
        for (auto& weakClone : m_selectedContentClones.get(option)) {
            RefPtr clone = weakClone;
            RefPtr selectedContent = clone ? dynamicDowncast<HTMLSelectedContentElement>(clone->parentNode()) : nullptr;
            if (selectedContent && !selectedContent->isDisabled())
                clone->setSelectedState(option->ownerSelectElement() == this && option->selected());
        }
    }
}

RefPtr<HTMLOptionElement> HTMLSelectElement::selectedOptionForSelectedContent() const
{
    if (m_multiple || !m_selectedContentDescendantCount)
        return nullptr;
    return firstSelectedOption();
}

// https://html.spec.whatwg.org/#reset-a-select's-selectedness
void HTMLSelectElement::resetSelectedness(HTMLOptionElement* oldSelectedOption)
{
    setRecalcListItems();
    updateValidity();
    if (RefPtr selectedOption = selectedOptionForSelectedContent(); selectedOption != oldSelectedOption)
        updateSelectedContentIfEnabled(selectedOption.get());
}

void HTMLSelectElement::queueSelectedContentUpdate(const HTMLOptionElement& option)
{
    if (!shouldCloneOptionsToSelectedContent() && !option.selectedWithoutUpdate() && (m_selectedContentShowsOption || m_size > 1))
        return;

    queueSelectedContentUpdate();
}

// https://html.spec.whatwg.org/#queue-an-update-of-a-select's-descendant-selectedcontent-elements
void HTMLSelectElement::queueSelectedContentUpdate()
{
    if (shouldCloneOptionsToSelectedContent() && !isFinishedParsingChildren())
        return;
    if (m_hasQueuedSelectedContentUpdate || !m_selectedContentDescendantCount || !updatesSelectedContent())
        return;

    m_hasQueuedSelectedContentUpdate = true;
    Ref document = this->document();
    document->queueMicrotask([weakThis = WeakPtr<HTMLSelectElement, WeakPtrImplWithEventTargetData> { *this }] {
        if (RefPtr select = weakThis)
            select->performPendingSelectedContentUpdate();
    });
}

// https://html.spec.whatwg.org/#perform-a-select's-pending-selectedcontent-update
void HTMLSelectElement::performPendingSelectedContentUpdate()
{
    if (!m_hasQueuedSelectedContentUpdate)
        return;
    if (shouldCloneOptionsToSelectedContent())
        cloneOptionsIntoSelectedContent();
    else
        updateSelectedContentIfEnabled();
}

RefPtr<HTMLOptionElement> HTMLSelectElement::firstSelectedOption() const
{
    for (auto& element : listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(*element); option && option->selected())
            return option;
    }
    return nullptr;
}

void HTMLSelectElement::registerSelectedContentElement()
{
    ++m_selectedContentDescendantCount;
}

void HTMLSelectElement::unregisterSelectedContentElement()
{
    ASSERT(m_selectedContentDescendantCount > 0);
    m_clonedOptionSelectedStatesAreInvalid = true;
    if (!--m_selectedContentDescendantCount)
        m_selectedContentShowsOption = false;
}

// PopupMenuClient methods
void HTMLSelectElement::valueChanged(unsigned listIndex, bool fireOnChange)
{
    // Check to ensure a page navigation has not occurred while
    // the popup was up.
    RefPtr frame = document().frame();
    if (!frame || &document() != frame->document())
        return;

    optionSelectedByUser(listToOptionIndex(listIndex), fireOnChange, m_multiple);
}

String HTMLSelectElement::itemText(unsigned listIndex) const
{
    auto& listItems = this->listItems();
    if (listIndex >= listItems.size())
        return String();

    String itemString;
    if (RefPtr optGroupElement = dynamicDowncast<HTMLOptGroupElement>(listItems[listIndex].get()))
        itemString = optGroupElement->groupLabelText();
    if (RefPtr optionElement = dynamicDowncast<HTMLOptionElement>(listItems[listIndex].get()))
        itemString = optionElement->textIndentedToRespectGroupLabel();

    if (CheckedPtr renderer = this->renderer())
        return applyTextTransform(protect(renderer->style()).get(), itemString);
    return itemString;
}

String HTMLSelectElement::itemToolTip(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    if (listIndex >= listItems.size())
        return String();

    RefPtr element = listItems[listIndex].get();
    return element ? element->title() : String();
}

String HTMLSelectElement::itemAccessibilityText(unsigned listIndex) const
{
    // Allow the accessible name be changed if necessary.
    const auto& listItems = this->listItems();
    if (listIndex >= listItems.size())
        return String();
    RefPtr element = listItems[listIndex].get();
    return element->attributeWithoutSynchronization(aria_labelAttr);
}

bool HTMLSelectElement::itemIsEnabled(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    if (listIndex >= listItems.size())
        return false;

    RefPtr element = listItems[listIndex].get();
    if (!is<HTMLOptionElement>(*element))
        return false;

    if (RefPtr parentElement = element->parentElement()) {
        if (is<HTMLOptGroupElement>(*parentElement) && parentElement->isDisabledFormControl())
            return false;
    }

    return !element->isDisabledFormControl();
}

PopupMenuStyle HTMLSelectElement::itemStyle(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    if (!listItems.size())
        return menuStyle();
    if (listIndex >= listItems.size())
        listIndex = 0;
    RefPtr element = listItems[listIndex].get();

    CheckedPtr style = element->computedStyleForEditability();
    if (!style)
        return menuStyle();

    Color itemBackgroundColor;
    bool itemHasCustomBackgroundColor = false;
    if (CheckedPtr menuList = dynamicDowncast<RenderMenuList>(renderer())) {
        auto backgroundColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter();
        itemHasCustomBackgroundColor = backgroundColor.isValid() && backgroundColor.isVisible();
        itemBackgroundColor = [&] {
            if (backgroundColor.isOpaque())
                return backgroundColor;
            // Otherwise, the item's background is overlayed on top of the menu background.
            auto overlaidColor = blendSourceOver(protect(menuList->style())->visitedDependentUsedBackgroundColorApplyingColorFilter(), backgroundColor);
            if (overlaidColor.isOpaque())
                return overlaidColor;
            // If the menu background is not opaque, then add an opaque white background behind.
            return blendSourceOver(Color::white, overlaidColor);
        }();
    }

    return PopupMenuStyle(
        style->visitedDependentColorApplyingColorFilter(),
        itemBackgroundColor,
        style->fontCascade(),
        element->getAttribute(langAttr),
        style->visibility() == Visibility::Visible,
        style->display() == Style::DisplayType::None,
        true,
        style->writingMode().bidiDirection(),
        isOverride(style->unicodeBidi()),
        itemHasCustomBackgroundColor ? PopupMenuStyle::CustomBackgroundColor : PopupMenuStyle::DefaultBackgroundColor
    );
}

PopupMenuStyle HTMLSelectElement::menuStyle() const
{
    CheckedPtr renderer = this->renderer();
    ASSERT(renderer);
    if (!renderer) {
        // Fallback with minimal valid style - this shouldn't normally happen
        // since showPopup() requires a renderer
        auto defaultStyle = Style::ComputedStyle::createPtr();
        return PopupMenuStyle(
            Color::black,
            Color::white,
            defaultStyle->fontCascade(),
            nullString(),
            true,
            false,
            false,
            TextDirection::LTR,
            false
        );
    }

    CheckedRef outerStyle = renderer->style();
    auto bounds = renderer->absoluteBoundingBoxRectIgnoringTransforms();
    auto popupSize = RenderTheme::singleton().popupMenuSize(outerStyle, bounds);
    return PopupMenuStyle(
        outerStyle->visitedDependentColorApplyingColorFilter(),
        outerStyle->visitedDependentUsedBackgroundColorApplyingColorFilter(),
        outerStyle->fontCascade(),
        nullString(),
        renderer->usedStyle().visibility() == UsedVisibility::Visible,
        outerStyle->display() == Style::DisplayType::None,
        outerStyle->hasUsedAppearance() && outerStyle->usedAppearance() == StyleAppearance::Menulist,
        outerStyle->writingMode().bidiDirection(),
        isOverride(outerStyle->unicodeBidi()),
        PopupMenuStyle::DefaultBackgroundColor,
        PopupMenuStyle::SelectPopup,
        popupSize
    );
}

int HTMLSelectElement::listSize() const
{
    return listItems().size();
}

void HTMLSelectElement::popupDidHide()
{
#if !PLATFORM(IOS_FAMILY)
    setPopupIsVisible(false);
#endif
}

#if PLATFORM(WPE)
void HTMLSelectElement::showFallbackPopupMenu()
{
    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    RefPtr frame = document().frame();
    if (!frame)
        return;

    RefPtr frameView = frame->view();
    if (!frameView)
        return;

    m_popup = FallbackPopupMenu::create(*this);

    FloatPoint absTopLeft = renderer->localToAbsolute(FloatPoint(), MapCoordinatesMode::UseTransforms);
    IntRect absBounds = renderer->absoluteBoundingBoxRectIgnoringTransforms();
    absBounds.setLocation(roundedIntPoint(absTopLeft));
    protect(m_popup)->show(absBounds, *frameView, optionToListIndex(selectedIndex()));
}
#endif

bool HTMLSelectElement::itemIsSeparator(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    return listIndex < listItems.size() && listItems[listIndex]->hasTagName(hrTag);
}

bool HTMLSelectElement::itemIsLabel(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    return listIndex < listItems.size() && is<HTMLOptGroupElement>(*listItems[listIndex]);
}

bool HTMLSelectElement::itemIsSelected(unsigned listIndex) const
{
    const auto& listItems = this->listItems();
    if (listIndex >= listItems.size())
        return false;
    RefPtr option = dynamicDowncast<HTMLOptionElement>(listItems[listIndex].get());
    return option && option->selected();
}

#if !PLATFORM(COCOA)
void HTMLSelectElement::setTextFromItem(unsigned listIndex)
{
    updateButtonText(nullptr, listToOptionIndex(listIndex));
}
#endif

#if PLATFORM(WIN)
int HTMLSelectElement::clientInsetLeft() const
{
    return 0;
}

int HTMLSelectElement::clientInsetRight() const
{
    return 0;
}

LayoutUnit HTMLSelectElement::clientPaddingLeft() const
{
    CheckedPtr renderer = dynamicDowncast<RenderMenuList>(this->renderer());
    return renderer ? renderer->clientPaddingLeft() : 0_lu;
}

LayoutUnit HTMLSelectElement::clientPaddingRight() const
{
    CheckedPtr renderer = dynamicDowncast<RenderMenuList>(this->renderer());
    return renderer ? renderer->clientPaddingRight() : 0_lu;
}

FontSelector* HTMLSelectElement::fontSelector() const
{
    return &protect(document())->fontSelector();
}

HostWindow* HTMLSelectElement::hostWindow() const
{
    if (renderer() && usesMenuList())
        return renderer()->hostWindow();
    return nullptr;
}
#endif

void HTMLSelectElement::didUpdateActiveOption(int optionIndex)
{
    if (!AXObjectCache::accessibilityEnabled())
        return;

    CheckedPtr axCache = protect(document())->existingAXObjectCache();
    if (!axCache)
        return;

    if (m_lastActiveIndex == optionIndex)
        return;
    m_lastActiveIndex = optionIndex;

    int listIndex = optionToListIndex(optionIndex);
    if (listIndex < 0 || listIndex >= static_cast<int>(listItems().size()))
        return;

    if (renderer())
        axCache->onSelectedOptionChanged(*this, optionIndex);
}

bool HTMLSelectElement::shouldCloneOptionsToSelectedContent() const
{
    return m_multiple || (document().settings().htmlEnhancedSelectMultipleAndListBoxEnabled() && document().settings().htmlEnhancedSelectAlwaysCloneOptionsIntoSelectedContent());
}

} // namespace WebCore
