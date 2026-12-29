/*
 * Copyright (C) 2019-2023 Apple Inc. All rights reserved.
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

#pragma once

#include "StyleExtractorState.h"
#include <WebCore/PseudoElementIdentifier.h>
#include <span>
#include <wtf/RefPtr.h>

namespace WebCore {

class CSSStyleDeclaration;
class CSSValue;
class CSSValuePool;
class DeprecatedCSSOMValue;
class Element;
class MutableStyleProperties;
class Node;
class RenderElement;

enum class CSSPropertyID : uint16_t;
enum class CSSValueID : uint16_t;

namespace CSS {
struct SerializationContext;
}

namespace Style {

class ComputedStyle;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(Extractor);
class Extractor {
public:
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(Extractor, Extractor);
public:
    Extractor(Node*, bool allowVisitedStyle = false);
    Extractor(Node*, bool allowVisitedStyle, const std::optional<Style::PseudoElementIdentifier>&);
    Extractor(Element*, bool allowVisitedStyle = false);
    Extractor(Element*, bool allowVisitedStyle, const std::optional<Style::PseudoElementIdentifier>&);

    enum class UpdateLayout : bool { No, Yes };

    // Extract a CSSValue for the specified property.
    RefPtr<CSSValue> propertyValue(CSSPropertyID, UpdateLayout = UpdateLayout::Yes, ExtractorState::PropertyValueType = ExtractorState::PropertyValueType::Resolved) const;

    // Extract a DeprecatedCSSOMValue for the specified property.
    RefPtr<DeprecatedCSSOMValue> propertyValueDeprecatedCSSOMValue(CSSPropertyID, CSSStyleDeclaration&, UpdateLayout = UpdateLayout::Yes, ExtractorState::PropertyValueType = ExtractorState::PropertyValueType::Resolved) const;

    // Extract a serialized value for the specified property.
    WTF::String propertyValueSerialization(CSSPropertyID, const CSS::SerializationContext&, UpdateLayout = UpdateLayout::Yes, ExtractorState::PropertyValueType = ExtractorState::PropertyValueType::Resolved) const;

    // Extract a CSSValue for the specified property using the provided ComputedStyle and RenderElement.
    RefPtr<CSSValue> propertyValueInStyle(const Style::ComputedStyle&, CSSPropertyID, CSSValuePool&, const RenderElement* = nullptr, ExtractorState::PropertyValueType = ExtractorState::PropertyValueType::Resolved) const;

    // Extract a serialized value for the specified property using the provided ComputedStyle and RenderElement.
    WTF::String propertyValueSerializationInStyle(const Style::ComputedStyle&, CSSPropertyID, const CSS::SerializationContext&, CSSValuePool&, const RenderElement* = nullptr, ExtractorState::PropertyValueType = ExtractorState::PropertyValueType::Resolved) const;

    // Extract a CSSValue for the specified custom property.
    RefPtr<CSSValue> customPropertyValue(const AtomString& propertyName) const;

    // Extract a DeprecatedCSSOMValue for the specified custom property.
    RefPtr<DeprecatedCSSOMValue> customPropertyValueDeprecatedCSSOMValue(const AtomString& propertyName, CSSStyleDeclaration&) const;

    // Extract a serialized value for the specified custom property.
    WTF::String customPropertyValueSerialization(const AtomString& propertyName, const CSS::SerializationContext&) const;

    // Extract a serialized value for the specified custom property using the provided ComputedStyle and RenderElement.
    WTF::String customPropertyValueSerializationInStyle(const Style::ComputedStyle&, const AtomString& propertyName, const CSS::SerializationContext&) const;

    // Helper methods for HTML editing.
    Ref<MutableStyleProperties> copyProperties(std::span<const CSSPropertyID>, UpdateLayout = UpdateLayout::Yes) const;
    Ref<MutableStyleProperties> copyProperties() const;
    RefPtr<CSSValue> getFontSizeCSSValuePreferringKeyword() const;
    bool useFixedFontDefaultSize() const;
    bool propertyMatches(CSSPropertyID, const CSSValue*) const;
    bool propertyMatches(CSSPropertyID, CSSValueID) const;

    // Whether the property is behind a setting that isn't enabled for the document of this extractor's element. Such a
    // property can't be extracted, but can still be a longhand of a shorthand that is exposed.
    bool isDisabledBySettings(CSSPropertyID) const;

    static bool updateStyleIfNeededForProperty(Element&, const std::optional<Style::PseudoElementIdentifier>&, CSSPropertyID);

    WEBCORE_EXPORT static WTF::String appleColorFilterSerializationForTesting(Element&);

private:
    // The renderer we should use for resolving layout-dependent properties.
    const RenderElement* computeRenderer() const;

    // The ComputedStyle we should use for resolving non-layout-dependent properties.
    CheckedPtr<const Style::ComputedStyle> computeStyle(CSSPropertyID, UpdateLayout, std::unique_ptr<Style::ComputedStyle>&) const;

    // The ComputedStyle we should use for resolving custom properties.
    CheckedPtr<const Style::ComputedStyle> computeStyleForCustomProperty(std::unique_ptr<Style::ComputedStyle>&) const;

    const RefPtr<Element> m_element;
    std::optional<Style::PseudoElementIdentifier> m_pseudoElementIdentifier;
    bool m_allowVisitedStyle;
};

} // namespace Style
} // namespace WebCore
