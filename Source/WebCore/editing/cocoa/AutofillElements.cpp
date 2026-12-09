/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "AutofillElements.h"

#include "DocumentPage.h"
#include "FocusController.h"
#include "FocusControllerTypes.h"
#include "Logging.h"
#include "NodeDocument.h"
#include "Page.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AutofillElements);

NODELETE static inline bool isAutofillableElement(Element& node)
{
    auto* inputElement = dynamicDowncast<HTMLInputElement>(node);
    return inputElement && (inputElement->isTextField() || inputElement->isEmailField());
}

static inline HTMLInputElement* nextAutofillableElement(Node* startNode, FocusController& focusController)
{
    auto* nextElement = dynamicDowncast<Element>(startNode);
    if (!nextElement)
        return nullptr;

    do {
        auto result = focusController.nextFocusableElement(*nextElement);
        if (!result.element && result.continuedSearchInRemoteFrame == ContinuedSearchInRemoteFrame::Yes)
            LOG(SiteIsolation, "Crossing site isolation process barrier searching for `nextAutofillableElement` is not yet supported");
        nextElement = result.element.get();
    } while (nextElement && !isAutofillableElement(*nextElement));

    if (!nextElement)
        return nullptr;

    return &downcast<HTMLInputElement>(*nextElement);
}

static inline HTMLInputElement* previousAutofillableElement(Node* startNode, FocusController& focusController)
{
    auto* previousElement = dynamicDowncast<Element>(startNode);
    if (!previousElement)
        return nullptr;

    do {
        auto result = focusController.previousFocusableElement(*previousElement);
        if (!result.element && result.continuedSearchInRemoteFrame == ContinuedSearchInRemoteFrame::Yes)
            LOG(SiteIsolation, "Crossing site isolation process barrier searching for `previousAutofillableElement` is not yet supported");
        previousElement = result.element.get();
    } while (previousElement && !isAutofillableElement(*previousElement));

    if (!previousElement)
        return nullptr;
    
    return &downcast<HTMLInputElement>(*previousElement);
}

AutofillElements::AutofillElements(HTMLInputElement* username, HTMLInputElement* password, HTMLInputElement* secondPassword)
    : m_username(username)
    , m_password(password)
    , m_secondPassword(secondPassword)
{
}

std::optional<AutofillElements> AutofillElements::computeAutofillElements(HTMLInputElement& start)
{
    if (!start.document().page())
        return std::nullopt;
    CheckedRef focusController = { start.document().page()->focusController() };
    if (start.isPasswordField()) {
        auto* previousElement = previousAutofillableElement(&start, focusController);
        auto* nextElement = nextAutofillableElement(&start, focusController);

        bool previousFieldIsTextField = previousElement && !previousElement->isPasswordField();
        bool hasSecondPasswordFieldToFill = nextElement && nextElement->isPasswordField() && nextElement->value()->isEmpty();

        // Always allow AutoFill in a password field, even if we fill information only into it.
        return { { previousFieldIsTextField ? previousElement : nullptr, &start, hasSecondPasswordFieldToFill ? nextElement : nullptr } };
    } else {
        auto* nextElement = nextAutofillableElement(&start, focusController);
        if (nextElement && is<HTMLInputElement>(*nextElement)) {
            if (nextElement->isPasswordField()) {
                auto* elementAfterNextElement = nextAutofillableElement(nextElement, focusController);
                bool hasSecondPasswordFieldToFill = elementAfterNextElement && elementAfterNextElement->isPasswordField() && elementAfterNextElement->value()->isEmpty();

                return { { &start, nextElement, hasSecondPasswordFieldToFill ? elementAfterNextElement : nullptr } };
            }
        }
    }

    // Handle the case where a username field appears separately from a password field.
    auto autofillData = start.autofillData();
    if (toAutofillFieldName(autofillData.fieldName) == AutofillFieldName::Username || toAutofillFieldName(autofillData.fieldName) == AutofillFieldName::WebAuthn)
        return { { &start, nullptr, nullptr } };

    return std::nullopt;
}

void AutofillElements::autofill(const String& username, const String& password)
{
    if (m_username) {
        m_username->setValueForUser(username);
        if (!username.isEmpty())
            m_username->didCompleteAutofill();
    }

    if (m_password) {
        m_password->setValueForUser(password);
        if (!password.isEmpty())
            m_password->didCompleteAutofill();
    }

    if (m_secondPassword) {
        m_secondPassword->setValueForUser(password);
        if (!password.isEmpty())
            m_secondPassword->didCompleteAutofill();
    }
}

} // namespace WebCore
