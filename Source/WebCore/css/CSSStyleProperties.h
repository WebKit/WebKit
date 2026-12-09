/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/CSSProperty.h>
#include <WebCore/CSSPropertyNames.h>
#include <WebCore/CSSStyleDeclaration.h>
#include <WebCore/GCMember.h>
#include <WebCore/MutableStyleProperties.h>
#include <WebCore/StyleRuleType.h>
#include <WebCore/StyledElement.h>
#include <wtf/HashMap.h>
#include <wtf/OptionalOrReference.h>
#include <wtf/RefPtr.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class StyleSheetContents;
struct CSSParserContext;

class CSSStyleProperties : public CSSStyleDeclaration {
public:
    StyleDeclarationType styleDeclarationType() const final { return StyleDeclarationType::Style; }

    String cssFloat();
    ExceptionOr<void> setCssFloat(const String&);

    // CSSPropertyID versions of the CSSOM functions to support bindings and editing.
    virtual String getPropertyValueInternal(CSSPropertyID) = 0;
    virtual ExceptionOr<void> setPropertyInternal(CSSPropertyID, const String& value, IsImportant) = 0;
    virtual Ref<MutableStyleProperties> copyProperties() const = 0;

    // FIXME: It would be more efficient, by virtue of avoiding the text transformation and hash lookup currently
    // required in the implementation, if we could could smuggle the CSSPropertyID through the bindings, perhaps
    // by encoding it into the HashTableValue and then passing it together with the PropertyName.

    // Shared implementation for all properties that match https://drafts.csswg.org/cssom/#dom-cssstyledeclaration-camel_cased_attribute.
    String propertyValueForCamelCasedIDLAttribute(const AtomString&);
    ExceptionOr<void> setPropertyValueForCamelCasedIDLAttribute(const AtomString&, const String&);

    // Shared implementation for all properties that match https://drafts.csswg.org/cssom/#dom-cssstyledeclaration-webkit_cased_attribute.
    String propertyValueForWebKitCasedIDLAttribute(const AtomString&);
    ExceptionOr<void> setPropertyValueForWebKitCasedIDLAttribute(const AtomString&, const String&);

    // Shared implementation for all properties that match https://drafts.csswg.org/cssom/#dom-cssstyledeclaration-dashed_attribute.
    String propertyValueForDashedIDLAttribute(const AtomString&);
    ExceptionOr<void> setPropertyValueForDashedIDLAttribute(const AtomString&, const String&);

    // Shared implementation for all properties that match non-standard Epub-cased.
    String propertyValueForEpubCasedIDLAttribute(const AtomString&);
    ExceptionOr<void> setPropertyValueForEpubCasedIDLAttribute(const AtomString&, const String&);

    // FIXME: This needs to pass in a Settings& to work correctly.
    static CSSPropertyID getCSSPropertyIDFromJavaScriptPropertyName(const AtomString&);

protected:
    CSSStyleProperties() = default;
};

// A declaration of a MutableStyleProperties, which it keeps alive. Used alone for a standalone property set
// (MutableStyleProperties::ensureCSSStyleProperties(), which holds it weakly), which only JS and pins keep alive.
class PropertySetCSSStyleProperties : public CSSStyleProperties {
    WEBCORE_MAKE_GC_ALLOCATED(PropertySetCSSStyleProperties);
public:
    static Ref<PropertySetCSSStyleProperties> create(MutableStyleProperties&);

    StyleSheetContents* contextStyleSheet() const;
    MutableStyleProperties& propertySet() const { return m_propertySet; }

protected:
    explicit PropertySetCSSStyleProperties(MutableStyleProperties& propertySet)
        : m_propertySet(propertySet)
    {
    }

    enum class MutationType : uint8_t { NoChanges, StyleAttributeChanged, PropertyChanged };

    virtual OptionalOrReference<CSSParserContext> cssParserContext() const;

    Ref<MutableStyleProperties> m_propertySet;
    HashMap<CSSValue*, WeakPtr<DeprecatedCSSOMValue>> m_cssomValueWrappers;

private:
    CSSRule* parentRule() const override { return nullptr; }
    // FIXME: To implement.
    CSSRuleList* cssRules() const override { return nullptr; }
    unsigned length() const final;
    String item(unsigned index) const final;
    RefPtr<DeprecatedCSSOMValue> getPropertyCSSValue(const String& propertyName) final;
    String getPropertyValue(const String& propertyName) final;
    String getPropertyPriority(const String& propertyName) final;
    String getPropertyShorthand(const String& propertyName) final;
    bool isPropertyImplicit(const String& propertyName) final;
    ExceptionOr<void> setProperty(const String& propertyName, const String& value, const String& priority) final;
    ExceptionOr<String> removeProperty(const String& propertyName) final;
    String cssText() const final;
    ExceptionOr<void> setCssText(const String&) final;
    String getPropertyValueInternal(CSSPropertyID) final;
    ExceptionOr<void> setPropertyInternal(CSSPropertyID, const String& value, IsImportant) final;
    Ref<MutableStyleProperties> copyProperties() const final;

    bool isExposed(CSSPropertyID) const;

    RefPtr<DeprecatedCSSOMValue> wrapForDeprecatedCSSOM(CSSValue*);

    [[nodiscard]] virtual bool willMutate() { return true; }
    virtual void didMutate(MutationType) { }
};

// The style of a CSS rule. The rule holds it weakly (a pin would make rule.style.x = rule uncollectable: the rule's
// JS wrapper holds the rule). Once exposed, it is a conditional root: alive while the rule's opaque root is, as its
// JS wrapper was before it was a GC object. It adds that opaque root itself, so script that holds only the
// declaration keeps the rule's and the style sheet's wrappers.
class StyleRuleCSSStyleProperties final : public PropertySetCSSStyleProperties {
    WEBCORE_MAKE_GC_ALLOCATED(StyleRuleCSSStyleProperties);
public:
    static Ref<StyleRuleCSSStyleProperties> create(MutableStyleProperties& propertySet, CSSRule& parentRule)
    {
        return adoptRef(*new StyleRuleCSSStyleProperties(propertySet, parentRule));
    }
    virtual ~StyleRuleCSSStyleProperties();

    void clearParentRule() { m_parentRule = nullptr; }

    void reattach(MutableStyleProperties&);

    // GC thread (GCTypeInfo: the conditional-roots constraint, for exposed cells only).
    static bool gcIsReachableFromOpaqueRoots(void*, JSC::AbstractSlotVisitor&);
    template<typename Visitor> void visitGCMembers(Visitor&) const;

private:
    StyleRuleCSSStyleProperties(MutableStyleProperties&, CSSRule&);

    NODELETE CSSStyleSheet* parentStyleSheet() const final;

    NODELETE CSSRule* parentRule() const final;

    [[nodiscard]] bool willMutate() final;
    void didMutate(MutationType) final;
    OptionalOrReference<CSSParserContext> cssParserContext() const final;

    StyleRuleType m_parentRuleType;
    WeakPtr<CSSRule> m_parentRule;
};

// element.style. The element traces it (ElementRareData) and it traces the element: it keeps its identity and
// expandos while the element lives, script that holds only the declaration keeps the element alive, and
// el.style.x = el is an ordinary cycle. The traced member is the only pointer to it (no weak pointer, so it is not on
// the GC's weak list); its property set only knows that it exists (MutableStyleProperties::setHasInlineCSSOMWrapper()).
class InlineCSSStyleProperties final : public PropertySetCSSStyleProperties {
    WEBCORE_MAKE_GC_ALLOCATED(InlineCSSStyleProperties);
public:
    static Ref<InlineCSSStyleProperties> create(MutableStyleProperties&, StyledElement&);
    ~InlineCSSStyleProperties();

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        PropertySetCSSStyleProperties::visitGCMembers(visitor);
        m_parentElement.visit(visitor, *this);
    }

private:
    InlineCSSStyleProperties(MutableStyleProperties&, StyledElement&);

    CSSStyleSheet* parentStyleSheet() const final;
    StyledElement* parentElement() const final { return m_parentElement.get(); }

    [[nodiscard]] bool willMutate() final;
    void didMutate(MutationType) final;
    OptionalOrReference<CSSParserContext> cssParserContext() const final;

    GCMember<StyledElement> m_parentElement; // Set once, by the constructor. Never null.
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_CSS_STYLE_DECLARATION(CSSStyleProperties, StyleDeclarationType::Style)
