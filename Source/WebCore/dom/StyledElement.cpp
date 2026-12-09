/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2018 Apple Inc. All rights reserved.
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
 */

#include "config.h"
#include "StyledElement.h"

#include "AttributeChangeInvalidation.h"
#include "CSSComputedStyleDeclaration.h"
#include "CSSImageValue.h"
#include "CSSMarkup.h"
#include "CSSParser.h"
#include "CSSPrimitiveValue.h"
#include "CSSPropertyParser.h"
#include "CSSSerializationContext.h"
#include "CSSStyleProperties.h"
#include "CSSStyleSheet.h"
#include "CSSUnparsedValue.h"
#include "CSSValuePool.h"
#include "CachedResource.h"
#include "ContentSecurityPolicy.h"
#include "DOMTokenList.h"
#include "ElementInlines.h"
#include "ElementRareData.h"
#include "HTMLElement.h"
#include "HTMLParserIdioms.h"
#include "ImmutableStyleProperties.h"
#include "InlineStylePropertyMap.h"
#include "InspectorInstrumentation.h"
#include "MutableStyleProperties.h"
#include "SVGElement.h"
#include "ScriptableDocumentParser.h"
#include "StylePropertiesInlines.h"
#include "StylePropertyMap.h"
#include "StylePropertyShorthand.h"
#include "StyleResolver.h"
#include <wtf/Borrow.h>
#include <wtf/HashFunctions.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

static_assert(sizeof(StyledElement) == sizeof(Element), "styledelement should remain same size as element");

using namespace HTMLNames;

void StyledElement::synchronizeStyleAttributeInternalImpl()
{
    ASSERT(elementData());
    ASSERT(elementData()->styleAttributeIsDirty());
    elementData()->setStyleAttributeIsDirty(false);
    if (RefPtr<const StyleProperties> inlineStyle = this->inlineStyle())
        setSynchronizedLazyAttribute(styleAttr, inlineStyle->asTextAtom(CSS::defaultSerializationContext()));
}

StyledElement::StyledElement(ClangVTableWorkaroundTag, const QualifiedName& name, Document& document)
    : Element(name, document, { })
{
}

StyledElement::~StyledElement() = default;

// The declaration of the current inline style, if it exists. The element traces it (ElementRareData); that member is its
// only pointer. A declaration of an older property set (cloneDataFromElement() replaced the element data) does not count.
InlineCSSStyleProperties* StyledElement::inlineStyleCSSOMWrapperIfExists() const
{
    // Node::materializeRareData() always creates ElementRareData for elements.
    auto* rareData = this->rareData();
    auto* wrapper = rareData ? static_cast<InlineCSSStyleProperties*>(uncheckedDowncast<ElementRareData>(*rareData).inlineStyleCSSOMWrapper()) : nullptr;
    if (!wrapper || &wrapper->propertySet() != inlineStyle())
        return nullptr;
    return wrapper;
}

CSSStyleProperties& StyledElement::cssomStyle()
{
    Ref inlineStyle = ensureMutableInlineStyle();
    if (auto* wrapper = inlineStyleCSSOMWrapperIfExists())
        return *wrapper;
    // A GC allocation (the declaration is on the stack until the rare data holds it): fetch the rare data after it.
    Ref wrapper = InlineCSSStyleProperties::create(inlineStyle, *this);
    auto& rareData = uncheckedDowncast<ElementRareData>(ensureRareData());
    rareData.setInlineStyleCSSOMWrapper(*this, wrapper.get());
    return static_cast<InlineCSSStyleProperties&>(*rareData.inlineStyleCSSOMWrapper());
}

StylePropertyMap& StyledElement::ensureAttributeStyleMap()
{
    if (!attributeStyleMap())
        initializeAttributeStyleMap(InlineStylePropertyMap::create(*this));
    return *attributeStyleMap();
}

JSValueInWrappedObject& StyledElement::cachedAttributeStyleMap()
{
    // Node::materializeRareData() always creates ElementRareData for elements.
    return uncheckedDowncast<ElementRareData>(ensureRareData()).cachedAttributeStyleMap();
}

template<typename Visitor>
void StyledElement::visitCachedAttributeStyleMapInGCThread(Visitor& visitor) const
{
    // Rare data is published after a store-store fence and is never freed while the element lives (§11).
    auto* rareData = this->rareData();
    if (!rareData)
        return;
    rareData = Dependency::fence(rareData).consume(rareData);
    uncheckedDowncast<ElementRareData>(*rareData).cachedAttributeStyleMap().visitInGCThread(visitor);
}

template void StyledElement::visitCachedAttributeStyleMapInGCThread(JSC::AbstractSlotVisitor&) const;
template void StyledElement::visitCachedAttributeStyleMapInGCThread(JSC::SlotVisitor&) const;

Ref<MutableStyleProperties> StyledElement::ensureMutableInlineStyle()
{
    RefPtr<StyleProperties>& inlineStyle = ensureUniqueElementData().m_inlineStyle;
    if (!inlineStyle) {
        Ref mutableProperties = MutableStyleProperties::create(strictToCSSParserMode(isHTMLElement() && !document().inQuirksMode()));
        inlineStyle = mutableProperties.copyRef();
        return mutableProperties;
    }
    if (auto* mutableProperties = dynamicDowncast<MutableStyleProperties>(*inlineStyle))
        return *mutableProperties;
    Ref mutableProperties = inlineStyle->mutableCopy();
    inlineStyle = mutableProperties.copyRef();
    return mutableProperties;
}

void StyledElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason reason)
{
    Element::attributeChanged(name, oldValue, newValue, reason);
    if (oldValue != newValue) {
        if (name == styleAttr)
            styleAttributeChanged(newValue, reason);
        else if (hasPresentationalHintsForAttribute(name))
            presentationalHintsChanged(name);
    }
}

void StyledElement::invalidatePresentationalHintStyle(const QualifiedName& changedAttribute)
{
    ensureUniqueElementData();
    presentationalHintsChanged(changedAttribute);
}

void StyledElement::presentationalHintsChanged(const QualifiedName& changedAttribute)
{
    if (changedAttribute == nullQName())
        clearDirtyPresentationalHintAttributes();
    else
        trackDirtyPresentationalHintAttribute(changedAttribute);

    elementData()->setPresentationalHintStyleIsDirty(true);
    // Selectors that depend on a changed attribute are invalidated separately, by Style::AttributeChangeInvalidation.
    Node::invalidateStyle(Style::Validity::InlineOrPresentationalHintStyleInvalid);
}

CSSStyleProperties* StyledElement::inlineStyleCSSOMWrapper()
{
    return inlineStyleCSSOMWrapperIfExists();
}

static bool usesStyleBasedEditability(const StyleProperties& properties)
{
    return properties.getPropertyCSSValue(CSSPropertyID::WebkitUserModify);
}

void StyledElement::setInlineStyleFromString(const AtomString& newStyleString)
{
    auto& inlineStyle = elementData()->m_inlineStyle;

    // Avoid redundant work if we're using shared attribute data with already parsed inline style.
    if (inlineStyle && !elementData()->isUnique())
        return;

    // We reconstruct the property set instead of mutating if there is no CSSOM wrapper.
    // This makes wrapperless property sets immutable and so cacheable.
    if (RefPtr mutableStyleProperties = dynamicDowncast<MutableStyleProperties>(inlineStyle))
        mutableStyleProperties->parseDeclaration(newStyleString, protect(document()).get());
    else
        inlineStyle = CSSParser::parseInlineStyleDeclaration(newStyleString, *this);

    if (usesStyleBasedEditability(*inlineStyle))
        document().setHasElementUsingStyleBasedEditability();
}

bool StyledElement::isStyleAttributeAllowedByContentSecurityPolicy(const AtomString& styleString, OrdinalNumber startLineNumber)
{
    GCKeepAliveRef policyDocument = document().contextDocument();
    return protect(policyDocument->contentSecurityPolicy())->allowInlineStyle(policyDocument->url().string(), startLineNumber, styleString.string(), CheckUnsafeHashes::Yes, *this, nonce(), isInUserAgentShadowTree());
}

void StyledElement::styleAttributeChanged(const AtomString& newStyleString, AttributeModificationReason reason)
{
    GCKeepAliveRef document = this->document();
    auto startLineNumber = OrdinalNumber::beforeFirst();
    if (document->scriptableDocumentParser() && !document->isInDocumentWrite())
        startLineNumber = protect(document->scriptableDocumentParser())->textPosition().m_line;

    if (newStyleString.isNull())
        ensureMutableInlineStyle()->clear();
    else if (reason == AttributeModificationReason::ByCloning || isStyleAttributeAllowedByContentSecurityPolicy(newStyleString, startLineNumber))
        setInlineStyleFromString(newStyleString);

    elementData()->setStyleAttributeIsDirty(false);

    Node::invalidateStyle(Style::Validity::InlineOrPresentationalHintStyleInvalid);
    InspectorInstrumentation::didInvalidateStyleAttr(*this);
}

void StyledElement::synchronizeStyleAttributeForSelectorInvalidation()
{
    if (RefPtr inlineStyle = this->inlineStyle()) {
        elementData()->setStyleAttributeIsDirty(false);
        auto newValue = inlineStyle->asTextAtom(CSS::defaultSerializationContext());
        Style::AttributeChangeInvalidation styleInvalidation(*this, styleAttr, attributeWithoutSynchronization(styleAttr), newValue);
        setSynchronizedLazyAttribute(styleAttr, newValue);
    }
}

void StyledElement::dirtyStyleAttribute()
{
    elementData()->setStyleAttributeIsDirty(true);

    if (styleResolver().ruleSets().selectorsForStyleAttribute() != Style::SelectorsForStyleAttribute::None)
        synchronizeStyleAttributeForSelectorInvalidation();
}

void StyledElement::invalidateStyleAttribute()
{
    if (RefPtr inlineStyle = this->inlineStyle()) {
        if (usesStyleBasedEditability(*inlineStyle))
            document().setHasElementUsingStyleBasedEditability();
    }

    elementData()->setStyleAttributeIsDirty(true);

    // Inline style invalidation optimization does not work if there are selectors targeting the style attribute
    // as some rule may start or stop matching.
    auto selectorsForStyleAttribute = styleResolver().ruleSets().selectorsForStyleAttribute();
    auto validity = selectorsForStyleAttribute == Style::SelectorsForStyleAttribute::None ? Style::Validity::InlineOrPresentationalHintStyleInvalid : Style::Validity::ElementInvalid;

    Node::invalidateStyle(validity);

    if (auto* svgElement = dynamicDowncast<SVGElement>(*this))
        svgElement->invalidateInstances();

    // In the rare case of selectors like "[style] ~ div" we need to synchronize immediately to invalidate.
    if (selectorsForStyleAttribute == Style::SelectorsForStyleAttribute::NonSubjectPosition)
        synchronizeStyleAttributeForSelectorInvalidation();
}

void StyledElement::inlineStyleChanged()
{
    setDidMutateSubtreeAfterSetInnerHTMLOnAncestors();
    invalidateStyleAttribute();
    InspectorInstrumentation::didInvalidateStyleAttr(*this);
}
    
bool StyledElement::setInlineStyleProperty(CSSPropertyID propertyID, CSSValueID identifier, IsImportant important)
{
    ensureMutableInlineStyle()->setProperty(propertyID, CSSKeywordValue::create(identifier), important);
    inlineStyleChanged();
    return true;
}

bool StyledElement::setInlineStyleProperty(CSSPropertyID propertyID, double value, CSSUnitType unit, IsImportant important)
{
    ensureMutableInlineStyle()->setProperty(propertyID, CSSPrimitiveValue::create(value, unit), important);
    inlineStyleChanged();
    return true;
}

bool StyledElement::setInlineStyleProperty(CSSPropertyID propertyID, Ref<CSSValue>&& value, IsImportant important)
{
    ensureMutableInlineStyle()->setProperty(propertyID, WTF::move(value), important);
    inlineStyleChanged();
    return true;
}

bool StyledElement::setInlineStyleProperty(CSSPropertyID propertyID, const String& value, IsImportant important, bool* didFailParsing)
{
    bool changes = ensureMutableInlineStyle()->setProperty(propertyID, value, CSSParserContext(document()), important, didFailParsing);
    if (changes)
        inlineStyleChanged();
    return changes;
}

bool StyledElement::setInlineStyleCustomProperty(const AtomString& property, const String& value, IsImportant important)
{
    bool changes = ensureMutableInlineStyle()->setCustomProperty(property.string(), value, CSSParserContext(document()), important);
    if (changes)
        inlineStyleChanged();
    return changes;
}

bool StyledElement::setInlineStyleCustomProperty(Ref<CSSValue>&& customPropertyValue, IsImportant important)
{
    bool changes = ensureMutableInlineStyle()->addParsedProperty(CSSProperty(CSSPropertyID::Custom, WTF::move(customPropertyValue), important));
    if (changes)
        inlineStyleChanged();
    return changes;
}

bool StyledElement::removeInlineStyleProperty(CSSPropertyID propertyID)
{
    if (!inlineStyle())
        return false;
    bool changes = ensureMutableInlineStyle()->removeProperty(propertyID);
    if (changes)
        inlineStyleChanged();
    return changes;
}

bool StyledElement::removeInlineStyleCustomProperty(const AtomString& property)
{
    if (!inlineStyle())
        return false;
    bool changes = ensureMutableInlineStyle()->removeCustomProperty(property);
    if (changes)
        inlineStyleChanged();
    return changes;
}

void StyledElement::removeAllInlineStyleProperties()
{
    if (!inlineStyle() || inlineStyle()->isEmpty())
        return;
    ensureMutableInlineStyle()->clear();
    inlineStyleChanged();
}

void StyledElement::addSubresourceAttributeURLs(OrderedHashSet<URL>& urls) const
{
    RefPtr inlineStyle = this->inlineStyle();
    if (!inlineStyle)
        return;
    inlineStyle->traverseSubresources([&] (auto& resource) {
        urls.add(resource.url());
        return false;
    });
}

Attribute StyledElement::replaceURLsInAttributeValue(const Attribute& attribute, const CSS::SerializationContext& serializationContext) const
{
    if (serializationContext.replacementURLStrings.isEmpty())
        return attribute;

    if (attribute.name() != styleAttr)
        return attribute;

    RefPtr properties = this->inlineStyle();
    if (!properties)
        return attribute;

    return Attribute { styleAttr, properties->asTextAtom(serializationContext) };
}

const StyleProperties* StyledElement::presentationalHintStyle() const
{
    if (!elementData())
        return nullptr;
    if (elementData()->presentationalHintStyleIsDirty()) {
        const_cast<StyledElement&>(*this).rebuildPresentationalHintStyle();
    }
    return elementData()->presentationalHintStyle();
}

void StyledElement::trackDirtyPresentationalHintAttribute(const QualifiedName& name)
{
    static constexpr size_t maximumDirtyAttributes = 8;

    auto* dirtyAttributes = dirtyPresentationalHintAttributes();

    if (elementData() && elementData()->presentationalHintStyleIsDirty()) {
        // Dirty with no attributes tracked means every attribute gets collected again.
        if (!dirtyAttributes || dirtyAttributes->isEmpty())
            return;
    } else if (dirtyAttributes)
        dirtyAttributes->shrink(0);

    // There has to be a style to replace properties in. This also keeps new elements from getting rare data.
    bool canTrack = elementData() && elementData()->presentationalHintStyle() && hasIndependentPresentationalHintForAttribute(name);
    if (!canTrack || (dirtyAttributes && dirtyAttributes->size() == maximumDirtyAttributes)) {
        if (dirtyAttributes)
            dirtyAttributes->shrink(0);
        return;
    }

    if (dirtyAttributes && dirtyAttributes->contains(name))
        return;
    ensureDirtyPresentationalHintAttributes().append(name);
}

void StyledElement::clearDirtyPresentationalHintAttributes()
{
    if (auto* dirtyAttributes = dirtyPresentationalHintAttributes())
        dirtyAttributes->shrink(0);
}

bool StyledElement::updatePresentationalHintStyleForDirtyAttributes()
{
    auto* dirtyAttributes = dirtyPresentationalHintAttributes();
    if (!dirtyAttributes || dirtyAttributes->isEmpty())
        return false;

    bool didUpdate = [&] {
        // The values of lazily synchronized attributes may not be current.
        if (elementData()->animatedSVGAttributesAreDirty())
            return false;

        Ref changedStyle = MutableStyleProperties::create(isSVGElement() ? SVGAttributeMode : HTMLQuirksMode);
        for (auto& name : borrow(*dirtyAttributes).get()) {
            auto* attribute = findAttributeByName(name);
            if (!attribute)
                return false;
            // An attribute that does not add exactly one property did not parse, or shares its property with another one.
            auto propertyCount = changedStyle->propertyCount();
            collectPresentationalHintsForAttribute(name, attribute->value(), changedStyle);
            if (changedStyle->propertyCount() != propertyCount + 1)
                return false;
        }

        return replacePresentationalHintStyleProperties(changedStyle);
    }();

    dirtyAttributes->shrink(0);
    return didUpdate;
}

bool StyledElement::replacePresentationalHintStyleProperties(const StyleProperties& replacements)
{
    RefPtr existingStyle = elementData() ? elementData()->presentationalHintStyle() : nullptr;
    if (!existingStyle)
        return false;

    for (auto replacement : replacements) {
        if (existingStyle->findPropertyIndex(replacement.id()) == -1)
            return false;
    }

    // The style becomes mutable the first time it changes, as inline style does.
    Ref elementData = ensureUniqueElementData();
    RefPtr mutableStyle = dynamicDowncast<MutableStyleProperties>(elementData->m_presentationalHintStyle);
    if (!mutableStyle) {
        mutableStyle = existingStyle->mutableCopy();
        elementData->m_presentationalHintStyle = mutableStyle;
    }

    for (auto replacement : replacements)
        mutableStyle->setProperty(replacement.toCSSProperty());
    return true;
}

void StyledElement::rebuildPresentationalHintStyle()
{
    if (updatePresentationalHintStyleForDirtyAttributes()) {
        elementData()->setPresentationalHintStyleIsDirty(false);
        return;
    }

    // ShareableElementData doesn't store presentation attribute style, so make sure we have a UniqueElementData.
    Ref elementData = ensureUniqueElementData();

    // A style that changes after it was first built becomes mutable and keeps its identity (like inline style does).
    bool hadStyle = !!elementData->m_presentationalHintStyle;
    RefPtr existingMutableStyle = dynamicDowncast<MutableStyleProperties>(elementData->m_presentationalHintStyle);
    if (existingMutableStyle)
        existingMutableStyle->clear();

    bool isSVG = isSVGElement();
    Ref style = existingMutableStyle ? existingMutableStyle.releaseNonNull() : MutableStyleProperties::create(isSVG ? SVGAttributeMode : HTMLQuirksMode);
    for (auto& attribute : attributes())
        collectPresentationalHintsForAttribute(attribute.name(), attribute.value(), style);
    collectExtraStyleForPresentationalHints(style);

    elementData->setPresentationalHintStyleIsDirty(false);
    if (style->isEmpty()) {
        elementData->m_presentationalHintStyle = nullptr;
        return;
    }

    if (hadStyle) {
        elementData->m_presentationalHintStyle = WTF::move(style);
        return;
    }

    auto shouldDeduplicate = [&] {
        auto hasNonZeroProperty = [&](auto property) {
            auto value = dynamicDowncast<CSSPrimitiveValue>(style->getPropertyCSSValue(property));
            return value && !value->isZero().value_or(false);
        };
        if (isSVG) {
            // SVG style tends to have unique x/y properties. Don't spend effort trying to deduplicate them.
            if (hasNonZeroProperty(CSSPropertyID::X))
                return false;
            if (hasNonZeroProperty(CSSPropertyID::Y))
                return false;
            if (hasNonZeroProperty(CSSPropertyID::Cx))
                return false;
            if (hasNonZeroProperty(CSSPropertyID::Cy))
                return false;
        }
        return true;
    }();

    elementData->m_presentationalHintStyle = shouldDeduplicate ? style->immutableDeduplicatedCopy() : style->immutableCopy();
}

void StyledElement::addPropertyToPresentationalHintStyle(MutableStyleProperties& style, CSSPropertyID propertyID, CSSValueID identifier)
{
    style.setProperty(propertyID, CSSKeywordValue::create(identifier));
}

void StyledElement::addPropertyToPresentationalHintStyle(MutableStyleProperties& style, CSSPropertyID propertyID, double value, CSSUnitType unit)
{
    style.setProperty(propertyID, CSSPrimitiveValue::create(value, unit));
}
    
void StyledElement::addPropertyToPresentationalHintStyle(MutableStyleProperties& style, CSSPropertyID propertyID, const String& value)
{
    SUPPRESS_UNCOUNTED_ARG style.setProperty(propertyID, value, document().cssParserContext());
}

void StyledElement::addPropertyToPresentationalHintStyle(MutableStyleProperties& style, CSSPropertyID propertyID, Ref<CSSValue>&& value)
{
    style.setProperty(propertyID, WTF::move(value));
}

void StyledElement::mapLanguageAttributeToLocale(const AtomString& value, MutableStyleProperties& style)
{
    if (!value.isEmpty()) {
        // Quote the locale id so it is treated as a string instead of as a CSS keyword.
        addPropertyToPresentationalHintStyle(style, CSSPropertyID::WebkitLocale, serializeString(value));
    } else {
        // The empty string means the language is explicitly unknown.
        addPropertyToPresentationalHintStyle(style, CSSPropertyID::WebkitLocale, CSSValueID::Auto);
    }
}

}
