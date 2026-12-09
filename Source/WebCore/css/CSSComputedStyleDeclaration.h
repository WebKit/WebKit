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
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class MutableStyleProperties;

// A GC object (CSSStyleDeclaration.h) that traces its element (and, for a user agent part, the host
// passed to getComputedStyle()): nothing else holds it, so it is collected with its last JS reference.
class CSSComputedStyleDeclaration final : public CSSStyleProperties {
    WEBCORE_MAKE_GC_ALLOCATED(CSSComputedStyleDeclaration);
public:

    enum class AllowVisited : bool { No, Yes };
    NODELETE WEBCORE_EXPORT static Ref<CSSComputedStyleDeclaration> create(Element&, AllowVisited);
    NODELETE static Ref<CSSComputedStyleDeclaration> create(Element&, const std::optional<Style::PseudoElementIdentifier>&);
    // For a user agent part's backing element: the wrapper marks the host (the element passed to
    // getComputedStyle()), whose wrapper exists, instead of the backing element.
    NODELETE static Ref<CSSComputedStyleDeclaration> createForUserAgentPart(Element& backingElement, Element& host);
    NODELETE static Ref<CSSComputedStyleDeclaration> createEmpty(Element&);

    WEBCORE_EXPORT virtual ~CSSComputedStyleDeclaration();

    String getPropertyValue(CSSPropertyID) const;

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        CSSStyleProperties::visitGCMembers(visitor);
        m_element.visit(visitor, *this);
        m_host.visit(visitor, *this);
    }

private:
    enum class IsEmpty : bool { No, Yes };
    CSSComputedStyleDeclaration(Element&, AllowVisited);
    CSSComputedStyleDeclaration(Element&, IsEmpty);
    CSSComputedStyleDeclaration(Element&, const std::optional<Style::PseudoElementIdentifier>&);
    CSSComputedStyleDeclaration(Element& backingElement, Element& host);

    // CSSOM functions. Don't make these public.
    NODELETE CSSRule* parentRule() const final;
    NODELETE CSSRuleList* cssRules() const final;
    unsigned length() const final;
    String item(unsigned index) const final;
    RefPtr<DeprecatedCSSOMValue> getPropertyCSSValue(const String& propertyName) final;
    String getPropertyValue(const String& propertyName) final;
    NODELETE String getPropertyPriority(const String& propertyName) final;
    NODELETE String getPropertyShorthand(const String& propertyName) final;
    NODELETE bool isPropertyImplicit(const String& propertyName) final;
    ExceptionOr<void> setProperty(const String& propertyName, const String& value, const String& priority) final;
    ExceptionOr<String> removeProperty(const String& propertyName) final;
    NODELETE String cssText() const final;
    ExceptionOr<void> setCssText(const String&) final;
    String getPropertyValueInternal(CSSPropertyID) final;
    ExceptionOr<void> setPropertyInternal(CSSPropertyID, const String& value, IsImportant) final;
    Ref<MutableStyleProperties> copyProperties() const final;

    RefPtr<Element> element() const { return m_element.get(); }

    NODELETE const Settings* settings() const final;
    const FixedVector<CSSPropertyID>& exposedComputedCSSPropertyIDs() const;

    Style::Extractor extractor() const;

    GCMember<Element> m_element; // Set once, by the constructor. Never null.
    GCMember<Element> m_host; // Only for user agent parts: the element passed to getComputedStyle().
    std::optional<Style::PseudoElementIdentifier> m_pseudoElementIdentifier { std::nullopt };
    bool m_isEmpty { false };
    bool m_allowVisitedStyle { false };
};

} // namespace WebCore
