/*
 * Copyright (C) 2019 Igalia S.L.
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
#include "InputMethodState.h"

#include "ArgumentCoders.h"
#include <WebCore/ElementInlines.h>
#include <WebCore/HTMLInputElement.h>
#include <unicode/utf16.h>
#include <unicode/utf8.h>

namespace WebKit {

std::optional<int64_t> inputMethodOffsetInUTF16CodeUnits(StringView textBefore, StringView textAfter, int64_t offset, InputMethodOffsetUnit unit, InputMethodOffsetRounding rounding)
{
    if (unit == InputMethodOffsetUnit::UTF16CodeUnits)
        return offset;

    // An unpaired surrogate becomes U+FFFD in UTF-8, which takes 3 bytes.
    auto sizeInUnit = [unit](char32_t character) -> uint64_t {
        if (unit == InputMethodOffsetUnit::CodePoints)
            return 1;
        return U_IS_SURROGATE(character) ? 3 : U8_LENGTH(character);
    };

    if (offset < 0) {
        uint64_t remaining = -static_cast<uint64_t>(offset);
        unsigned position = textBefore.length();
        while (remaining) {
            if (!position)
                return std::nullopt;
            char32_t character = textBefore[position - 1];
            unsigned length = 1;
            if (U16_IS_TRAIL(character) && position > 1 && U16_IS_LEAD(textBefore[position - 2])) {
                character = U16_GET_SUPPLEMENTARY(textBefore[position - 2], character);
                length = 2;
            }
            auto size = sizeInUnit(character);
            if (size > remaining) {
                if (rounding == InputMethodOffsetRounding::Backward)
                    position -= length;
                break;
            }
            remaining -= size;
            position -= length;
        }
        return static_cast<int64_t>(position) - static_cast<int64_t>(textBefore.length());
    }

    uint64_t remaining = offset;
    unsigned position = 0;
    while (remaining && position < textAfter.length()) {
        char32_t character = textAfter[position];
        unsigned length = 1;
        if (U16_IS_LEAD(character) && position + 1 < textAfter.length() && U16_IS_TRAIL(textAfter[position + 1])) {
            character = U16_GET_SUPPLEMENTARY(character, textAfter[position + 1]);
            length = 2;
        }
        auto size = sizeInUnit(character);
        if (size > remaining) {
            if (rounding == InputMethodOffsetRounding::Forward)
                position += length;
            break;
        }
        remaining -= size;
        position += length;
    }
    return position;
}

void InputMethodState::setPurposeOrHintForInputMode(WebCore::InputMode inputMode)
{
    switch (inputMode) {
    case WebCore::InputMode::None:
        hints.add(InputMethodState::Hint::InhibitOnScreenKeyboard);
        break;
    case WebCore::InputMode::Unspecified:
    case WebCore::InputMode::Text:
        purpose = Purpose::FreeForm;
        break;
    case WebCore::InputMode::Telephone:
        purpose = Purpose::Phone;
        break;
    case WebCore::InputMode::Url:
        purpose = Purpose::Url;
        break;
    case WebCore::InputMode::Email:
        purpose = Purpose::Email;
        break;
    case WebCore::InputMode::Numeric:
        purpose = Purpose::Digits;
        break;
    case WebCore::InputMode::Decimal:
        purpose = Purpose::Number;
        break;
    case WebCore::InputMode::Search:
        purpose = Purpose::Search;
        break;
    }
}

static bool inputElementHasDigitsPattern(WebCore::HTMLInputElement& element)
{
    const auto& pattern = element.attributeWithoutSynchronization(WebCore::HTMLNames::patternAttr);
    return pattern == "\\d*"_s || pattern == "[0-9]*"_s;
}

void InputMethodState::setPurposeForInputElement(WebCore::HTMLInputElement& element)
{
    if (element.isPasswordField())
        purpose = Purpose::Password;
    else if (element.isEmailField())
        purpose = Purpose::Email;
    else if (element.isTelephoneField())
        purpose = Purpose::Phone;
    else if (element.isNumberField())
        purpose = inputElementHasDigitsPattern(element) ? Purpose::Digits : Purpose::Number;
    else if (element.isURLField())
        purpose = Purpose::Url;
    else if (element.isText() && inputElementHasDigitsPattern(element))
        purpose = Purpose::Digits;
    else if (element.isSearchField())
        purpose = Purpose::Search;
}

void InputMethodState::addHintsForAutocapitalizeType(WebCore::AutocapitalizeType autocapitalizeType)
{
    switch (autocapitalizeType) {
    case WebCore::AutocapitalizeType::Default:
        break;
    case WebCore::AutocapitalizeType::None:
        hints.add(InputMethodState::Hint::Lowercase);
        break;
    case WebCore::AutocapitalizeType::Words:
        hints.add(InputMethodState::Hint::UppercaseWords);
        break;
    case WebCore::AutocapitalizeType::Sentences:
        hints.add(InputMethodState::Hint::UppercaseSentences);
        break;
    case WebCore::AutocapitalizeType::AllCharacters:
        hints.add(InputMethodState::Hint::UppercaseChars);
        break;
    }
}

} // namespace WebKit
