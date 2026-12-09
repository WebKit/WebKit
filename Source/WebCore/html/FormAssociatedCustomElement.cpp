/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FormAssociatedCustomElement.h"

#include "CustomElementReactionQueue.h"
#include "ElementAncestorIteratorInlines.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLFieldSetElement.h"
#include "HTMLFormElement.h"
#include "NodeRareData.h"
#include "ValidationMessage.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FormAssociatedCustomElement);

using namespace HTMLNames;

FormAssociatedCustomElement::FormAssociatedCustomElement(HTMLMaybeFormAssociatedCustomElement& element)
    : m_element { element }
{
}

FormAssociatedCustomElement::~FormAssociatedCustomElement()
{
    // Owned by its element's rare data, so this can run at sweep: as in ~HTMLFormControlElement (phase3-spec
    // §7.2 W). Outside a sweep (the element stopped being form-associated) the form is told.
    if (isInGCDestructor())
        return;
    clearForm();
}

Ref<FormAssociatedCustomElement> FormAssociatedCustomElement::create(HTMLMaybeFormAssociatedCustomElement& element)
{
    return adoptRef(*new FormAssociatedCustomElement(element));
}

ExceptionOr<void> FormAssociatedCustomElement::setValidity(ValidityStateFlags validityStateFlags, String&& message, HTMLElement* validationAnchor)
{
    ASSERT(m_element->isPrecustomizedOrDefinedCustomElement());

    if (!validityStateFlags.isValid() && message.isEmpty())
        return Exception { ExceptionCode::TypeError };

    m_validityStateFlags = validityStateFlags;
    setCustomValidity(validityStateFlags.isValid() ? emptyString() : WTF::move(message));

    if (validationAnchor && !asHTMLElement().isShadowIncludingInclusiveAncestorOf(*validationAnchor))
        return Exception { ExceptionCode::NotFoundError };

    m_validationAnchor = validationAnchor;

    return { };
}

String FormAssociatedCustomElement::validationMessage() const
{
    ASSERT(m_element->isPrecustomizedOrDefinedCustomElement());
    return customValidationMessage();
}

ALWAYS_INLINE static CustomElementFormValue cloneIfIsFormData(CustomElementFormValue&& value)
{
    return WTF::switchOn(WTF::move(value),
        [](Ref<DOMFormData>&& value) -> CustomElementFormValue {
            return value->clone();
        },
        [](const auto& value) -> CustomElementFormValue {
            return value;
        }
    );
}

void FormAssociatedCustomElement::setFormValue(CustomElementFormValue&& submissionValue, std::optional<CustomElementFormValue>&& state)
{
    ASSERT(m_element->isPrecustomizedOrDefinedCustomElement());

    m_submissionValue = cloneIfIsFormData(WTF::move(submissionValue));
    m_state = state.has_value() ? cloneIfIsFormData(WTF::move(state.value())) : m_submissionValue;
}

HTMLElement* FormAssociatedCustomElement::validationAnchorElement()
{
    ASSERT(m_element->isDefinedCustomElement());
    auto anchor = m_validationAnchor.get();
    return anchor ? anchor : m_element.get();
}

bool FormAssociatedCustomElement::computeValidity() const
{
    ASSERT(m_element->isPrecustomizedOrDefinedCustomElement());
    return m_validityStateFlags.isValid();
}

bool FormAssociatedCustomElement::appendFormData(DOMFormData& formData)
{
    ASSERT(m_element->isDefinedCustomElement());

    WTF::switchOn(m_submissionValue,
        [&](const Ref<DOMFormData>& value) {
            for (const auto& item : value->items()) {
                WTF::switchOn(item.data,
                    [&](const String& value) {
                        formData.append(item.name, value);
                    },
                    [&](const Ref<File>& value) {
                        formData.append(item.name, value);
                    }
                );
            }
        },
        [&](const String& value) {
            if (!name().isEmpty())
                formData.append(name(), value);
        },
        [&](const Ref<File>& value) {
            if (!name().isEmpty())
                formData.append(name(), value);
        },
        [](std::nullptr_t) {
            // do nothing
        }
    );

    return true;
}

bool FormAssociatedCustomElement::isEnumeratable() const
{
    ASSERT(m_element->isDefinedCustomElement());
    return true;
}

void FormAssociatedCustomElement::reset()
{
    ASSERT(m_element->isDefinedCustomElement());
    setInteractedWithSinceLastFormSubmitEvent(false);
    CustomElementReactionQueue::enqueueFormResetCallbackIfNeeded(protect(asHTMLElement()).get());
}

void FormAssociatedCustomElement::disabledStateChanged()
{
    ASSERT(m_element->isDefinedCustomElement());
    ValidatedFormListedElement::disabledStateChanged();
    CustomElementReactionQueue::enqueueFormDisabledCallbackIfNeeded(protect(asHTMLElement()).get(), isDisabled());
}

void FormAssociatedCustomElement::didChangeForm()
{
    ASSERT(m_element->isDefinedCustomElement());
    ValidatedFormListedElement::didChangeForm();
    if (!belongsToFormThatIsBeingDestroyed())
        CustomElementReactionQueue::enqueueFormAssociatedCallbackIfNeeded(protect(asHTMLElement()).get(), protect(form()).get());
}

void FormAssociatedCustomElement::willUpgrade()
{
    setDataListAncestorState(TriState::False);
}

void FormAssociatedCustomElement::didUpgrade()
{
    ASSERT(!form());

    GCKeepAliveRef element = asHTMLElement();

    parseFormAttribute(element->attributeWithoutSynchronization(formAttr));
    parseDisabledAttribute(element->attributeWithoutSynchronization(disabledAttr));
    parseReadOnlyAttribute(element->attributeWithoutSynchronization(readonlyAttr));

    setDataListAncestorState(TriState::Indeterminate);
    updateWillValidateAndValidity();
    syncWithFieldsetAncestors(protect(element->parentNode()).get());
    invalidateElementsCollectionCachesInAncestors();
    restoreFormControlStateIfNecessary();
}

void FormAssociatedCustomElement::finishParsingChildren()
{
    if (!FormController::ownerForm(*this))
        restoreFormControlStateIfNecessary();
}

void FormAssociatedCustomElement::invalidateElementsCollectionCachesInAncestors()
{
    auto invalidateElementsCache = [](HTMLElement& element) {
        if (auto* nodeLists = element.nodeLists()) {
            // We kick the "form" attribute to invalidate only the FormControls, FieldSetElements,
            // and RadioNodeList collections, and do so without duplicating invalidation logic of Node.cpp.
            nodeLists->invalidateCachesForAttribute(HTMLNames::formAttr);
        }
    };

    if (auto* form = this->form())
        invalidateElementsCache(*form);

    for (auto& ancestor : lineageOfType<HTMLFieldSetElement>(*m_element))
        invalidateElementsCache(ancestor);
}

const AtomString& FormAssociatedCustomElement::formControlType() const
{
    return asHTMLElement().localName();
}

bool FormAssociatedCustomElement::shouldSaveAndRestoreFormControlState() const
{
    Ref element = asHTMLElement();
    ASSERT(element->reactionQueue());
    return element->isDefinedCustomElement() && element->reactionQueue()->hasFormStateRestoreCallback();
}

FormControlState FormAssociatedCustomElement::saveFormControlState() const
{
    ASSERT(m_element->isDefinedCustomElement());

    // FIXME: Support File when saving / restoring state.
    // https://bugs.webkit.org/show_bug.cgi?id=249895
    bool didLogMessage = false;
    auto logUnsupportedFileWarning = [&](const Ref<File>&) {
        Ref document = asHTMLElement().document();
        if (document->frame() && !didLogMessage) {
            document->addConsoleMessage(MessageSource::JS, MessageLevel::Warning, "File isn't currently supported when saving / restoring state."_s);
            didLogMessage = true;
        }
    };

    return WTF::switchOn(m_state,
        [&](const Ref<DOMFormData>& state) {
            FormControlState savedState(ReserveCapacityTag { }, state->items().size() * 2);

            for (const auto& item : state->items()) {
                WTF::switchOn(item.data,
                    [&](const String& value) {
                        savedState.append(item.name);
                        savedState.append(value);
                    },
                    [&](const Ref<File>& file) {
                        logUnsupportedFileWarning(file);
                    }
                );
            }

            savedState.shrinkToFit();
            return savedState;
        },
        [&](const String& state) {
            FormControlState savedState;
            savedState.append(state);
            return savedState;
        },
        [](std::nullptr_t) {
            return FormControlState { };
        },
        [&](const Ref<File>& file) {
            logUnsupportedFileWarning(file);
            return FormControlState { };
        }
    );
}

void FormAssociatedCustomElement::restoreFormControlState(const FormControlState& savedState)
{
    ASSERT(m_element->isDefinedCustomElement());

    CustomElementFormValue restoredState;

    auto& element = asHTMLElement();
    if (savedState.size() == 1)
        restoredState.emplace<String>(savedState[0]);
    else {
        auto formData = DOMFormData::create(&protect(element.document()).get(), PAL::UTF8Encoding());
        for (size_t i = 0; i < savedState.size(); i += 2)
            formData->append(savedState[i], savedState[i + 1]);
        restoredState.emplace<Ref<DOMFormData>>(WTF::move(formData));
    }

    CustomElementReactionQueue::enqueueFormStateRestoreCallbackIfNeeded(element, WTF::move(restoredState));
}

} // namespace Webcore
