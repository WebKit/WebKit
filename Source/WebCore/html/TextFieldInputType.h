/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2018 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "AutoFillButtonElement.h"
#include "DataListButtonElement.h"
#include "DataListSuggestionPicker.h"
#include "DataListSuggestionsClient.h"
#include "InputType.h"
#include "SpinButtonElement.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class DOMFormData;
class TextControlInnerTextElement;

// The class represents types of which UI contain text fields.
// It supports not only the types for BaseTextInputType but also type=number.
class TextFieldInputType : public InputType, protected SpinButtonOwner, protected AutoFillButtonElement::AutoFillButtonOwner
    , protected DataListSuggestionsClient, protected DataListButtonElement::DataListButtonOwner
{
    WTF_MAKE_TZONE_ALLOCATED(TextFieldInputType);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(TextFieldInputType);
public:
    bool valueMissing(StringView) const final;

    void ref() const override { InputType::ref(); }
    void deref() const override { InputType::deref(); }

protected:
    explicit TextFieldInputType(Type, HTMLInputElement&);
    virtual ~TextFieldInputType();
    ShouldCallBaseEventHandler handleKeydownEvent(KeyboardEvent&) override;
    void handleKeydownEventForSpinButton(KeyboardEvent&);
    void handleClickEvent(MouseEvent&) final;

    NODELETE HTMLElement* containerElement() const final;
    NODELETE HTMLElement* innerBlockElement() const final;
    RefPtr<TextControlInnerTextElement> innerTextElement() const final;
    NODELETE HTMLElement* innerSpinButtonElement() const final;
    NODELETE HTMLElement* autoFillButtonElement() const final;
    NODELETE HTMLElement* dataListButtonElement() const final;

    virtual bool needsContainer() const { return false; }
    void createShadowSubtree() override;
    void removeShadowSubtree() override;
    void attributeChanged(const QualifiedName&) override;
    void disabledStateChanged() final;
    void readOnlyStateChanged() final;
    bool supportsReadOnly() const final { return true; }
    void handleFocusEvent(Node* oldFocusedNode, FocusDirection) final;
    void handleBlurEvent() final;
    void setValue(const String&, bool valueChanged, TextFieldEventBehavior, TextControlSetValueSelection) override;
    void updateInnerTextValue() final;
    ValueOrReference<String> sanitizeValue(const String& value LIFETIME_BOUND) const override;

    virtual String convertFromVisibleValue(const String&) const;
    virtual void didSetValueByUserEdit();

private:
    bool isKeyboardFocusable(const FocusEventData&) const final;
    bool isMouseFocusable() const final;
    bool isEmptyValue() const final;
    void handleBeforeTextInsertedEvent(BeforeTextInsertedEvent&) override;
    void forwardEvent(Event&) final;
    bool shouldSubmitImplicitly(Event&) final;
    RenderPtr<RenderElement> createInputRenderer(UniqueRef<Style::ComputedStyle>&&) override;
    bool shouldUseInputMethod() const override { return true; }
    bool shouldRespectListAttribute() override;
    NODELETE HTMLElement* placeholderElement() const final;
    void updatePlaceholderText() final;
    bool appendFormData(DOMFormData&) const final;
    void subtreeHasChanged() final;
    void capsLockStateMayHaveChanged() final;
    void updateAutoFillButton() final;
    void elementDidBlur() final;

    // SpinButtonOwner functions.
    void focusAndSelectSpinButtonOwner() final;
    bool shouldSpinButtonRespondToMouseEvents() const final;
    void spinButtonStepDown() final;
    void spinButtonStepUp() final;

    // AutoFillButtonElement::AutoFillButtonOwner
    void autoFillButtonElementWasClicked() final;

    bool shouldHaveSpinButton() const;
    bool shouldHaveCapsLockIndicator() const;
    bool shouldDrawCapsLockIndicator() const;
    bool shouldDrawAutoFillButton() const;

    enum class PreserveSelectionRange : bool { No, Yes };
    void createContainer(PreserveSelectionRange = PreserveSelectionRange::Yes);
    void createAutoFillButton(AutoFillButtonType);

    void createDataListDropdownIndicator();
    bool isPresentingAttachedView() const final { return m_popupIsVisible; }
    void setPopupIsVisible(bool);
    bool isFocusingWithDataListDropdown() const final { return m_isFocusingWithDataListDropdown; }
    void dataListMayHaveChanged() final;
    void displaySuggestions(DataListSuggestionActivationType);
    void closeSuggestions();

    void showPicker() override;

    // DataListSuggestionsClient
    IntRect elementRectInMainFrameViewCoordinates() const final;
    Vector<DataListSuggestion> suggestions() final;
    std::optional<FrameIdentifier> rootFrameID() const final;
    void didSelectDataListOption(const String&) final;
    void didCloseSuggestions() final;

    void dataListButtonElementWasClicked() final;
    bool m_isFocusingWithDataListDropdown { false };
    bool m_popupIsVisible { false };
    // Parts of the host's user agent shadow tree, which the host keeps alive; weak with GC nodes (an InputType is
    // owned by its element, so a pin here would keep the element alive forever; phase3-spec §8.1).
    WeakPtr<DataListButtonElement, WeakPtrImplWithEventTargetData> m_dataListDropdownIndicator;

    std::pair<String, Vector<DataListSuggestion>> m_cachedSuggestions;
    RefPtr<DataListSuggestionPicker> m_suggestionPicker;

    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_container;
    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_innerBlock;
    WeakPtr<TextControlInnerTextElement, WeakPtrImplWithEventTargetData> m_innerText;
    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_placeholder;
    WeakPtr<SpinButtonElement, WeakPtrImplWithEventTargetData> m_innerSpinButton;
    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_capsLockIndicator;
    WeakPtr<AutoFillButtonElement, WeakPtrImplWithEventTargetData> m_autoFillButton;
};

} // namespace WebCore
