/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *           (C) 2006 Alexey Proskuryakov (ap@nypop.com)
 * Copyright (C) 2007 Samuel Weinig (sam@webkit.org)
 * Copyright (C) 2010-2021 Google Inc. All rights reserved.
 * Copyright (C) 2008 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2012 Samsung Electronics. All rights reserved.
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
#include "HTMLInputElement.h"

#include "AXObjectCache.h"
#include "BeforeTextInsertedEvent.h"
#include "CSSGradientValue.h"
#include "CSSPropertyNames.h"
#include "CSSValuePool.h"
#include "CheckboxInputType.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ColorInputType.h"
#include "ContainerNodeInlines.h"
#include "DateComponents.h"
#include "DateTimeChooser.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "EventNames.h"
#include "FileChooser.h"
#include "FileInputType.h"
#include "FileList.h"
#include "FormController.h"
#include "FrameSelection.h"
#include "HTMLDataListElement.h"
#include "HTMLFormElement.h"
#include "HTMLImageLoader.h"
#include "HTMLInputElementInlines.h"
#include "HTMLOptionElement.h"
#include "HTMLParserIdioms.h"
#include "IdTargetObserver.h"
#include "KeyboardEvent.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "MouseEvent.h"
#include "NodeName.h"
#include "NodeRenderStyle.h"
#include "Page.h"
#include "PseudoClassChangeInvalidation.h"
#include "RadioInputType.h"
#include "RenderObjectInlines.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "ResourceLoadObserver.h"
#include "ScopedEventQueue.h"
#include "SearchInputType.h"
#include "Settings.h"
#include "StepRange.h"
#include "StyleAppearance.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleGradientImage.h"
#include "TaskSource.h"
#include "TextControlInnerElements.h"
#include "TextInputType.h"
#include "TreeScopeInlines.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <wtf/Language.h>
#include <wtf/MathExtras.h>
#include <wtf/Ref.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>

#if ENABLE(TOUCH_EVENTS)
#include "TouchEvent.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(HTMLInputElement);

using namespace CSS::Literals;
using namespace HTMLNames;

class ListAttributeTargetObserver final : public IdTargetObserver {
    WTF_MAKE_TZONE_ALLOCATED(ListAttributeTargetObserver);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ListAttributeTargetObserver);
public:
    ListAttributeTargetObserver(const AtomString& id, HTMLInputElement&);

    void idTargetChanged(Element&) override;

private:
    WeakPtr<HTMLInputElement, WeakPtrImplWithEventTargetData> m_element;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(ListAttributeTargetObserver);

static constexpr int maxSavedResults = 256;

HTMLInputElement::HTMLInputElement(const QualifiedName& tagName, Document& document, CreationType creationType)
    : HTMLTextFormControlElement(tagName, document)
    , m_parsingInProgress(creationType == CreationType::ByParser)
    // m_inputType is lazily created when constructed by the parser to avoid constructing unnecessarily a text inputType,
    // just to destroy them when the |type| attribute gets set by the parser to something else than 'text'.
    , m_inputType(creationType != CreationType::Normal ? nullptr : RefPtr { TextInputType::create(*this) })
{
    ASSERT(hasTagName(inputTag));
}

Ref<HTMLInputElement> HTMLInputElement::create(const QualifiedName& tagName, Document& document, bool createdByParser)
{
    return adoptRef(*new HTMLInputElement(tagName, document, createdByParser ? CreationType::ByParser : CreationType::Normal));
}

Ref<Element> HTMLInputElement::cloneElementWithoutAttributesAndChildren(Document& document, CustomElementRegistry*) const
{
    return adoptRef(*new HTMLInputElement(tagQName(), document, CreationType::ByCloning));
}

HTMLImageLoader& HTMLInputElement::ensureImageLoader()
{
    if (!m_imageLoader)
        lazyInitialize(m_imageLoader, makeUniqueWithoutRefCountedCheck<HTMLImageLoader>(*this));
    return *m_imageLoader;
}

HTMLInputElement::~HTMLInputElement()
{
    // Need to remove form association while this is still an HTMLInputElement
    // so that virtual functions are called correctly.
    setForm(nullptr);

    // This is needed for a radio button that was not in a form, and also for
    // a radio button that was in a form. The call to setForm(nullptr) above
    // actually adds the button to the document groups in the latter case.
    // That is inelegant, but harmless since we remove it here.
    if (m_inputType && isRadioButton())
        protect(treeScope())->radioButtonGroups().removeButton(*this);

#if ENABLE(TOUCH_EVENTS)
    if (m_hasTouchEventHandler) {
#if ENABLE(IOS_TOUCH_EVENTS)
        document().removeTouchEventHandler(*this);
#else
        document().didRemoveEventTargetNode(*this);
#endif
    }
#endif
}

const AtomString& HTMLInputElement::name() const
{
    return m_name.isNull() ? emptyAtom() : m_name;
}

Vector<FileChooserFileInfo> HTMLInputElement::filesFromFileInputFormControlState(const FormControlState& state)
{
    auto [files, _] = FileInputType::filesFromFormControlState(state);
    return files;
}

HTMLElement* HTMLInputElement::containerElement() const
{
    return protect(m_inputType)->containerElement();
}

RefPtr<TextControlInnerTextElement> HTMLInputElement::innerTextElement() const
{
    return protect(m_inputType)->innerTextElement();
}

RefPtr<TextControlInnerTextElement> HTMLInputElement::innerTextElementCreatingShadowSubtreeIfNeeded()
{
    return protect(m_inputType)->innerTextElementCreatingShadowSubtreeIfNeeded();
}

HTMLElement* HTMLInputElement::innerBlockElement() const
{
    return protect(m_inputType)->innerBlockElement();
}

HTMLElement* HTMLInputElement::innerSpinButtonElement() const
{
    return protect(m_inputType)->innerSpinButtonElement();
}

HTMLElement* HTMLInputElement::autoFillButtonElement() const
{
    return protect(m_inputType)->autoFillButtonElement();
}

HTMLElement* HTMLInputElement::resultsButtonElement() const
{
    return protect(m_inputType)->resultsButtonElement();
}

HTMLElement* HTMLInputElement::cancelButtonElement() const
{
    return protect(m_inputType)->cancelButtonElement();
}

HTMLElement* HTMLInputElement::sliderThumbElement() const
{
    return protect(m_inputType)->sliderThumbElement();
}

HTMLElement* HTMLInputElement::sliderTrackElement() const
{
    return protect(m_inputType)->sliderTrackElement();
}

HTMLElement* HTMLInputElement::placeholderElement() const
{
    return m_inputType->placeholderElement();
}

HTMLElement* HTMLInputElement::dataListButtonElement() const
{
    return protect(m_inputType)->dataListButtonElement();
}

bool HTMLInputElement::shouldAutocomplete() const
{
    if (m_autocomplete != Uninitialized)
        return m_autocomplete == On;
    return HTMLTextFormControlElement::shouldAutocomplete();
}

bool HTMLInputElement::isValidValue(StringView value) const
{
    if (!protect(m_inputType)->isValidValue(value))
        return false;

    return !tooShort(value, IgnoreDirtyFlag) && !tooLong(value, IgnoreDirtyFlag);
}

bool HTMLInputElement::tooShort() const
{
    return tooShort(value().get(), CheckDirtyFlag);
}

bool HTMLInputElement::tooLong() const
{
    return tooLong(value().get(), CheckDirtyFlag);
}

bool HTMLInputElement::typeMismatch() const
{
    return protect(m_inputType)->typeMismatch();
}

bool HTMLInputElement::valueMissing() const
{
    return protect(m_inputType)->valueMissing(value());
}

bool HTMLInputElement::hasBadInput() const
{
    return protect(m_inputType)->hasBadInput();
}

bool HTMLInputElement::patternMismatch() const
{
    return protect(m_inputType)->patternMismatch(value());
}

bool HTMLInputElement::tooShort(StringView value, NeedsToCheckDirtyFlag check) const
{
    if (!supportsMinLength())
        return false;

    int min = minLength();
    if (min <= 0)
        return false;

    if (check == CheckDirtyFlag) {
        // Return false for the default value or a value set by a script even if
        // it is shorter than minLength.
        if (!hasDirtyValue() || !m_wasModifiedByUser)
            return false;
    }

    // The empty string is excluded from tooShort validation.
    if (value.isEmpty())
        return false;

    return value.length() < static_cast<unsigned>(min);
}

bool HTMLInputElement::tooLong(StringView value, NeedsToCheckDirtyFlag check) const
{
    if (!supportsMaxLength())
        return false;
    unsigned max = effectiveMaxLength();
    if (check == CheckDirtyFlag) {
        // Return false for the default value or a value set by a script even if
        // it is longer than maxLength.
        if (!hasDirtyValue() || !m_wasModifiedByUser)
            return false;
    }
    return value.length() > max;
}

bool HTMLInputElement::rangeUnderflow() const
{
    return protect(m_inputType)->rangeUnderflow(value());
}

bool HTMLInputElement::rangeOverflow() const
{
    return protect(m_inputType)->rangeOverflow(value());
}

String HTMLInputElement::validationMessage() const
{
    if (!willValidate())
        return String();

    if (customError())
        return customValidationMessage();

    return protect(m_inputType)->validationMessage();
}

double HTMLInputElement::minimum() const
{
    return protect(m_inputType)->minimum();
}

double HTMLInputElement::maximum() const
{
    return protect(m_inputType)->maximum();
}

bool HTMLInputElement::stepMismatch() const
{
    return protect(m_inputType)->stepMismatch(value());
}

bool HTMLInputElement::computeValidity() const
{
    auto value = this->value();
    bool someError = protect(m_inputType)->isInvalid(value) || tooShort(value.get(), CheckDirtyFlag) || tooLong(value.get(), CheckDirtyFlag) || customError();
    return !someError;
}

bool HTMLInputElement::getAllowedValueStep(Decimal* step) const
{
    return protect(m_inputType)->getAllowedValueStep(step);
}

StepRange HTMLInputElement::createStepRange(AnyStepHandling anyStepHandling) const
{
    return protect(m_inputType)->createStepRange(anyStepHandling);
}

std::optional<Decimal> HTMLInputElement::findClosestTickMarkValue(const Decimal& value)
{
    return protect(m_inputType)->findClosestTickMarkValue(value);
}

std::optional<double> HTMLInputElement::listOptionValueAsDouble(const HTMLOptionElement& optionElement)
{
    auto optionValue = optionElement.value();
    if (!isValidValue(optionValue))
        return std::nullopt;

    return parseToDoubleForNumberType(sanitizeValue(optionValue).get());
}

ExceptionOr<void> HTMLInputElement::stepUp(int n)
{
    return protect(m_inputType)->stepUp(n);
}

ExceptionOr<void> HTMLInputElement::stepDown(int n)
{
    return protect(m_inputType)->stepUp(-n);
}

void HTMLInputElement::blur()
{
    protect(m_inputType)->blur();
}

void HTMLInputElement::defaultBlur()
{
    HTMLTextFormControlElement::blur();
}

bool HTMLInputElement::hasCustomFocusLogic() const
{
    return m_inputType->hasCustomFocusLogic();
}

int HTMLInputElement::defaultTabIndex() const
{
    return 0;
}

bool HTMLInputElement::isKeyboardFocusable(const FocusEventData& focusEventData) const
{
    return protect(m_inputType)->isKeyboardFocusable(focusEventData);
}

bool HTMLInputElement::isMouseFocusable() const
{
    return protect(m_inputType)->isMouseFocusable();
}

bool HTMLInputElement::isInteractiveContent() const
{
    return m_inputType->isInteractiveContent();
}

bool HTMLInputElement::isTextFormControlFocusable() const
{
    return HTMLTextFormControlElement::isFocusable();
}

bool HTMLInputElement::isTextFormControlKeyboardFocusable(const FocusEventData& focusEventData) const
{
    return HTMLTextFormControlElement::isKeyboardFocusable(focusEventData);
}

bool HTMLInputElement::isTextFormControlMouseFocusable() const
{
    return HTMLTextFormControlElement::isMouseFocusable();
}

void HTMLInputElement::updateFocusAppearance(SelectionRestorationMode restorationMode, SelectionRevealMode revealMode)
{
    if (isTextField()) {
        if (restorationMode == SelectionRestorationMode::RestoreOrSelectAll && hasCachedSelection())
            restoreCachedSelection(revealMode);
        else
            setDefaultSelectionAfterFocus(restorationMode, revealMode);
    } else
        HTMLTextFormControlElement::updateFocusAppearance(restorationMode, revealMode);
}

void HTMLInputElement::setDefaultSelectionAfterFocus(SelectionRestorationMode restorationMode, SelectionRevealMode revealMode)
{
    ASSERT(isTextField());
    unsigned start = 0;
    auto direction = SelectionHasNoDirection;
    RefPtr frame = document().frame();
    if (frame && frame->editor().behavior().shouldMoveSelectionToEndWhenFocusingTextInput()) {
        start = std::numeric_limits<unsigned>::max();
        direction = SelectionHasForwardDirection;
    }
    unsigned end = restorationMode == SelectionRestorationMode::PlaceCaretAtStart ? start : std::numeric_limits<unsigned>::max();
    setSelectionRange(start, end, direction, revealMode, Element::defaultFocusTextStateChangeIntent());
}

void HTMLInputElement::endEditing()
{
    if (!isTextField())
        return;

    if (RefPtr frame = document().frame())
        protect(frame->editor())->textFieldDidEndEditing(*this);
}

bool HTMLInputElement::shouldUseInputMethod()
{
    return m_inputType->shouldUseInputMethod();
}

void HTMLInputElement::handleFocusEvent(Node* oldFocusedNode, FocusDirection direction)
{
    protect(m_inputType)->handleFocusEvent(oldFocusedNode, direction);

    invalidateStyleOnFocusChangeIfNeeded();
    invalidateScreenCaptureProtectionOnFocusChangeIfNeeded();
}

void HTMLInputElement::handleBlurEvent()
{
    protect(m_inputType)->handleBlurEvent();

    invalidateStyleOnFocusChangeIfNeeded();
    invalidateScreenCaptureProtectionOnFocusChangeIfNeeded();
}

bool HTMLInputElement::isScreenCaptureProtectionEnabled() const
{
    return m_hasEverBeenPasswordField && document().settings().passwordFieldScreenCaptureProtectionEnabled();
}

bool HTMLInputElement::requiresLayerForScreenCaptureProtection() const
{
    return isScreenCaptureProtectionEnabled() && (focused() || !valueWithoutScriptTrackingPrivacyProtection()->isEmpty());
}

bool HTMLInputElement::shouldHideFromScreenCapture() const
{
    return isScreenCaptureProtectionEnabled() && !valueWithoutScriptTrackingPrivacyProtection()->isEmpty();
}

void HTMLInputElement::updateScreenCaptureProtectionIfNeeded()
{
    bool shouldHide = shouldHideFromScreenCapture();
    if (shouldHide == m_isHiddenFromScreenCapture)
        return;

    m_isHiddenFromScreenCapture = shouldHide;
    invalidateScreenCaptureProtection();
}

void HTMLInputElement::invalidateScreenCaptureProtectionOnFocusChangeIfNeeded()
{
    if (isScreenCaptureProtectionEnabled() && valueWithoutScriptTrackingPrivacyProtection()->isEmpty())
        invalidateScreenCaptureProtection();
}

void HTMLInputElement::invalidateScreenCaptureProtection()
{
    if (RefPtr innerText = innerTextElement())
        innerText->invalidateStyleAndLayerComposition();
}

void HTMLInputElement::resignStrongPasswordAppearance()
{
    if (!hasAutofillStrongPasswordButton())
        return;
    setAutofilled(false);
    setAutofilledAndViewable(false);
    setAutofillButtonType(AutoFillButtonType::None);
    if (RefPtr page = document().page())
        page->chrome().client().inputElementDidResignStrongPasswordAppearance(*this);
}

void HTMLInputElement::updateType(const AtomString& typeAttributeValue)
{
    ASSERT(m_inputType);
    auto newType = InputType::createIfDifferent(*this, typeAttributeValue, m_inputType.get());
    m_hasType = true;
    if (!newType)
        return;
    ASSERT(m_inputType->type() != newType->type());

    Style::PseudoClassChangeInvalidation typeChangeInvalidation(*this, {
        CSSSelector::PseudoClass::Default,
        CSSSelector::PseudoClass::PlaceholderShown,
        CSSSelector::PseudoClass::Required,
        CSSSelector::PseudoClass::Optional,
        CSSSelector::PseudoClass::ReadWrite,
        CSSSelector::PseudoClass::ReadOnly,
        CSSSelector::PseudoClass::Checked,
        CSSSelector::PseudoClass::Indeterminate,
        CSSSelector::PseudoClass::InRange,
        CSSSelector::PseudoClass::OutOfRange,
        CSSSelector::PseudoClass::Valid,
        CSSSelector::PseudoClass::Invalid,
        CSSSelector::PseudoClass::UserValid,
        CSSSelector::PseudoClass::UserInvalid,
    }, Style::PseudoClassChangeInvalidation::AnyValue);

    removeFromRadioButtonGroup();
    resignStrongPasswordAppearance();

    bool didSupportReadOnly = m_inputType->supportsReadOnly();
    bool willSupportReadOnly = newType->supportsReadOnly();

    bool didStoreValue = m_inputType->storesValueSeparateFromAttribute();
    bool willStoreValue = newType->storesValueSeparateFromAttribute();
    bool neededSuspensionCallback = needsSuspensionCallback();
    bool didRespectHeightAndWidth = m_inputType->shouldRespectHeightAndWidthAttributes();
    bool wasSuccessfulSubmitButtonCandidate = m_inputType->canBeSuccessfulSubmitButton();

    if (didStoreValue && !willStoreValue) {
        if (auto dirtyValue = std::exchange(m_valueIfDirty, { }); !dirtyValue.isEmpty())
            setAttributeWithoutSynchronization(valueAttr, AtomString { WTF::move(dirtyValue) });
    }

    protect(m_inputType)->removeShadowSubtree();
    m_inputType->detachFromElement();
    auto oldType = m_inputType->type();

    bool didDirAutoUseValue = m_inputType->dirAutoUsesValue();
    bool previouslySelectable = m_inputType->supportsSelectionAPI();

    m_inputType = WTF::move(newType);
    if (!didStoreValue && willStoreValue)
        m_valueIfDirty = sanitizeValue(attributeWithoutSynchronization(valueAttr));
    else
        updateValueIfNeeded();
    protect(m_inputType)->createShadowSubtreeIfNeeded();

    // https://html.spec.whatwg.org/multipage/dom.html#auto-directionality
    if (oldType == InputType::Type::Telephone || m_inputType->type() == InputType::Type::Telephone || (hasAutoTextDirectionState() && didDirAutoUseValue != m_inputType->dirAutoUsesValue()))
        updateEffectiveTextDirection();

    if (didSupportReadOnly != willSupportReadOnly && hasAttributeWithoutSynchronization(readonlyAttr)) [[unlikely]]
        readOnlyStateChanged();

    updateWillValidateAndValidity();

    setFormControlValueMatchesRenderer(false);
    protect(m_inputType)->updateInnerTextValue();

    m_wasModifiedByUser = false;

    if (neededSuspensionCallback)
        unregisterForSuspensionCallbackIfNeeded();
    else
        registerForSuspensionCallbackIfNeeded();

    if (didRespectHeightAndWidth != m_inputType->shouldRespectHeightAndWidthAttributes()) {
        ASSERT(elementData());
        // FIXME: We don't have the old attribute values so we pretend that we didn't have the old values.
        if (const Attribute* height = findAttributeByName(heightAttr))
            attributeChanged(heightAttr, nullAtom(), height->value());
        if (const Attribute* width = findAttributeByName(widthAttr))
            attributeChanged(widthAttr, nullAtom(), width->value());
        if (const Attribute* align = findAttributeByName(alignAttr))
            attributeChanged(alignAttr, nullAtom(), align->value());
    }

    if (RefPtr form = this->form(); form && wasSuccessfulSubmitButtonCandidate != m_inputType->canBeSuccessfulSubmitButton())
        form->resetDefaultButton();

    runPostTypeUpdateTasks();

    // https://html.spec.whatwg.org/multipage/input.html#input-type-change
    // 8. Let nowSelectable be true if setRangeText() now applies to the element, and false otherwise.
    bool nowSelectable = m_inputType->supportsSelectionAPI();
    // 9. If previouslySelectable is false and nowSelectable is true, set the element's text entry cursor position to the beginning of the text control, and set its selection direction to "none".
    if (!previouslySelectable && nowSelectable) {
        // https://html.spec.whatwg.org/multipage/form-control-infrastructure.html#set-the-selection-direction
        cacheSelection(0, 0, normalizeSelectionDirection(SelectionHasNoDirection));
    }

    updateValidity();
    updatePlaceholderVisibility();
    updateScreenCaptureProtectionIfNeeded();
}

inline void HTMLInputElement::runPostTypeUpdateTasks()
{
    ASSERT(m_inputType);
#if ENABLE(TOUCH_EVENTS)
    updateTouchEventHandler();
#endif

    if (isPasswordField())
        m_hasEverBeenPasswordField = true;

    if (renderer())
        invalidateStyleAndRenderersForSubtree();

    if (Ref document = this->document(); document->focusedElement() == this) {
        updateFocusAppearance(SelectionRestorationMode::RestoreOrSelectAll, SelectionRevealMode::Reveal);
#if PLATFORM(GTK) || PLATFORM(WPE)
        if (RefPtr page = document->page())
            page->chrome().client().focusedElementDidChangeType(*this);
#endif
    }

    setChangedSinceLastFormControlChangeEvent(false);

    addToRadioButtonGroup();
}

void HTMLInputElement::subtreeHasChanged()
{
    protect(m_inputType)->subtreeHasChanged();
    // When typing in an input field, childrenChanged is not called, so we need to force the directionality check.
    if (selfOrPrecedingNodesAffectDirAuto())
        updateEffectiveTextDirection();
}

const AtomString& HTMLInputElement::formControlType() const
{
    return protect(m_inputType)->formControlType();
}

bool HTMLInputElement::shouldSaveAndRestoreFormControlState() const
{
    return m_inputType->shouldSaveAndRestoreFormControlState();
}

FormControlState HTMLInputElement::saveFormControlState() const
{
    return protect(m_inputType)->saveFormControlState();
}

void HTMLInputElement::restoreFormControlState(const FormControlState& state)
{
    protect(m_inputType)->restoreFormControlState(state);
    m_stateRestored = true;
}

bool HTMLInputElement::canStartSelection() const
{
    if (!isTextField())
        return false;
    return HTMLTextFormControlElement::canStartSelection();
}

bool HTMLInputElement::canHaveSelection() const
{
    return isTextField();
}

bool HTMLInputElement::accessKeyAction(bool sendMouseEvents)
{
    return Ref { *m_inputType }->accessKeyAction(sendMouseEvents);
}

bool HTMLInputElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    switch (name.nodeName()) {
    case AttributeNames::vspaceAttr:
    case AttributeNames::hspaceAttr:
    case AttributeNames::widthAttr:
    case AttributeNames::heightAttr:
        return true;
    case AttributeNames::borderAttr:
        return isImageButton();
    default:
        return HTMLTextFormControlElement::hasPresentationalHintsForAttribute(name);
    }
}

void HTMLInputElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    switch (name.nodeName()) {
    case AttributeNames::vspaceAttr:
        if (isImageButton()) {
            addHTMLLengthToStyle(style, CSSPropertyID::MarginTop, value);
            addHTMLLengthToStyle(style, CSSPropertyID::MarginBottom, value);
        }
        break;
    case AttributeNames::hspaceAttr:
        if (isImageButton()) {
            addHTMLLengthToStyle(style, CSSPropertyID::MarginLeft, value);
            addHTMLLengthToStyle(style, CSSPropertyID::MarginRight, value);
        }
        break;
    case AttributeNames::alignAttr:
        if (m_inputType->shouldRespectAlignAttribute())
            applyAlignmentAttributeToStyle(value, style);
        break;
    case AttributeNames::widthAttr:
        if (m_inputType->shouldRespectHeightAndWidthAttributes())
            addHTMLLengthToStyle(style, CSSPropertyID::Width, value);
        if (isImageButton())
            applyAspectRatioFromWidthAndHeightAttributesToStyle(value, attributeWithoutSynchronization(heightAttr), style);
        break;
    case AttributeNames::heightAttr:
        if (m_inputType->shouldRespectHeightAndWidthAttributes())
            addHTMLLengthToStyle(style, CSSPropertyID::Height, value);
        if (isImageButton())
            applyAspectRatioFromWidthAndHeightAttributesToStyle(attributeWithoutSynchronization(widthAttr), value, style);
        break;
    case AttributeNames::borderAttr:
        if (isImageButton())
            applyBorderAttributeToStyle(value, style);
        break;
    default:
        HTMLTextFormControlElement::collectPresentationalHintsForAttribute(name, value, style);
        break;
    }
}

void HTMLInputElement::initializeInputTypeAfterParsingOrCloning()
{
    ASSERT(!m_inputType);

    auto& type = attributeWithoutSynchronization(typeAttr);
    if (type.isNull()) {
        m_inputType = TextInputType::create(*this);
        updateWillValidateAndValidity();
        return;
    }

    m_hasType = true;
    m_inputType = InputType::createIfDifferent(*this, type);
    registerForSuspensionCallbackIfNeeded();
    runPostTypeUpdateTasks();
    updateWillValidateAndValidity();
    updateScreenCaptureProtectionIfNeeded();
}

void HTMLInputElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (oldValue == newValue)
        return;

    ASSERT(m_inputType);
    Ref protectedInputType { *m_inputType };

    HTMLTextFormControlElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    switch (name.nodeName()) {
    case AttributeNames::typeAttr:
        if (attributeModificationReason != AttributeModificationReason::Directly)
            return; // initializeInputTypeAfterParsingOrCloning will take care of this.
        updateType(newValue);
        break;
    case AttributeNames::valueAttr:
        if (attributeModificationReason != AttributeModificationReason::Directly)
            return; // initializeInputTypeAfterParsingOrCloning will take care of this.
        // Changes to the value attribute may change whether or not this element has a default value.
        // If this field is autocomplete=off that might affect the return value of needsSuspensionCallback.
        if (m_autocomplete == Off) {
            unregisterForSuspensionCallbackIfNeeded();
            registerForSuspensionCallbackIfNeeded();
        }
        // We only need to setChanged if the form is looking at the default value right now.
        if (!hasDirtyValue()) {
            updatePlaceholderVisibility();
            invalidateStyleForSubtree();
            invalidateRendererState();
            setFormControlValueMatchesRenderer(false);
            updateScreenCaptureProtectionIfNeeded();
        }
        updateValidity();
        if (selfOrPrecedingNodesAffectDirAuto())
            updateEffectiveTextDirection();
        m_valueAttributeWasUpdatedAfterParsing = !m_parsingInProgress;

        if (CheckedPtr cache = protect(document())->existingAXObjectCache())
            cache->valueChanged(*this);

        break;
    case AttributeNames::nameAttr:
        removeFromRadioButtonGroup();
        m_name = newValue;
        addToRadioButtonGroup();
        break;
    case AttributeNames::checkedAttr:
        setDefaultCheckedState(!newValue.isNull());
        // Another radio button in the same group might be checked by state
        // restore. We shouldn't call setChecked() even if this has the checked
        // attribute. So, delay the setChecked() call until
        // finishParsingChildren() is called if parsing is in progress.
        if ((!m_parsingInProgress || !protect(document())->formController().hasFormStateToRestore()) && !m_dirtyCheckednessFlag) {
            setChecked(!newValue.isNull());
            // setChecked() above sets the dirty checkedness flag so we need to reset it.
            m_dirtyCheckednessFlag = false;
        }
        break;
    case AttributeNames::autocompleteAttr:
        if (equalLettersIgnoringASCIICase(newValue, "off"_s)) {
            m_autocomplete = Off;
            registerForSuspensionCallbackIfNeeded();
        } else {
            bool needsToUnregister = m_autocomplete == Off;

            if (newValue.isEmpty())
                m_autocomplete = Uninitialized;
            else
                m_autocomplete = On;

            if (needsToUnregister)
                unregisterForSuspensionCallbackIfNeeded();
        }
        break;
    case AttributeNames::maxlengthAttr:
        maxLengthAttributeChanged(newValue);
        break;
    case AttributeNames::minlengthAttr:
        minLengthAttributeChanged(newValue);
        break;
    case AttributeNames::sizeAttr: {
        unsigned oldSize = m_size;
        m_size = limitToOnlyHTMLNonNegativeNumbersGreaterThanZero(newValue, defaultSize);
        if (CheckedPtr renderer = this->renderer(); m_size != oldSize && renderer)
            renderer->setNeedsLayoutAndInvalidateContentLogicalWidths();
        break;
    }
    case AttributeNames::resultsAttr:
        if (document().settings().searchInputResultsAttributeEnabled())
            m_maxResults = newValue.isNull() ? -1 : std::min(parseHTMLInteger(newValue).value_or(0), maxSavedResults);
        break;
    case AttributeNames::autosaveAttr:
        invalidateStyleForSubtree();
        break;
    case AttributeNames::maxAttr:
    case AttributeNames::minAttr:
    case AttributeNames::multipleAttr:
    case AttributeNames::patternAttr:
    case AttributeNames::stepAttr:
        updateValidity();
        break;
    case AttributeNames::listAttr: {
        bool hadNonEmptyList = m_hasNonEmptyList;
        m_hasNonEmptyList = !newValue.isEmpty();
        if (!hadNonEmptyList && !m_hasNonEmptyList)
            break;
        resetListAttributeTargetObserver();
        dataListMayHaveChanged();
        invalidateStyleForSubtree();
        break;
    }
    case AttributeNames::switchAttr:
        if (document().settings().switchControlEnabled()) {
            auto hasSwitchAttribute = !newValue.isNull();
            m_hasSwitchAttribute = hasSwitchAttribute;
#if ENABLE(TOUCH_EVENTS)
            updateTouchEventHandler();
#endif
            if (attributeModificationReason != AttributeModificationReason::Directly)
                return; // updateUserAgentShadowTree will take care of this.
            if (isSwitch())
                protect(m_inputType)->createShadowSubtreeIfNeeded();
            else if (isCheckbox())
                protect(m_inputType)->removeShadowSubtree();
            if (renderer())
                invalidateStyleAndRenderersForSubtree();
        }
        break;
    case AttributeNames::alphaAttr:
    case AttributeNames::colorspaceAttr:
        if (isColorControl()) {
            updateValueIfNeeded();
            updateValidity();
        }
        break;
    default:
        break;
    }

    protect(m_inputType)->attributeChanged(name);
}

void HTMLInputElement::disabledStateChanged()
{
    HTMLTextFormControlElement::disabledStateChanged();
    protect(m_inputType)->disabledStateChanged();
}

void HTMLInputElement::readOnlyStateChanged()
{
    HTMLTextFormControlElement::readOnlyStateChanged();
    protect(m_inputType)->readOnlyStateChanged();
}

bool HTMLInputElement::supportsReadOnly() const
{
    return m_inputType->supportsReadOnly();
}

void HTMLInputElement::finishParsingChildren()
{
    m_parsingInProgress = false;
    ASSERT(m_inputType);
    HTMLTextFormControlElement::finishParsingChildren();
    if (!m_stateRestored) {
        if (hasAttributeWithoutSynchronization(checkedAttr))
            setChecked(true);
        m_dirtyCheckednessFlag = false;
    }
}

bool HTMLInputElement::rendererIsNeeded(const Style::ComputedStyle& style)
{
    return m_inputType->rendererIsNeeded() && HTMLTextFormControlElement::rendererIsNeeded(style);
}

bool HTMLInputElement::supportsBaseAppearance(StyleAppearance appearance) const
{
    return appearance == StyleAppearance::Base;
}

RenderPtr<RenderElement> HTMLInputElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    return protect(m_inputType)->createInputRenderer(WTF::move(style));
}

bool HTMLInputElement::isReplaced(const Style::ComputedStyle*) const
{
    return m_inputType && m_inputType->isImageButton();
}

void HTMLInputElement::willAttachRenderers()
{
    if (!m_hasType)
        updateType(attributeWithoutSynchronization(typeAttr));
}

void HTMLInputElement::didAttachRenderers()
{
    HTMLTextFormControlElement::didAttachRenderers();

    protect(m_inputType)->attach();

    if (document().focusedElement() == this) {
        protect(document())->queueTask(TaskSource::UserInteraction, [weakThis = WeakPtr { *this }] {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis || protectedThis->document().focusedElement() != protectedThis)
                return;
            protectedThis->updateFocusAppearance(SelectionRestorationMode::RestoreOrSelectAll, SelectionRevealMode::Reveal);
        });
    }
}

void HTMLInputElement::didDetachRenderers()
{
    setFormControlValueMatchesRenderer(false);
    protect(m_inputType)->detach();
}

String HTMLInputElement::altText() const
{
    // http://www.w3.org/TR/1998/REC-html40-19980424/appendix/notes.html#altgen
    // also heavily discussed by Hixie on bugzilla
    // note this is intentionally different to HTMLImageElement::altText()
    String alt = attributeWithoutSynchronization(altAttr);
    // fall back to title attribute
    if (alt.isNull())
        alt = attributeWithoutSynchronization(titleAttr);
    if (alt.isNull())
        alt = attributeWithoutSynchronization(valueAttr);
    if (alt.isNull())
        alt = inputElementAltText();
    return alt;
}

bool HTMLInputElement::isSuccessfulSubmitButton() const
{
    // HTML spec says that buttons must have names to be considered successful.
    // However, other browsers do not impose this constraint. So we do not.
    return m_inputType->canBeSuccessfulSubmitButton();
}

bool HTMLInputElement::matchesDefaultPseudoClass() const
{
    ASSERT(m_inputType);
    if (m_inputType->canBeSuccessfulSubmitButton())
        return !isDisabledFormControl() && form() && protect(form())->defaultButton() == this;
    return m_inputType->isCheckable() && m_isDefaultChecked;
}

bool HTMLInputElement::isActivatedSubmit() const
{
    return m_isActivatedSubmit;
}

void HTMLInputElement::setActivatedSubmit(bool flag)
{
    m_isActivatedSubmit = flag;
}

bool HTMLInputElement::appendFormData(DOMFormData& formData)
{
    Ref protectedInputType { *m_inputType };
    return protectedInputType->isFormDataAppendable() && protectedInputType->appendFormData(formData);
}

void HTMLInputElement::reset()
{
    if (m_inputType->storesValueSeparateFromAttribute()) {
        setValue({ });
        updateValidity();
    }

    setInteractedWithSinceLastFormSubmitEvent(false);
    setAutofilled(false);
    setAutofilledAndViewable(false);
    setAutofilledAndObscured(false);
    setAutofillButtonType(AutoFillButtonType::None);
    setChecked(hasAttributeWithoutSynchronization(checkedAttr));
    m_dirtyCheckednessFlag = false;
}

bool HTMLInputElement::isTextField() const
{
    return m_inputType->isTextField();
}

bool HTMLInputElement::isTextType() const
{
    return m_inputType->isTextType();
}

bool HTMLInputElement::supportsWritingSuggestions() const
{
    static constexpr OptionSet<InputType::Type> allowedTypes = {
        InputType::Type::Text,
        InputType::Type::Search,
        InputType::Type::URL,
        InputType::Type::Email,
    };

    return allowedTypes.contains(m_inputType->type());
}

void HTMLInputElement::setDefaultCheckedState(bool isDefaultChecked)
{
    if (m_isDefaultChecked == isDefaultChecked)
        return;

    std::optional<Style::PseudoClassChangeInvalidation> defaultInvalidation;
    if (m_inputType->isCheckable())
        defaultInvalidation.emplace(*this, CSSSelector::PseudoClass::Default, isDefaultChecked);
    m_isDefaultChecked = isDefaultChecked;
}

void HTMLInputElement::setChecked(bool isChecked, WasSetByJavaScript wasCheckedByJavaScript)
{
    m_dirtyCheckednessFlag = true;
    if (checked() == isChecked)
        return;

    protect(m_inputType)->willUpdateCheckedness(isChecked, wasCheckedByJavaScript);

    Style::PseudoClassChangeInvalidation checkedInvalidation(*this, CSSSelector::PseudoClass::Checked, isChecked);

    m_isChecked = isChecked;

    if (auto* buttons = radioButtonGroups())
        buttons->updateCheckedState(*this);
    if (CheckedPtr renderer = this->renderer(); renderer && renderer->style().hasUsedAppearance())
        renderer->repaint();
    updateValidity();

    // Ideally we'd do this from the render tree (matching
    // RenderTextView), but it's not possible to do it at the moment
    // because of the way the code is structured.
    if (CheckedPtr renderer = this->renderer()) {
        if (CheckedPtr cache = protect(renderer->document())->existingAXObjectCache())
            cache->checkedStateChanged(*this);
    }
}

void HTMLInputElement::setIndeterminate(bool newValue)
{
    if (indeterminate() == newValue)
        return;

    Style::PseudoClassChangeInvalidation indeterminateInvalidation(*this, CSSSelector::PseudoClass::Indeterminate, newValue);
    m_isIndeterminate = newValue;

    if (CheckedPtr renderer = this->renderer(); renderer && renderer->style().hasUsedAppearance())
        renderer->repaint();

    if (CheckedPtr cache = protect(document())->existingAXObjectCache())
        cache->valueChanged(*this);
}

bool HTMLInputElement::sizeShouldIncludeDecoration(int& preferredSize) const
{
    return protect(m_inputType)->sizeShouldIncludeDecoration(defaultSize, preferredSize);
}

float HTMLInputElement::decorationWidth(float inputWidth) const
{
    return protect(m_inputType)->decorationWidth(inputWidth);
}

void HTMLInputElement::copyNonAttributePropertiesFromElement(const Element& source)
{
    auto& sourceElement = downcast<HTMLInputElement>(source);

    m_valueIfDirty = sourceElement.m_valueIfDirty;
    m_wasModifiedByUser = sourceElement.m_wasModifiedByUser;
    setChecked(sourceElement.m_isChecked);
    m_isDefaultChecked = sourceElement.m_isDefaultChecked;
    m_dirtyCheckednessFlag = sourceElement.m_dirtyCheckednessFlag;
    m_isIndeterminate = sourceElement.m_isIndeterminate;

    HTMLTextFormControlElement::copyNonAttributePropertiesFromElement(source);

    updateValidity();
    setFormControlValueMatchesRenderer(false);
    if (m_inputType->hasCreatedShadowSubtree())
        protect(m_inputType)->updateInnerTextValue();
    updateScreenCaptureProtectionIfNeeded();
}

ValueOrReference<String> HTMLInputElement::value() const
{
    if (shouldApplyScriptTrackingPrivacyProtection())
        return protect(m_inputType)->defaultValue();
    return valueWithoutScriptTrackingPrivacyProtection();
}

ValueOrReference<String> HTMLInputElement::valueWithoutScriptTrackingPrivacyProtection() const
{
    if (RefPtr fileInput = dynamicDowncast<FileInputType>(*m_inputType))
        return fileInput->firstElementPathForInputValue();

    if (!m_valueIfDirty.isNull())
        return m_valueIfDirty;

    if (auto& valueString = attributeWithoutSynchronization(valueAttr); !valueString.isNull()) {
        if (auto sanitizedValue = sanitizeValue(valueString); !sanitizedValue->isNull())
            return sanitizedValue;
    }

    return protect(m_inputType)->fallbackValue();
}

String HTMLInputElement::valueWithDefault() const
{
    if (auto value = this->value(); !value->isNull())
        return value;

    return protect(m_inputType)->defaultValue();
}

String HTMLInputElement::buttonLabel() const
{
    if (auto value = valueWithoutScriptTrackingPrivacyProtection(); !value->isNull())
        return value;

    return protect(m_inputType)->defaultValue();
}

ExceptionOr<void> HTMLInputElement::setValue(const String& value, TextFieldEventBehavior eventBehavior, TextControlSetValueSelection selection)
{
    if (isFileUpload() && !value.isEmpty())
        return Exception { ExceptionCode::InvalidStateError };

    Ref protectedThis { *this };
    EventQueueScope scope;
    auto sanitizedValue = sanitizeValue(value);
    bool valueChanged = sanitizedValue != this->value().get();

    setLastChangeWasNotUserEdit();
    setFormControlValueMatchesRenderer(false);
    protect(m_inputType)->setValue(sanitizedValue, valueChanged, eventBehavior, selection);
    if (selfOrPrecedingNodesAffectDirAuto())
        updateEffectiveTextDirection();

    if (valueChanged) {
        updateScreenCaptureProtectionIfNeeded();

        if (eventBehavior == DispatchNoEvent)
            setTextAsOfLastFormControlChangeEvent(String(sanitizedValue));
    }

    bool wasModifiedProgrammatically = eventBehavior == DispatchNoEvent;
    if (wasModifiedProgrammatically) {
        resignStrongPasswordAppearance();

        if (m_isAutoFilledAndObscured)
            setAutofilledAndObscured(false);

        if (valueChanged && value.isEmpty()) {
            if (RefPtr page = document().page())
                page->chrome().client().didProgrammaticallyClearTextFormControl(*this);
        }
    }

    return { };
}

void HTMLInputElement::setValueForUser(const String& value)
{
    setValue(value, DispatchInputAndChangeEvent);
}

void HTMLInputElement::setValueInternal(const String& sanitizedValue, TextFieldEventBehavior eventBehavior)
{
    m_valueIfDirty = sanitizedValue;
    m_wasModifiedByUser = eventBehavior != DispatchNoEvent;
    updateValidity();
}

WallTime HTMLInputElement::valueAsDate() const
{
    return protect(m_inputType)->valueAsDate();
}

ExceptionOr<void> HTMLInputElement::setValueAsDate(WallTime value)
{
    return protect(m_inputType)->setValueAsDate(value);
}

WallTime HTMLInputElement::accessibilityValueAsDate() const
{
    return protect(m_inputType)->accessibilityValueAsDate();
}

double HTMLInputElement::valueAsNumber() const
{
    return protect(m_inputType)->valueAsDouble();
}

ExceptionOr<void> HTMLInputElement::setValueAsNumber(double newValue, TextFieldEventBehavior eventBehavior)
{
    if (std::isinf(newValue))
        return Exception { ExceptionCode::TypeError, "The value provided is infinite."_s };
    return protect(m_inputType)->setValueAsDouble(newValue, eventBehavior);
}

void HTMLInputElement::setValueFromRenderer(const String& value)
{
    // File upload controls will never use this.
    ASSERT(!isFileUpload());

    // Renderer and our event handler are responsible for sanitizing values.
    // Input types that support the selection API do *not* sanitize their
    // user input in order to retain parity between what's in the model and
    // what's on the screen.
    ASSERT(m_inputType->supportsSelectionAPI() || value == sanitizeValue(value) || sanitizeValue(value)->isEmpty());

    // Workaround for bug where trailing \n is included in the result of textContent.
    // The assert macro above may also be simplified by removing the expression
    // that calls isEmpty.
    // http://bugs.webkit.org/show_bug.cgi?id=9661
    m_valueIfDirty = value == "\n"_s ? emptyString() : value;

    setFormControlValueMatchesRenderer(true);
    m_wasModifiedByUser = true;

    // Input event is fired by the Node::defaultEventHandler for editable controls.
    if (!isTextField())
        dispatchInputEvent();

    updateValidity();
    updateScreenCaptureProtectionIfNeeded();

    // We clear certain AutoFill flags here because this catches user edits.
    setAutofilled(false);

    if (!value.isEmpty())
        return;

    if (m_isAutoFilledAndViewable)
        setAutofilledAndViewable(false);

    if (m_isAutoFilledAndObscured)
        setAutofilledAndObscured(false);
}

void HTMLInputElement::willDispatchEvent(Event& event, InputElementClickState& state)
{
    auto& eventNames = WebCore::eventNames();
    if (event.type() == eventNames.textInputEvent && protect(m_inputType)->shouldSubmitImplicitly(event))
        event.stopPropagation();
    if (event.type() == eventNames.clickEvent) {
        auto* mouseEvent = dynamicDowncast<MouseEvent>(event);
        if (mouseEvent && mouseEvent->button() == MouseButton::Left) {
            protect(m_inputType)->willDispatchClick(state);
            state.stateful = true;
        }
    }

    if (event.type() == eventNames.auxclickEvent) {
        auto* mouseEvent = dynamicDowncast<MouseEvent>(event);
        if (mouseEvent && mouseEvent->button() != MouseButton::Left) {
            protect(m_inputType)->willDispatchClick(state);
            state.stateful = true;
        }
    }
}

void HTMLInputElement::didDispatchClickEvent(Event& event, const InputElementClickState& state)
{
    protect(m_inputType)->didDispatchClick(event, state);
}

void HTMLInputElement::didBlur()
{
    protect(m_inputType)->elementDidBlur();
}

void HTMLInputElement::defaultEventHandler(Event& event)
{
    if (auto* mouseEvent = dynamicDowncast<MouseEvent>(event); mouseEvent && mouseEvent->button() == MouseButton::Left) {
        auto eventType = mouseEvent->type();
        if (isAnyClick(*mouseEvent))
            protect(m_inputType)->handleClickEvent(*mouseEvent);
        else if (eventType == eventNames().mousedownEvent)
            protect(m_inputType)->handleMouseDownEvent(*mouseEvent);
        else if (eventType == eventNames().mousemoveEvent)
            protect(m_inputType)->handleMouseMoveEvent(*mouseEvent);
        else if (eventType == eventNames().mouseupEvent)
            protect(m_inputType)->handleMouseUpEvent(*mouseEvent);

        if (mouseEvent->defaultHandled())
            return;
    }

#if ENABLE(TOUCH_EVENTS)
    if (auto* touchEvent = dynamicDowncast<TouchEvent>(event)) {
        protect(m_inputType)->handleTouchEvent(*touchEvent);
        if (event.defaultHandled())
            return;
    }
#endif

    if (auto* keyboardEvent = dynamicDowncast<KeyboardEvent>(event); keyboardEvent && keyboardEvent->type() == eventNames().keydownEvent) {
        auto shouldCallBaseEventHandler = protect(m_inputType)->handleKeydownEvent(*keyboardEvent);
        if (event.defaultHandled() || shouldCallBaseEventHandler == InputType::ShouldCallBaseEventHandler::No)
            return;
    }

    // Call the base event handler before any of our own event handling for almost all events in text fields.
    // Makes editing keyboard handling take precedence over the keydown and keypress handling in this function.
    bool callBaseClassEarly = isTextField() && (event.type() == eventNames().keydownEvent || event.type() == eventNames().keypressEvent);
    if (callBaseClassEarly) {
        HTMLTextFormControlElement::defaultEventHandler(event);
        if (event.defaultHandled())
            return;
    }

    // DOMActivate events cause the input to be "activated" - in the case of image and submit inputs, this means
    // actually submitting the form. For reset inputs, the form is reset. These events are sent when the user clicks
    // on the element, or presses enter while it is the active element. JavaScript code wishing to activate the element
    // must dispatch a DOMActivate event - a click event will not do the job.
    if (event.type() == eventNames().DOMActivateEvent) {
        protect(m_inputType)->handleDOMActivateEvent(event);
        if (form() && m_inputType->type() != InputType::Type::Button)
            return;
        handlePopoverTargetAction(protect(event.target()));
        if (event.defaultHandled())
            return;
    }

    // Use key press event here since sending simulated mouse events
    // on key down blocks the proper sending of the key press event.
    if (auto* keyboardEvent = dynamicDowncast<KeyboardEvent>(event)) {
        if (keyboardEvent->type() == eventNames().keypressEvent) {
            protect(m_inputType)->handleKeypressEvent(*keyboardEvent);
            if (keyboardEvent->defaultHandled())
                return;
        } else if (keyboardEvent->type() == eventNames().keyupEvent) {
            protect(m_inputType)->handleKeyupEvent(*keyboardEvent);
            if (keyboardEvent->defaultHandled())
                return;
        }
    }

    if (protect(m_inputType)->shouldSubmitImplicitly(event)) {
        if (isSearchField())
            addSearchResult();
        // Form submission finishes editing, just as loss of focus does.
        // If there was a change, send the event now.
        if (wasChangedSinceLastFormControlChangeEvent())
            dispatchFormControlChangeEvent();

        // Form may never have been present, or may have been destroyed by code responding to the change event.
        if (RefPtr formElement = form())
            formElement->submitImplicitly(event, canTriggerImplicitSubmission());

        event.setDefaultHandled();
        return;
    }

    if (auto* beforeTextInsertedEvent = dynamicDowncast<BeforeTextInsertedEvent>(event); beforeTextInsertedEvent)
        protect(m_inputType)->handleBeforeTextInsertedEvent(*beforeTextInsertedEvent);

    protect(m_inputType)->forwardEvent(event);

    if (!callBaseClassEarly && !event.defaultHandled())
        HTMLTextFormControlElement::defaultEventHandler(event);
}

bool HTMLInputElement::willRespondToMouseClickEventsWithEditability(Editability editability) const
{
    if (!isDisabledFormControl())
        return true;

    return HTMLTextFormControlElement::willRespondToMouseClickEventsWithEditability(editability);
}

bool HTMLInputElement::hasActivationBehavior() const
{
    return true;
}

bool HTMLInputElement::isURLAttribute(const Attribute& attribute) const
{
    return attribute.name() == srcAttr || attribute.name() == formactionAttr || HTMLTextFormControlElement::isURLAttribute(attribute);
}

ExceptionOr<void> HTMLInputElement::showPicker()
{
    RefPtr frame = document().frame();
    if (!frame)
        return { };

    if (!isMutable())
        return Exception { ExceptionCode::InvalidStateError, "Input showPicker() cannot be used on immutable controls."_s };

    // In cross-origin iframes it should throw a "SecurityError" DOMException except on file and color. In same-origin iframes it should work fine.
    // https://github.com/whatwg/html/issues/6909#issuecomment-917138991
    if (!m_inputType->allowsShowPickerAcrossFrames()) {
        RefPtr localTopFrame = dynamicDowncast<LocalFrame>(frame->tree().top());
        if (!localTopFrame || !protect(protect(frame->document())->securityOrigin())->isSameOriginAs(protect(protect(localTopFrame->document())->securityOrigin())))
            return Exception { ExceptionCode::SecurityError, "Input showPicker() called from cross-origin iframe."_s };
    }

    RefPtr window = frame->window();
    if (!window || !window->consumeTransientActivation())
        return Exception { ExceptionCode::NotAllowedError, "Input showPicker() requires a user gesture."_s };

    protect(m_inputType)->showPicker();
    return { };
}

NODELETE static inline bool isRFC2616TokenCharacter(char16_t ch)
{
    return isASCII(ch) && ch > ' ' && ch != '"' && ch != '(' && ch != ')' && ch != ',' && ch != '/' && (ch < ':' || ch > '@') && (ch < '[' || ch > ']') && ch != '{' && ch != '}' && ch != 0x7f;
}

NODELETE static bool isValidMIMEType(StringView type)
{
    size_t slashPosition = type.find('/');
    if (slashPosition == notFound || !slashPosition || slashPosition == type.length() - 1)
        return false;
    for (size_t i = 0; i < type.length(); ++i) {
        if (!isRFC2616TokenCharacter(type[i]) && i != slashPosition)
            return false;
    }
    return true;
}

NODELETE static bool isValidFileExtension(StringView type)
{
    if (type.length() < 2)
        return false;
    return type[0] == '.';
}

static Vector<String> parseAcceptAttribute(StringView acceptString, bool (*predicate)(StringView))
{
    Vector<String> types;
    if (acceptString.isEmpty())
        return types;

    for (auto splitType : acceptString.split(',')) {
        auto trimmedType = splitType.trim(isASCIIWhitespace<char16_t>);
        if (trimmedType.isEmpty())
            continue;
        if (!predicate(trimmedType))
            continue;
        types.append(trimmedType.convertToASCIILowercase());
    }

    return types;
}

Vector<String> HTMLInputElement::acceptMIMETypes() const
{
    return parseAcceptAttribute(attributeWithoutSynchronization(acceptAttr), isValidMIMEType);
}

Vector<String> HTMLInputElement::acceptFileExtensions() const
{
    return parseAcceptAttribute(attributeWithoutSynchronization(acceptAttr), isValidFileExtension);
}

unsigned HTMLInputElement::effectiveMaxLength() const
{
    // The number -1 represents no maximum at all; conveniently it becomes a super-large value when converted to unsigned.
    return std::min<unsigned>(maxLength(), maxEffectiveLength);
}

bool HTMLInputElement::multiple() const
{
    return hasAttributeWithoutSynchronization(multipleAttr);
}

ExceptionOr<void> HTMLInputElement::setSize(unsigned size)
{
    if (!size)
        return Exception { ExceptionCode::IndexSizeError };
    setUnsignedIntegralAttribute(sizeAttr, limitToOnlyHTMLNonNegativeNumbersGreaterThanZero(size, defaultSize));
    return { };
}

void HTMLInputElement::logUserInteraction()
{
    if (!document().frame() || !document().frame()->localMainFrame())
        return;
    if (RefPtr mainFrameDocument = document().frame()->localMainFrame()->document())
        ResourceLoadObserver::singleton().logUserInteractionWithReducedTimeResolution(*mainFrameDocument);
}

void HTMLInputElement::setAutofilled(bool autoFilled)
{
    if (autoFilled == m_isAutoFilled)
        return;

    if (autoFilled) {
        logUserInteraction();
        didCompleteAutofill();
    }

    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Autofill, autoFilled);
    m_isAutoFilled = autoFilled;
}

void HTMLInputElement::setAutofilledAndViewable(bool autoFilledAndViewable)
{
    if (autoFilledAndViewable == m_isAutoFilledAndViewable)
        return;

    if (autoFilledAndViewable)
        logUserInteraction();

    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::WebKitAutofillStrongPasswordViewable, autoFilledAndViewable);
    m_isAutoFilledAndViewable = autoFilledAndViewable;
}

void HTMLInputElement::setAutofilledAndObscured(bool autoFilledAndObscured)
{
    if (autoFilledAndObscured == m_isAutoFilledAndObscured)
        return;

    if (autoFilledAndObscured)
        logUserInteraction();

    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::WebKitAutofillAndObscured, autoFilledAndObscured);
    m_isAutoFilledAndObscured = autoFilledAndObscured;

    if (CheckedPtr cache = protect(document())->existingAXObjectCache())
        cache->onTextSecurityChanged(*this);
}

void HTMLInputElement::setAutofillButtonType(AutoFillButtonType autoFillButtonType)
{
    if (autoFillButtonType == this->autofillButtonType())
        return;

    m_lastAutoFillButtonType = m_autoFillButtonType;
    m_autoFillButtonType = std::to_underlying(autoFillButtonType);
    protect(m_inputType)->updateAutoFillButton();
    updateInnerTextElementEditability();
    invalidateStyleForSubtree();

    if (CheckedPtr cache = protect(document())->existingAXObjectCache())
        cache->autofillTypeChanged(*this);
}

auto HTMLInputElement::autofillVisibility() const -> AutofillVisibility
{
    ASSERT(!autofilledAndObscured() || !autofilledAndViewable());
    if (autofilledAndObscured())
        return AutofillVisibility::Hidden;
    if (autofilledAndViewable())
        return AutofillVisibility::Visible;
    return AutofillVisibility::Normal;
}

void HTMLInputElement::setAutofillVisibility(AutofillVisibility state)
{
    switch (state) {
    case AutofillVisibility::Normal:
        setAutofilledAndViewable(false);
        setAutofilledAndObscured(false);
        break;
    case AutofillVisibility::Visible:
        setAutofilledAndViewable(true);
        setAutofilledAndObscured(false);
        break;
    case AutofillVisibility::Hidden:
        setAutofilledAndViewable(false);
        setAutofilledAndObscured(true);
        break;
    }
}

void HTMLInputElement::didCompleteAutofill()
{
    if (RefPtr page = document().page())
        page->chrome().client().didCompleteAutofill(*this);
}

bool HTMLInputElement::alpha()
{
    return hasAttributeWithoutSynchronization(alphaAttr);
}

String HTMLInputElement::colorSpace()
{
    if (equalLettersIgnoringASCIICase(attributeWithoutSynchronization(colorspaceAttr), "display-p3"_s))
        return "display-p3"_s;

    return "limited-srgb"_s;
}

FileList* HTMLInputElement::files()
{
    if (auto* fileInputType = dynamicDowncast<FileInputType>(*m_inputType))
        return &fileInputType->files();
    return nullptr;
}

void HTMLInputElement::setFiles(RefPtr<FileList>&& files, WasSetByJavaScript wasSetByJavaScript)
{
    if (RefPtr fileInputType = dynamicDowncast<FileInputType>(*m_inputType))
        fileInputType->setFiles(WTF::move(files), wasSetByJavaScript);
}

#if ENABLE(DRAG_SUPPORT)
bool HTMLInputElement::receiveDroppedFiles(const DragData& dragData)
{
    return protect(m_inputType)->receiveDroppedFiles(dragData);
}
#endif

Icon* HTMLInputElement::icon() const
{
    return m_inputType->icon();
}

String HTMLInputElement::displayString() const
{
    return m_inputType->displayString();
}

void HTMLInputElement::setCanReceiveDroppedFiles(bool canReceiveDroppedFiles)
{
    if (m_canReceiveDroppedFiles == canReceiveDroppedFiles)
        return;
    m_canReceiveDroppedFiles = canReceiveDroppedFiles;
    if (RefPtr fileInputType = dynamicDowncast<FileInputType>(m_inputType))
        fileInputType->canReceiveDroppedFilesChanged();
}

String HTMLInputElement::visibleValue() const
{
    return protect(m_inputType)->visibleValue();
}

ValueOrReference<String> HTMLInputElement::sanitizeValue(const String& proposedValue LIFETIME_BOUND) const
{
    if (proposedValue.isNull())
        return proposedValue;
    return protect(m_inputType)->sanitizeValue(proposedValue);
}

String HTMLInputElement::localizeValue(const String& proposedValue) const
{
    if (proposedValue.isNull())
        return proposedValue;
    return protect(m_inputType)->localizeValue(proposedValue);
}

bool HTMLInputElement::isInRange() const
{
    return willValidate() && protect(m_inputType)->isInRange(value());
}

bool HTMLInputElement::isOutOfRange() const
{
    return willValidate() && protect(m_inputType)->isOutOfRange(value());
}

bool HTMLInputElement::needsSuspensionCallback()
{
    if (!m_inputType)
        return false;

    if (m_inputType->shouldResetOnDocumentActivation())
        return true;

    // Sensitive input elements are marked with autocomplete=off, and we want to wipe them out
    // when going back; returning true here arranges for us to call reset at the time
    // the page is restored. Non-empty textual default values indicate that the field
    // is not really sensitive -- there's no default value for an account number --
    // and we would see unexpected results if we reset to something other than blank.
    bool isSensitive = m_autocomplete == Off && !(m_inputType->isTextType() && !attributeWithoutSynchronization(valueAttr).isEmpty());

    return isSensitive;
}

void HTMLInputElement::registerForSuspensionCallbackIfNeeded()
{
    if (needsSuspensionCallback())
        protect(document())->registerForDocumentSuspensionCallbacks(*this);
}

void HTMLInputElement::unregisterForSuspensionCallbackIfNeeded()
{
    if (!needsSuspensionCallback())
        protect(document())->unregisterForDocumentSuspensionCallbacks(*this);
}

bool HTMLInputElement::isRequiredFormControl() const
{
    return m_inputType->supportsRequired() && isRequired();
}

bool HTMLInputElement::matchesReadWritePseudoClass() const
{
    return supportsReadOnly() && isMutable();
}

void HTMLInputElement::addSearchResult()
{
    protect(m_inputType)->addSearchResult();
}

void HTMLInputElement::resumeFromDocumentSuspension()
{
    ASSERT(needsSuspensionCallback());

    // <input type=color> uses prepareForDocumentSuspension to detach the color picker UI,
    // so it should not be reset when being loaded from page cache.
    if (isColorControl())
        return;
    protect(document())->postTask([inputElement = Ref { *this }] (ScriptExecutionContext&) {
        inputElement->reset();
    });
}

void HTMLInputElement::prepareForDocumentSuspension()
{
    protect(m_inputType)->detach();
}

void HTMLInputElement::willChangeForm()
{
    removeFromRadioButtonGroup();
    HTMLTextFormControlElement::willChangeForm();
}

void HTMLInputElement::didChangeForm()
{
    HTMLTextFormControlElement::didChangeForm();
    addToRadioButtonGroup();
}

Node::NeedsPostConnectionSteps HTMLInputElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    auto result = HTMLTextFormControlElement::insertionSteps(insertionType, parentOfInsertedTree);
    resetListAttributeTargetObserver();
    if (isRadioButton())
        updateValidity();
    if (insertionType.connectedToDocument && m_inputType->needsShadowSubtree() && !m_inputType->hasCreatedShadowSubtree() && !m_hasPendingUserAgentShadowTreeUpdate) {
        protect(document())->addElementWithPendingUserAgentShadowTreeUpdate(*this);
        m_hasPendingUserAgentShadowTreeUpdate = true;
    }
    if (!insertionType.connectedToDocument) {
        addToRadioButtonGroup();
        return result;
    }
    return NeedsPostConnectionSteps::Yes;
}

void HTMLInputElement::updateUserAgentShadowTree()
{
    ASSERT(m_hasPendingUserAgentShadowTreeUpdate);
    protect(document())->removeElementWithPendingUserAgentShadowTreeUpdate(*this);
    m_hasPendingUserAgentShadowTreeUpdate = false;
    protect(m_inputType)->createShadowSubtreeIfNeeded();
}

void HTMLInputElement::postConnectionSteps()
{
    HTMLTextFormControlElement::postConnectionSteps();
    if (isInTreeScope() && !form())
        addToRadioButtonGroup();
}

void HTMLInputElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    HTMLTextFormControlElement::removingSteps(removalType, oldParentOfRemovedTree);
    if (removalType.treeScopeChanged && isRadioButton())
        protect(oldParentOfRemovedTree.treeScope())->radioButtonGroups().removeButton(*this);
    if (removalType.disconnectedFromDocument && !form())
        removeFromRadioButtonGroup();
    if (removalType.disconnectedFromDocument && m_hasPendingUserAgentShadowTreeUpdate) {
        protect(document())->removeElementWithPendingUserAgentShadowTreeUpdate(*this);
        m_hasPendingUserAgentShadowTreeUpdate = false;
    }
    ASSERT(!isConnected());
    if (removalType.disconnectedFromDocument && !form() && isRadioButton())
        updateValidity();
    resetListAttributeTargetObserver();
}

void HTMLInputElement::movingSteps(MovingType movingType, ContainerNode& oldParent, Node& subtreeRoot)
{
    HTMLTextFormControlElement::movingSteps(movingType, oldParent, subtreeRoot);
    if (!isRadioButton())
        return;
    if (movingType.didRemoveFromOldTreeScope)
        protect(oldParent.treeScope())->radioButtonGroups().removeButton(*this);
    if (movingType.didInsertIntoNewTreeScope && !form())
        protect(treeScope())->radioButtonGroups().addButton(*this);
    updateValidity();
}

void HTMLInputElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    if (imageLoader())
        imageLoader()->elementDidMoveToNewDocument(oldDocument);

    // Always unregister for cache callbacks when leaving a document, even if we would otherwise like to be registered
    if (needsSuspensionCallback()) {
        oldDocument.unregisterForDocumentSuspensionCallbacks(*this);
        newDocument.registerForDocumentSuspensionCallbacks(*this);
    }

#if ENABLE(TOUCH_EVENTS)
    if (m_hasTouchEventHandler) {
#if ENABLE(IOS_TOUCH_EVENTS)
        oldDocument.removeTouchEventHandler(*this);
        newDocument.addTouchEventHandler(*this);
#else
        oldDocument.didRemoveEventTargetNode(*this);
        newDocument.didAddTouchEventHandler(*this);
#endif
    }
#endif

    m_dataListMayHaveChangedTaskCancellationGroup.cancel();

    HTMLTextFormControlElement::didMoveToNewDocument(oldDocument, newDocument);
}

void HTMLInputElement::addSubresourceAttributeURLs(OrderedHashSet<URL>& urls) const
{
    HTMLTextFormControlElement::addSubresourceAttributeURLs(urls);

    addSubresourceURL(urls, getURLAttribute(srcAttr));
}

bool HTMLInputElement::computeWillValidate() const
{
    return m_inputType->supportsValidation() && HTMLTextFormControlElement::computeWillValidate();
}

void HTMLInputElement::requiredStateChanged()
{
    HTMLTextFormControlElement::requiredStateChanged();
    if (auto* buttons = radioButtonGroups())
        buttons->requiredStateChanged(*this);
    protect(m_inputType)->requiredStateChanged();
}

Color HTMLInputElement::valueAsColor() const
{
    if (RefPtr colorInputType = dynamicDowncast<ColorInputType>(*m_inputType))
        return colorInputType->valueAsColor();
    return Color::black;
}

void HTMLInputElement::selectColor(StringView color)
{
    if (RefPtr colorInputType = dynamicDowncast<ColorInputType>(*m_inputType))
        colorInputType->selectColor(color);
}

Vector<Color> HTMLInputElement::suggestedColors() const
{
    if (RefPtr colorInputType = dynamicDowncast<ColorInputType>(*m_inputType))
        return colorInputType->suggestedColors();
    return { };
}

RefPtr<HTMLElement> HTMLInputElement::list() const
{
    // FIXME: The downcast should be unnecessary, but the WPT was written before https://github.com/WICG/webcomponents/issues/1072 was resolved. Update once the WPT has been updated.
    return dynamicDowncast<HTMLDataListElement>(retargetReferenceTargetForBindings(dataList()));
}

bool HTMLInputElement::hasDataList() const
{
    return dataList();
}

RefPtr<HTMLDataListElement> HTMLInputElement::dataList() const
{
    if (!m_hasNonEmptyList || !protect(m_inputType)->shouldRespectListAttribute())
        return nullptr;

    return dynamicDowncast<HTMLDataListElement>(elementForAttributeInternal(listAttr));
}

void HTMLInputElement::resetListAttributeTargetObserver()
{
    if (isConnected()) {
        if (auto& listAttrValue = attributeWithoutSynchronization(listAttr); !listAttrValue.isNull()) {
            m_listAttributeTargetObserver = makeUnique<ListAttributeTargetObserver>(listAttrValue, *this);
            return;
        }
    }

    m_listAttributeTargetObserver = nullptr;
}

void HTMLInputElement::dataListMayHaveChanged()
{
    auto protectedInputType = m_inputType;
    protectedInputType->dataListMayHaveChanged();
}

void HTMLInputElement::scheduleDataListMayHaveChanged()
{
    if (m_dataListMayHaveChangedTaskCancellationGroup.hasPendingTask())
        return;

    protect(document())->queueTask(TaskSource::DOMManipulation, CancellableTask(m_dataListMayHaveChangedTaskCancellationGroup, [weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->dataListMayHaveChanged();
    }));
}

bool HTMLInputElement::isFocusingWithDataListDropdown() const
{
    return protect(m_inputType)->isFocusingWithDataListDropdown();
}

bool HTMLInputElement::isPresentingAttachedView() const
{
    return m_inputType->isPresentingAttachedView();
}

RefPtr<InputType> HTMLInputElement::inputType() const
{
    return m_inputType;
}

NODELETE bool HTMLInputElement::isSteppable() const
{
    return m_inputType->isSteppable();
}

DateComponentsType HTMLInputElement::dateType() const
{
    return m_inputType->dateType();
}

bool HTMLInputElement::isTextButton() const
{
    return m_inputType->isTextButton();
}

bool HTMLInputElement::isRadioButton() const
{
    return m_inputType->isRadioButton();
}

bool HTMLInputElement::isSearchField() const
{
    return m_inputType->isSearchField();
}

bool HTMLInputElement::isInputTypeHidden() const
{
    return m_inputType->isHiddenType();
}

bool HTMLInputElement::isPasswordField() const
{
    return m_inputType->isPasswordField();
}

bool HTMLInputElement::isCheckbox() const
{
    return m_inputType->isCheckbox();
}

bool HTMLInputElement::isSwitch() const
{
    return m_inputType->isSwitch();
}

bool HTMLInputElement::isCheckable() const
{
    return m_inputType && m_inputType->isCheckable();
}

bool HTMLInputElement::isRangeControl() const
{
    return m_inputType->isRangeControl();
}

bool HTMLInputElement::isColorControl() const
{
    return m_inputType->isColorControl();
}

bool HTMLInputElement::isText() const
{
    return m_inputType->isTextType();
}

bool HTMLInputElement::isEmailField() const
{
    return m_inputType->isEmailField();
}

bool HTMLInputElement::isFileUpload() const
{
    return m_inputType->isFileUpload();
}

bool HTMLInputElement::isImageButton() const
{
    return m_inputType->isImageButton();
}

bool HTMLInputElement::isNumberField() const
{
    return m_inputType->isNumberField();
}

bool HTMLInputElement::isSubmitButton() const
{
    return m_inputType->isSubmitButton();
}

bool HTMLInputElement::isTelephoneField() const
{
    return m_inputType->isTelephoneField();
}

bool HTMLInputElement::isURLField() const
{
    return m_inputType->isURLField();
}

bool HTMLInputElement::isDateField() const
{
    return m_inputType->isDateField();
}

bool HTMLInputElement::isDateTimeLocalField() const
{
    return m_inputType->isDateTimeLocalField();
}

bool HTMLInputElement::isMonthField() const
{
    return m_inputType->isMonthField();
}

bool HTMLInputElement::isTimeField() const
{
    return m_inputType->isTimeField();
}

bool HTMLInputElement::isWeekField() const
{
    return m_inputType->isWeekField();
}

bool HTMLInputElement::isEnumeratable() const
{
    return m_inputType->isEnumeratable();
}

bool HTMLInputElement::isLabelable() const
{
    return m_inputType->isLabelable();
}

bool HTMLInputElement::matchesCheckedPseudoClass() const
{
    return checked() && m_inputType->isCheckable();
}

bool HTMLInputElement::supportsPlaceholder() const
{
    return m_inputType->supportsPlaceholder();
}

void HTMLInputElement::updatePlaceholderText()
{
    return protect(m_inputType)->updatePlaceholderText();
}

bool HTMLInputElement::isEmptyValue() const
{
    return protect(m_inputType)->isEmptyValue();
}

bool HTMLInputElement::isDevolvableWidget() const
{
    static constexpr OptionSet<InputType::Type> devolvableTypes = {
        InputType::Type::Button,
        InputType::Type::Color,
        InputType::Type::Date,
        InputType::Type::DateTimeLocal,
        InputType::Type::Email,
        InputType::Type::Month,
        InputType::Type::Number,
        InputType::Type::Password,
        InputType::Type::Reset,
        InputType::Type::Search,
        InputType::Type::Submit,
        InputType::Type::Telephone,
        InputType::Type::Text,
        InputType::Type::Time,
        InputType::Type::URL,
        InputType::Type::Week,
    };
    return devolvableTypes.contains(m_inputType->type());
}

void HTMLInputElement::maxLengthAttributeChanged(const AtomString& newValue)
{
    unsigned oldEffectiveMaxLength = effectiveMaxLength();
    internalSetMaxLength(parseHTMLNonNegativeInteger(newValue).value_or(-1));
    if (oldEffectiveMaxLength != effectiveMaxLength())
        updateValueIfNeeded();

    updateValidity();
}

void HTMLInputElement::minLengthAttributeChanged(const AtomString& newValue)
{
    int oldMinLength = minLength();
    internalSetMinLength(parseHTMLNonNegativeInteger(newValue).value_or(-1));
    if (oldMinLength != minLength())
        updateValueIfNeeded();

    updateValidity();
}

void HTMLInputElement::updateValueIfNeeded()
{
    auto newValue = sanitizeValue(m_valueIfDirty);
    ASSERT(!m_valueIfDirty.isNull() || newValue->isNull());
    if (newValue != m_valueIfDirty)
        setValue(newValue);
}

String HTMLInputElement::defaultToolTip() const
{
    return protect(m_inputType)->defaultToolTip();
}

bool HTMLInputElement::matchesIndeterminatePseudoClass() const
{
    return protect(m_inputType)->matchesIndeterminatePseudoClass();
}

#if ENABLE(MEDIA_CAPTURE)
MediaCaptureType HTMLInputElement::mediaCaptureType() const
{
    if (!isFileUpload())
        return MediaCaptureType::MediaCaptureTypeNone;
    
    auto& captureAttribute = attributeWithoutSynchronization(captureAttr);
    if (captureAttribute.isNull())
        return MediaCaptureType::MediaCaptureTypeNone;
    
    if (equalLettersIgnoringASCIICase(captureAttribute, "user"_s))
        return MediaCaptureType::MediaCaptureTypeUser;
    
    return MediaCaptureType::MediaCaptureTypeEnvironment;
}
#endif

Vector<Ref<HTMLInputElement>> HTMLInputElement::radioButtonGroup() const
{
    if (auto* buttons = radioButtonGroups())
        return buttons->groupMembers(*this);
    return { };
}

RefPtr<HTMLInputElement> HTMLInputElement::checkedRadioButtonForGroup() const
{
    ASSERT(isRadioButton());

    if (checked()) {
        return const_cast<HTMLInputElement*>(this);
    }

    auto& name = this->name();
    if (auto* buttons = radioButtonGroups())
        return buttons->checkedButtonForGroup(name);

    if (name.isEmpty())
        return nullptr;

    ASSERT(!isConnected());
    ASSERT(!form());

    // The input is not managed by a RadioButtonGroups, we'll need to traverse the tree.
    RefPtr<HTMLInputElement> checkedRadio;
    RadioInputType::forEachButtonInDetachedGroup(protect(rootNode()), name, [&](auto& input) {
        if (input.checked()) {
            checkedRadio = input;
            return false;
        }
        return true;
    });
    return checkedRadio;
}

RadioButtonGroups* HTMLInputElement::radioButtonGroups() const
{
    if (!isRadioButton())
        return nullptr;
    if (auto* formElement = form())
        return &formElement->radioButtonGroups();
    if (isInTreeScope())
        return &protect(treeScope())->radioButtonGroups();
    return nullptr;
}

inline void HTMLInputElement::addToRadioButtonGroup()
{
    if (auto* buttons = radioButtonGroups())
        buttons->addButton(*this);
}

inline void HTMLInputElement::removeFromRadioButtonGroup()
{
    if (auto* buttons = radioButtonGroups())
        buttons->removeButton(*this);
}

unsigned HTMLInputElement::height() const
{
    return protect(m_inputType)->height();
}

unsigned HTMLInputElement::width() const
{
    return protect(m_inputType)->width();
}

ListAttributeTargetObserver::ListAttributeTargetObserver(const AtomString& id, HTMLInputElement& element)
    : IdTargetObserver(protect(element.treeScope())->idTargetObserverRegistry(), id)
    , m_element(element)
{
}

void ListAttributeTargetObserver::idTargetChanged(Element&)
{
    if (RefPtr element = m_element)
        element->scheduleDataListMayHaveChanged();
}

ExceptionOr<void> HTMLInputElement::setRangeText(StringView replacement, unsigned start, unsigned end, const String& selectionMode)
{
    if (!m_inputType->supportsSelectionAPI())
        return Exception { ExceptionCode::InvalidStateError };

    return HTMLTextFormControlElement::setRangeText(replacement, start, end, selectionMode);
}

bool HTMLInputElement::shouldTruncateText(const Style::ComputedStyle& style) const
{
    if (!isTextField())
        return false;
    return document().focusedElement() != this && !style.textOverflow().isClip();
}

void HTMLInputElement::invalidateStyleOnFocusChangeIfNeeded()
{
    if (!isTextField())
        return;
    // Focus change may affect the result of shouldTruncateText().
    if (CheckedPtr style = renderStyle(); style && !style->textOverflow().isClip())
        invalidateStyleForSubtree();
}

std::optional<unsigned> HTMLInputElement::selectionStartForBindings() const
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return std::nullopt;

    return selectionStart();
}

ExceptionOr<void> HTMLInputElement::setSelectionStartForBindings(std::optional<unsigned> start)
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return Exception { ExceptionCode::InvalidStateError, makeString("The input element's type ('"_s, protect(m_inputType)->formControlType(), "') does not support selection."_s) };

    setSelectionStart(start.value_or(0));
    return { };
}

std::optional<unsigned> HTMLInputElement::selectionEndForBindings() const
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return std::nullopt;

    return selectionEnd();
}

ExceptionOr<void> HTMLInputElement::setSelectionEndForBindings(std::optional<unsigned> end)
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return Exception { ExceptionCode::InvalidStateError, makeString("The input element's type ('"_s, protect(m_inputType)->formControlType(), "') does not support selection."_s) };

    setSelectionEnd(end.value_or(0));
    return { };
}

ExceptionOr<String> HTMLInputElement::selectionDirectionForBindings() const
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return String();

    return String { selectionDirection() };
}

ExceptionOr<void> HTMLInputElement::setSelectionDirectionForBindings(const String& direction)
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return Exception { ExceptionCode::InvalidStateError, makeString("The input element's type ('"_s, protect(m_inputType)->formControlType(), "') does not support selection."_s) };

    setSelectionDirection(direction);
    return { };
}

ExceptionOr<void> HTMLInputElement::setSelectionRangeForBindings(unsigned start, unsigned end, const String& direction)
{
    if (!canHaveSelection() || !m_inputType->supportsSelectionAPI())
        return Exception { ExceptionCode::InvalidStateError, makeString("The input element's type ('"_s, protect(m_inputType)->formControlType(), "') does not support selection."_s) };
    
    setSelectionRange(start, end, direction, AXTextStateChangeIntent(), ForBindings::Yes);
    return { };
}

static Ref<Style::GradientImage> autoFillStrongPasswordMaskImage()
{
    return Style::GradientImage::create(
        FunctionNotation<CSSValueID::LinearGradient, Style::LinearGradient> {
            .parameters = {
                .colorInterpolationMethod = Style::GradientColorInterpolationMethod::legacyMethod(AlphaPremultiplication::Unpremultiplied),
                .gradientLine = 90_css_deg,
                .stops = {
                    { Style::Color { Color::black },            50_css_percentage },
                    { Style::Color { Color::transparentBlack }, 100_css_percentage },
                }
            }
        }
    );
}

UniqueRef<Style::ComputedStyle> HTMLInputElement::createInnerTextStyle(const Style::ComputedStyle& style)
{
    auto textBlockStyle = Style::ComputedStyle::create();
    textBlockStyle->inheritFrom(style);
    adjustInnerTextStyle(style, textBlockStyle);

    textBlockStyle->setWhiteSpaceCollapse(WhiteSpaceCollapse::Preserve);
    textBlockStyle->setTextWrapMode(TextWrapMode::NoWrap);
    textBlockStyle->setOverflowWrap(OverflowWrap::Normal);
    textBlockStyle->setOverflowX(Overflow::Hidden);
    textBlockStyle->setOverflowY(Overflow::Hidden);
    if (shouldTruncateText(style))
        textBlockStyle->setTextOverflow(Style::TextOverflow { style.textOverflow() });
    else
        textBlockStyle->setTextOverflow(CSS::Keyword::Clip { });

    textBlockStyle->setDisplay(Style::DisplayType::BlockFlow);

    if (hasAutofillStrongPasswordButton() && isMutable()) {
        textBlockStyle->setDisplay(Style::DisplayType::InlineFlowRoot);
        textBlockStyle->setLogicalMaxWidth(100_css_percentage);
        textBlockStyle->setColor(Color::black.colorWithAlphaByte(153));
        textBlockStyle->setTextOverflow(CSS::Keyword::Clip { });
        textBlockStyle->setMaskLayers(Style::MaskLayer { autoFillStrongPasswordMaskImage() });
        // A stacking context is needed for the mask.
        if (textBlockStyle->usedZIndex().isAuto())
            textBlockStyle->setUsedZIndex(0);
    }

    auto shouldUseInitialLineHeight = [&] {
        // Do not allow line-height to be smaller than our default.
        if (textBlockStyle->metricsOfPrimaryFont().intLineSpacing() > style.usedLineHeight())
            return true;
        return isText() && !style.logicalHeight().isAuto() && !hasAutofillStrongPasswordButton();
    };
    if (shouldUseInitialLineHeight()) {
        textBlockStyle->setLineHeight(Style::ComputedStyle::initialLineHeight());
        textBlockStyle->setTextAutosizingAdjustedLineHeight(Style::ComputedStyle::initialLineHeight());
    }

    return textBlockStyle;
}

void HTMLInputElement::capsLockStateMayHaveChanged()
{
    protect(m_inputType)->capsLockStateMayHaveChanged();
}

String HTMLInputElement::resultForDialogSubmit() const
{
    return protect(m_inputType)->resultForDialogSubmit();
}

String HTMLInputElement::placeholder() const
{
    // According to the HTML5 specification, we need to remove CR and LF from
    // the attribute value.
    String attributeValue = attributeWithoutSynchronization(placeholderAttr);
    if (!containsHTMLLineBreak(attributeValue)) [[likely]]
        return attributeValue;

    return attributeValue.removeCharacters([](char16_t character) {
        return isHTMLLineBreak(character);
    });
}

bool HTMLInputElement::dirAutoUsesValue() const
{
    return m_inputType->dirAutoUsesValue();
}

float HTMLInputElement::switchAnimationVisuallyOnProgress() const
{
    ASSERT(isSwitch());
    return protect(downcast<CheckboxInputType>(*m_inputType))->switchAnimationVisuallyOnProgress();
}

bool HTMLInputElement::isSwitchVisuallyOn() const
{
    ASSERT(isSwitch());
    return downcast<CheckboxInputType>(*m_inputType).isSwitchVisuallyOn();
}

float HTMLInputElement::switchAnimationHeldProgress() const
{
    ASSERT(isSwitch());
    return protect(downcast<CheckboxInputType>(*m_inputType))->switchAnimationHeldProgress();
}

bool HTMLInputElement::isSwitchHeld() const
{
    ASSERT(isSwitch());
    return downcast<CheckboxInputType>(*m_inputType).isSwitchHeld();
}

#if ENABLE(CONTROL_TRACKING_REGIONS)
bool HTMLInputElement::contributesControlTrackingRegion() const
{
    return m_inputType->contributesControlTrackingRegion();
}

void HTMLInputElement::controlTrackingDidTap()
{
    protect(m_inputType)->controlTrackingDidTap();
}

void HTMLInputElement::controlTrackingDidBegin(LayoutPoint absoluteLocation)
{
    protect(m_inputType)->controlTrackingDidBegin(absoluteLocation);
}

void HTMLInputElement::controlTrackingDidUpdate(LayoutPoint absoluteLocation)
{
    protect(m_inputType)->controlTrackingDidUpdate(absoluteLocation);
}

void HTMLInputElement::controlTrackingDidEnd(LayoutPoint absoluteLocation, ControlTrackingCommitted committed)
{
    protect(m_inputType)->controlTrackingDidEnd(absoluteLocation, committed);
}
#endif

} // namespace
