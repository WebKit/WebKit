/*
 * Copyright (C) 2021-2022 Apple Inc. All rights reserved.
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
#include "InlineStylePropertyMap.h"

#include "CSSCustomPropertyValue.h"
#include "CSSSerializationContext.h"
#include "Document.h"
#include "StyleAttributeMutationScope.h"
#include "StylePropertiesInlines.h"
#include "StyledElement.h"

namespace WebCore {

Ref<InlineStylePropertyMap> InlineStylePropertyMap::create(StyledElement& element)
{
    return adoptRef(*new InlineStylePropertyMap(element));
}

InlineStylePropertyMap::InlineStylePropertyMap(StyledElement& element)
    : m_element(element)
{
}

RefPtr<CSSValue> InlineStylePropertyMap::propertyValue(CSSPropertyID propertyID) const
{
    auto* element = m_element.get();
    if (RefPtr inlineStyle = element ? element->inlineStyle() : nullptr)
        return inlineStyle->getPropertyCSSValue(propertyID);
    return nullptr;
}

String InlineStylePropertyMap::shorthandPropertySerialization(CSSPropertyID propertyID) const
{
    auto* element = m_element.get();
    if (RefPtr inlineStyle = element ? element->inlineStyle() : nullptr)
        return inlineStyle->getPropertyValue(propertyID);
    return String();
}

RefPtr<CSSValue> InlineStylePropertyMap::customPropertyValue(const AtomString& property) const
{
    auto* element = m_element.get();
    if (RefPtr inlineStyle = element ? element->inlineStyle() : nullptr)
        return inlineStyle->getCustomPropertyCSSValue(property.string());
    return nullptr;
}

unsigned InlineStylePropertyMap::size() const
{
    auto* element = m_element.get();
    auto* inlineStyle = element ? element->inlineStyle() : nullptr;
    return inlineStyle ? inlineStyle->propertyCount() : 0;
}

auto InlineStylePropertyMap::entries(ScriptExecutionContext* context) const -> Vector<StylePropertyMapEntry>
{
    auto* element = m_element.get();
    if (!element || !context)
        return { };

    RefPtr inlineStyle = element->inlineStyle();
    if (!inlineStyle)
        return { };

    auto& document = downcast<Document>(*context);
    return map(*inlineStyle, [&document](auto propertyReference) {
        return StylePropertyMapEntry {
            propertyReference.cssName(),
            propertyReference.id() == CSSPropertyID::Custom
                ? reifyValueToVector(document, RefPtr<CSSValue> { propertyReference.value() }, AtomString { propertyReference.cssName() })
                : reifyValueToVector(document, RefPtr<CSSValue> { propertyReference.value() }, propertyReference.id()),
        };
    });
}

void InlineStylePropertyMap::removeProperty(CSSPropertyID propertyID)
{
    auto* element = m_element.get();
    if (!element)
        return;
    StyleAttributeMutationScope mutationScope { element };
    if (element->removeInlineStyleProperty(propertyID))
        mutationScope.enqueueMutationRecord();
}

bool InlineStylePropertyMap::setShorthandProperty(CSSPropertyID propertyID, const String& value)
{
    auto* element = m_element.get();
    if (!element)
        return false;
    StyleAttributeMutationScope mutationScope { element };
    bool didFailParsing = false;
    element->setInlineStyleProperty(propertyID, value, IsImportant::No, &didFailParsing);
    if (!didFailParsing)
        mutationScope.enqueueMutationRecord();
    return !didFailParsing;
}

bool InlineStylePropertyMap::setProperty(CSSPropertyID propertyID, Ref<CSSValue>&& valueMoveIn)
{
    Ref value = WTF::move(valueMoveIn);
    auto* element = m_element.get();
    if (!element)
        return false;
    StyleAttributeMutationScope mutationScope { element };
    bool didFailParsing = false;
    // FIXME: We should be able to validate CSSValues without having to serialize to text and go through the
    // parser. This is inefficient.
    element->setInlineStyleProperty(propertyID, value->cssText(CSS::defaultSerializationContext()), IsImportant::No, &didFailParsing);
    if (!didFailParsing) {
        element->setInlineStyleProperty(propertyID, WTF::move(value));
        mutationScope.enqueueMutationRecord();
    }
    return !didFailParsing;
}

bool InlineStylePropertyMap::setCustomProperty(Document&, const AtomString& property, Ref<CSSSubstitutionValue>&& value)
{
    auto* element = m_element.get();
    if (!element)
        return false;

    StyleAttributeMutationScope mutationScope { element };
    Ref customPropertyValue = CSSCustomPropertyValue::createUnresolved(property, WTF::move(value));
    if (element->setInlineStyleCustomProperty(WTF::move(customPropertyValue)))
        mutationScope.enqueueMutationRecord();
    return true;
}

void InlineStylePropertyMap::removeCustomProperty(const AtomString& property)
{
    auto* element = m_element.get();
    if (!element)
        return;
    StyleAttributeMutationScope mutationScope { element };
    if (element->removeInlineStyleCustomProperty(property))
        mutationScope.enqueueMutationRecord();
}

void InlineStylePropertyMap::clear()
{
    auto* element = m_element.get();
    if (!element)
        return;
    StyleAttributeMutationScope mutationScope { element };
    element->removeAllInlineStyleProperties();
    mutationScope.enqueueMutationRecord();
}

} // namespace WebCore
