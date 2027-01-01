/*
 * This file is part of the WebKit project.
 *
 * Copyright (C) 2009 Michelangelo De Simone <micdesim@gmail.com>
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2018-2025 Apple Inc. All rights reserved.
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
#include "EmailInputType.h"

#include "HTMLInputElement.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "InputTypeNames.h"
#include "LocalizedStrings.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URLHelpers.h>
#include <wtf/URLParser.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(EmailInputType);

using namespace HTMLNames;

static constexpr bool isForbiddenLocalPartCodeUnit(char16_t character)
{
    switch (character) {
    case '"':
    case '(':
    case ')':
    case ',':
    case ':':
    case ';':
    case '<':
    case '>':
    case '[':
    case '\\':
    case ']':
    case 0x7F:
        return true;
    default:
        return character <= ' ';
    }
}

// https://html.spec.whatwg.org/#parsing-and-serializing-an-email-address
static std::optional<String> parseAndSerializeEmailAddress(StringView input)
{
    if (hasUnpairedSurrogate(input))
        return std::nullopt;

    size_t atPosition = input.find('@');
    if (atPosition == notFound || input.find('@', atPosition + 1) != notFound)
        return std::nullopt;
    auto local = input.left(atPosition);
    auto domain = input.substring(atPosition + 1);
    if (local.isEmpty() || domain.isEmpty())
        return std::nullopt;

    if (local.contains(isForbiddenLocalPartCodeUnit))
        return std::nullopt;

    auto asciiDomain = WTF::URLParser::parseDomain(domain, WTF::URLParser::BeStrict::Yes);
    if (!asciiDomain || WTF::URLParser::endsInANumber(*asciiDomain))
        return std::nullopt;

    return makeString(local, '@', *asciiDomain);
}

static bool isValidEmailAddress(StringView address)
{
    return !!parseAndSerializeEmailAddress(address);
}

// https://html.spec.whatwg.org/#sanitize-an-email-address
static String sanitizeEmailAddress(StringView input)
{
    auto trimmed = input.trim(isASCIIWhitespace<char16_t>);
    if (auto address = parseAndSerializeEmailAddress(trimmed))
        return WTF::move(*address);
    return trimmed.toString();
}

// This uses the policy for URLs, so that domains that could be confused with others remain in ASCII.
static String visibleEmailAddress(StringView address)
{
    if (!address.contains("xn--"_s) || parseAndSerializeEmailAddress(address) != address)
        return address.toString();

    size_t atPosition = address.find('@');
    auto domain = address.substring(atPosition + 1).toString();
    auto unicodeDomain = WTF::URLHelpers::mapHostName(domain.impl(), nullptr);
    if (!unicodeDomain || !*unicodeDomain)
        return address.toString();
    return makeString(address.left(atPosition + 1), String { WTF::move(*unicodeDomain) });
}

template<typename Function>
static String mapEmailAddresses(StringView value, bool multiple, NOESCAPE const Function& function)
{
    if (!multiple)
        return function(value);
    StringBuilder builder;
    bool isFirst = true;
    for (auto address : value.splitAllowingEmptyEntries(',')) {
        if (!isFirst)
            builder.append(',');
        isFirst = false;
        builder.append(function(address));
    }
    return builder.toString();
}

const AtomString& EmailInputType::formControlType() const
{
    return InputTypeNames::email();
}

bool EmailInputType::typeMismatchFor(StringView value) const
{
    ASSERT(element());
    if (value.isEmpty())
        return false;
    if (!element()->multiple())
        return !isValidEmailAddress(value);
    for (auto address : value.splitAllowingEmptyEntries(',')) {
        if (!isValidEmailAddress(address.trim(isASCIIWhitespace<char16_t>)))
            return true;
    }
    return false;
}

bool EmailInputType::typeMismatch() const
{
    ASSERT(element());
    return typeMismatchFor(protect(element())->value());
}

String EmailInputType::typeMismatchText() const
{
    ASSERT(element());
    return element()->multiple() ? validationMessageTypeMismatchForMultipleEmailText() : validationMessageTypeMismatchForEmailText();
}

bool EmailInputType::supportsSelectionAPI() const
{
    return false;
}

void EmailInputType::attributeChanged(const QualifiedName& name)
{
    if (name == multipleAttr) {
        Ref element = *this->element();
        element->setValueInternal(sanitizeValue(element->value()), TextFieldEventBehavior::DispatchNoEvent);
    }

    BaseTextInputType::attributeChanged(name);
}

ValueOrReference<String> EmailInputType::sanitizeValue(const String& proposedValue LIFETIME_BOUND) const
{
    if (proposedValue.isEmpty())
        return proposedValue;

    // Passing a lambda instead of a function name helps the compiler inline isHTMLLineBreak.
    String noLineBreakValue = proposedValue;
    if (containsHTMLLineBreak(proposedValue)) [[unlikely]] {
        noLineBreakValue = proposedValue.removeCharacters([](auto character) {
            return isHTMLLineBreak(character);
        });
    }

    ASSERT(element());
    auto sanitizedValue = mapEmailAddresses(noLineBreakValue, element()->multiple(), sanitizeEmailAddress);
    if (sanitizedValue == proposedValue)
        return proposedValue;
    return String { WTF::move(sanitizedValue) };
}

String EmailInputType::visibleValue() const
{
    ASSERT(element());
    String value = protect(element())->value();
    if (!value.contains("xn--"_s))
        return value;
    return mapEmailAddresses(value, element()->multiple(), visibleEmailAddress);
}

String EmailInputType::limitInsertedText(const String& text, StringView textBeforeSelection, StringView textAfterSelection, unsigned maxLength) const
{
    auto limitedText = BaseTextInputType::limitInsertedText(text, textBeforeSelection, textAfterSelection, maxLength);

    ASSERT(element());
    if (element()->maxLength() < 0)
        return limitedText;

    auto fitsMaxLength = [&](StringView insertion) {
        return sanitizeValue(makeString(textBeforeSelection, insertion, textAfterSelection))->length() <= maxLength;
    };
    if (fitsMaxLength(limitedText))
        return limitedText;

    // A longer prefix can fit when a shorter one does not, so this finds a prefix that fits, if any, but not necessarily the longest.
    unsigned low = 0;
    unsigned high = limitedText.length();
    while (high - low > 1) {
        unsigned middle = low + (high - low) / 2;
        if (fitsMaxLength(limitLength(limitedText, middle).get()))
            low = middle;
        else
            high = middle;
    }
    return limitLength(limitedText, low).get();
}

} // namespace WebCore
