/*
 * Copyright (C) 2004 Zack Rusin <zack@kde.org>
 * Copyright (C) 2004-2019 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA
 * 02110-1301  USA
 */

#pragma once

#include "StyleExtractor.h"
#include <WebCore/CSSStyleProperties.h>
#include <WebCore/PseudoElementIdentifier.h>
#include <WebCore/RenderStyleConstants.h>
#include <wtf/FixedVector.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class Element;
class MutableStyleProperties;

class CSSComputedStyleDeclaration final : public CSSStyleProperties, public RefCounted<CSSComputedStyleDeclaration> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(CSSComputedStyleDeclaration, WEBCORE_EXPORT);
public:
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    enum class AllowVisited : bool { No, Yes };
    NODELETE WEBCORE_EXPORT static Ref<CSSComputedStyleDeclaration> create(Element&, AllowVisited);
    NODELETE static Ref<CSSComputedStyleDeclaration> create(Element&, const std::optional<Style::PseudoElementIdentifier>&);
    NODELETE static Ref<CSSComputedStyleDeclaration> createEmpty(Element&);

    WEBCORE_EXPORT virtual ~CSSComputedStyleDeclaration();

    RefPtr<StringImpl> getPropertyValue(CSSPropertyID) const;

private:
    enum class IsEmpty : bool { No, Yes };
    CSSComputedStyleDeclaration(Element&, AllowVisited);
    CSSComputedStyleDeclaration(Element&, IsEmpty);
    CSSComputedStyleDeclaration(Element&, const std::optional<Style::PseudoElementIdentifier>&);

    // CSSOM functions. Don't make these public.
    NODELETE CSSRule* parentRule() const final;
    NODELETE CSSRuleList* cssRules() const final;
    unsigned length() const final;
    RefPtr<StringImpl> item(unsigned index) const final;
    RefPtr<DeprecatedCSSOMValue> getPropertyCSSValue(StringImpl* propertyName) final;
    RefPtr<StringImpl> getPropertyValue(StringImpl* propertyName) final;
    NODELETE RefPtr<StringImpl> getPropertyPriority(StringImpl* propertyName) final;
    NODELETE RefPtr<StringImpl> getPropertyShorthand(StringImpl* propertyName) final;
    NODELETE bool isPropertyImplicit(StringImpl* propertyName) final;
    ExceptionOr<void> setProperty(StringImpl* propertyName, StringImpl* value, StringImpl* priority) final;
    ExceptionOr<RefPtr<StringImpl>> removeProperty(StringImpl* propertyName) final;
    NODELETE RefPtr<StringImpl> cssText() const final;
    ExceptionOr<void> setCssText(StringImpl*) final;
    RefPtr<StringImpl> getPropertyValueInternal(CSSPropertyID) final;
    ExceptionOr<void> setPropertyInternal(CSSPropertyID, StringImpl* value, IsImportant) final;
    Ref<MutableStyleProperties> copyProperties() const final;

    Element& element() const LIFETIME_BOUND { return m_element; }

    NODELETE const Settings* settings() const final;
    const FixedVector<CSSPropertyID>& exposedComputedCSSPropertyIDs() const;

    Style::Extractor extractor() const;

    const Ref<Element> m_element;
    std::optional<Style::PseudoElementIdentifier> m_pseudoElementIdentifier { std::nullopt };
    bool m_isEmpty { false };
    bool m_allowVisitedStyle { false };
};

} // namespace WebCore
