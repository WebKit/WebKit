/*
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2008, 2012 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/CSSProperty.h>
#include <WebCore/CSSPropertyNames.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCObject.h>
#include <wtf/CheckedRef.h>

namespace WebCore {

class CSSRule;
class CSSRuleList;
class CSSStyleSheet;
class CSSValue;
class DeprecatedCSSOMValue;
class Element;
class MutableStyleProperties;
class Settings;
class StyleProperties;
class StyledElement;

template<typename> class ExceptionOr;

enum class StyleDeclarationType : uint8_t {
    Style,
    FontFace,
    Page,
    PositionTry,
    Function
};

// A GC object (GC DOM Phase 5, INTERFACE-CHANGES P5-L1S): every declaration lives in its own JS cell, which is
// its main-world wrapper. Ref<CSSStyleDeclaration> is a pin (GCObject::ref()). Who keeps a declaration alive:
// - an element's inline style (InlineCSSStyleProperties): the element traces it (ElementRareData), and it
//   traces the element, so element.style keeps its identity and expandos while the element lives;
// - getComputedStyle() (CSSComputedStyleDeclaration): only JS; it traces its element;
// - a CSS rule's style or descriptors (StyleRuleCSSStyleProperties, PropertySetCSSDescriptors): the rule holds
//   it weakly, and once exposed it is a conditional root, alive while the rule's opaque root is (as its JS
//   wrapper was), so rule.style.x = rule (or = a node) stays collectable;
// - a standalone declaration (MutableStyleProperties::ensureCSSStyleProperties()): JS and pins only.
// A property set holds its declaration weakly (the GC clears the pointer when the declaration dies).
class CSSStyleDeclaration : public GCObjectAndCanMakeWeakPtr<CSSStyleDeclaration> {
    WTF_MAKE_NONCOPYABLE(CSSStyleDeclaration);
    WEBCORE_MAKE_GC_ALLOCATED(CSSStyleDeclaration);
public:
    using GCRootType = CSSStyleDeclaration;

    virtual ~CSSStyleDeclaration();

    virtual StyleDeclarationType styleDeclarationType() const = 0;

    virtual StyledElement* parentElement() const { return nullptr; }
    virtual CSSRule* parentRule() const = 0;
    virtual CSSRuleList* cssRules() const = 0;
    virtual String cssText() const = 0;
    virtual ExceptionOr<void> setCssText(const String&) = 0;
    virtual unsigned length() const = 0;
    virtual String item(unsigned index) const = 0;
    bool isSupportedPropertyIndex(unsigned index) const { return index < length(); }
    virtual RefPtr<DeprecatedCSSOMValue> getPropertyCSSValue(const String& propertyName) = 0;
    virtual String getPropertyValue(const String& propertyName) = 0;
    virtual String getPropertyPriority(const String& propertyName) = 0;
    virtual String getPropertyShorthand(const String& propertyName) = 0;
    virtual bool isPropertyImplicit(const String& propertyName) = 0;
    virtual ExceptionOr<void> setProperty(const String& propertyName, const String& value, const String& priority) = 0;
    virtual ExceptionOr<String> removeProperty(const String& propertyName) = 0;

    virtual CSSStyleSheet* parentStyleSheet() const { return nullptr; }

    virtual const Settings* settings() const;

    // GC thread, possibly on a zeroed body. Each class's visitGCMembers() calls its base class's.
    template<typename Visitor> void visitGCMembers(Visitor&) const { }

protected:
    CSSStyleDeclaration();
};

} // namespace WebCore

#define SPECIALIZE_TYPE_TRAITS_CSS_STYLE_DECLARATION(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ToValueTypeName) \
    static bool isType(const WebCore::CSSStyleDeclaration& declaration) { return declaration.styleDeclarationType() == WebCore::predicate; } \
SPECIALIZE_TYPE_TRAITS_END()
