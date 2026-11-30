/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "StylePropertyMap.h"

#include "CSSProperty.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParser.h"
#include "CSSStyleValueFactory.h"
#include "CSSSubstitutionValue.h"
#include "CSSUnparsedValue.h"
#include "CSSValueList.h"
#include "CSSValuePair.h"
#include "Document.h"
#include "ExceptionOr.h"
#include "Settings.h"
#include "StylePropertyShorthand.h"
#include <wtf/FixedVector.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

static RefPtr<CSSValue> cssValueFromStyleValues(CSSPropertyID propertyID, Vector<Ref<CSSStyleValue>>&& values)
{
    if (values.isEmpty())
        return nullptr;

    auto toCSSValue = [propertyID](CSSStyleValue& styleValue) {
        return styleValue.toCSSValueWithProperty(propertyID);
    };

    if (values.size() == 1)
        return toCSSValue(values[0]);
    CSSValueListBuilder list;
    for (auto&& value : WTF::move(values)) {
        if (auto cssValue = toCSSValue(value))
            list.append(cssValue.releaseNonNull());
    }
    auto separator = CSSProperty::listValuedPropertySeparator(propertyID);
    return CSSValueList::create(separator, WTF::move(list));
}

static const AtomString& propertySerializationForCheckAssociatedProperties(CSSPropertyID propertyID)
{
    return nameString(propertyID);
}

NODELETE static const AtomString& propertySerializationForCheckAssociatedProperties(const AtomString& customPropertyID)
{
    return customPropertyID;
}

static std::optional<Exception> checkAssociatedProperties(const auto& property, const FixedVector<Variant<Ref<CSSStyleValue>, String>>& values)
{
    for (const auto& value : values) {
        auto exception = switchOn(value,
            [&](const Ref<CSSStyleValue>& styleValue) -> std::optional<Exception> {
                if (styleValue->associatedProperty() && *styleValue->associatedProperty() != property)
                    return Exception { ExceptionCode::TypeError, makeString("Attempting to use a CSSStyleValue with [[associatedProperty]] '"_s, styleValue->associatedProperty()->nameString(), "' to set property '"_s, propertySerializationForCheckAssociatedProperties(property), '\'') };
                return std::nullopt;
            },
            [&](const String&) -> std::optional<Exception> {
                return std::nullopt;
            }
        );
        if (exception)
            return exception;
    }
    return std::nullopt;
}

// https://drafts.css-houdini.org/css-typed-om/#dom-stylepropertymap-set
ExceptionOr<void> StylePropertyMap::set(Document& document, const AtomString& property, FixedVector<Variant<Ref<CSSStyleValue>, String>>&& values)
{
    if (isCustomPropertyName(property)) {
        if (auto exception = checkAssociatedProperties(property, values))
            return { WTF::move(*exception) };

        auto styleValuesOrException = CSSStyleValueFactory::vectorFromStyleValuesOrStringsForCustomProperty(document, property, WTF::move(values));
        if (styleValuesOrException.hasException())
            return styleValuesOrException.releaseException();
        auto styleValues = styleValuesOrException.releaseReturnValue();
        if (styleValues.size() != 1 || !is<CSSUnparsedValue>(styleValues[0].get()))
            return Exception { ExceptionCode::TypeError, "Invalid values"_s };

        auto value = protect(styleValues[0])->toCSSValue();
        if (!value)
            return Exception { ExceptionCode::TypeError, "Invalid values"_s };
        setCustomProperty(document, property, downcast<CSSSubstitutionValue>(value.releaseNonNull()));
        return { };
    }

    auto propertyID = cssPropertyID(property);
    if (propertyID == CSSPropertyID::Invalid || !isExposed(propertyID, document.settings()))
        return Exception { ExceptionCode::TypeError, makeString("Invalid property "_s, property) };
    propertyID = resolveVerticalAlignShorthand(propertyID, document.cssParserContext());

    if (!CSSProperty::isListValuedProperty(propertyID) && values.size() > 1)
        return Exception { ExceptionCode::TypeError, makeString(property, " is not a list-valued property but more than one value was provided"_s) };

    if (auto exception = checkAssociatedProperties(propertyID, values))
        return { WTF::move(*exception) };

    if (isShorthand(propertyID)) {
        if (values.size() != 1)
            return Exception { ExceptionCode::TypeError, "Wrong number of values for shorthand CSS property"_s };
        auto value = WTF::switchOn(values[0],
            [](const Ref<CSSStyleValue>& styleValue) {
                return styleValue->toString();
            },
            [](const String& string) {
                return string;
            }
        );
        if (value.isEmpty() || !setShorthandProperty(propertyID, value))
            return Exception { ExceptionCode::TypeError, "Bad value for shorthand CSS property"_s };
        return { };
    }

    auto styleValuesOrException = CSSStyleValueFactory::vectorFromStyleValuesOrStringsForKnownProperty(document, propertyID, WTF::move(values));
    if (styleValuesOrException.hasException())
        return styleValuesOrException.releaseException();

    auto styleValues = styleValuesOrException.releaseReturnValue();
    if (styleValues.size() > 1) {
        for (auto& styleValue : styleValues) {
            if (is<CSSUnparsedValue>(styleValue.get()))
                return Exception { ExceptionCode::TypeError, "There is more than one value and one is either a CSSVariableReferenceValue or a CSSUnparsedValue"_s };
        }
    }
    auto value = cssValueFromStyleValues(propertyID, WTF::move(styleValues));
    if (!value)
        return Exception { ExceptionCode::TypeError, "Invalid values"_s };

    // The CSS Parser may silently convert number values to lengths. However, CSS Typed OM doesn't allow this so
    // we do some pre-validation.
    // FIXME: Eventually, we should be able to generate most of the validation code and not rely on the CSS parser
    // at all.
    if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(*value); primitiveValue && primitiveValue->isNumberOrInteger()) {
        if (!CSSProperty::allowsNumberOrIntegerInput(propertyID))
            return Exception { ExceptionCode::TypeError, "Invalid value: This property doesn't allow <number> input"_s };
    }

    if (!setProperty(propertyID, value.releaseNonNull()))
        return Exception { ExceptionCode::TypeError, "Invalid values"_s };

    return { };
}

// https://drafts.css-houdini.org/css-typed-om/#dom-stylepropertymap-append
ExceptionOr<void> StylePropertyMap::append(Document& document, const AtomString& property, FixedVector<Variant<Ref<CSSStyleValue>, String>>&& values)
{
    // FIXME: This early return is wrong per-spec in cases when an exception should be thrown.
    if (values.isEmpty())
        return { };

    // NOTE: This check exists to provide a nicer error message. Strictly following the spec steps, a custom property would fail in step 3, as custom properties do not qualify as list-valued properties.
    if (isCustomPropertyName(property))
        return Exception { ExceptionCode::TypeError, "Cannot append to custom properties"_s };

    auto propertyID = cssPropertyID(property);
    if (propertyID == CSSPropertyID::Invalid || !isExposed(propertyID, document.settings()))
        return Exception { ExceptionCode::TypeError, makeString("Invalid property "_s, property) };
    propertyID = resolveVerticalAlignShorthand(propertyID, document.cssParserContext());

    if (!CSSProperty::isListValuedProperty(propertyID))
        return Exception { ExceptionCode::TypeError, makeString(property, " does not support multiple values"_s) };

    if (auto exception = checkAssociatedProperties(propertyID, values))
        return { WTF::move(*exception) };

    auto styleValuesOrException = CSSStyleValueFactory::vectorFromStyleValuesOrStringsForKnownProperty(document, propertyID, WTF::move(values));
    if (styleValuesOrException.hasException())
        return styleValuesOrException.releaseException();

    auto currentValue = propertyValue(propertyID);
    CSSValueListBuilder list;
    if (RefPtr currentList = dynamicDowncast<CSSValueList>(currentValue))
        list = currentList->copyValues();
    else if (currentValue)
        list.append(currentValue.releaseNonNull());

    auto styleValues = styleValuesOrException.releaseReturnValue();
    for (auto& styleValue : styleValues) {
        if (is<CSSUnparsedValue>(styleValue.get()))
            return Exception { ExceptionCode::TypeError, "Values cannot contain a CSSUnparsedValue"_s };

        auto cssValue = styleValue->toCSSValueWithProperty(propertyID);

        if (!cssValue)
            continue;
        if (is<CSSSubstitutionValue>(*cssValue))
            return Exception { ExceptionCode::TypeError, "Values cannot contain a CSSVariableReferenceValue"_s };

        list.append(cssValue.releaseNonNull());
    }

    if (!setProperty(propertyID, CSSValueList::create(CSSProperty::listValuedPropertySeparator(propertyID), WTF::move(list))))
        return Exception { ExceptionCode::TypeError, "Invalid values"_s };

    return { };
}

// https://drafts.css-houdini.org/css-typed-om/#dom-stylepropertymap-delete
ExceptionOr<void> StylePropertyMap::remove(Document& document, const AtomString& property)
{
    if (isCustomPropertyName(property)) {
        removeCustomProperty(property);
        return { };
    }

    auto propertyID = cssPropertyID(property);
    if (!isExposed(propertyID, document.settings()))
        return Exception { ExceptionCode::TypeError, makeString("Invalid property "_s, property) };

    removeProperty(resolveVerticalAlignShorthand(propertyID, document.cssParserContext()));
    return { };
}

} // namespace WebCore
