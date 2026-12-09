/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2007, 2008, 2009, 2013 Apple Inc. All rights reserved.
 *           (C) 2007 Eric Seidel (eric@webkit.org)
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
#include "NamedNodeMap.h"

#include "Attr.h"
#include "ElementInlines.h"
#include "HTMLElement.h"
#include "JSNamedNodeMap.h"

namespace WebCore {

using namespace HTMLNames;

WEBCORE_MAKE_GC_ALLOCATED_IMPL(NamedNodeMap);

// The element's rare data holds it in a GCMember: GCMember<NamedNodeMap> must be the traced kind (P3R-11).
static_assert(GCMemberTraits<NamedNodeMap>::kind == GCMemberKind::GC);

Ref<NamedNodeMap> NamedNodeMap::create(Element& element)
{
    return adoptRef(*new NamedNodeMap(element));
}

NamedNodeMap::NamedNodeMap(Element& element)
{
    didConstructGCRoot(this);
    m_element.set(*this, element);
}

RefPtr<Attr> NamedNodeMap::getNamedItem(const AtomString& name) const
{
    return element().getAttributeNode(name);
}

bool NamedNodeMap::isSupportedPropertyName(const AtomString& name) const
{
    return element().hasAttribute(name);
}

RefPtr<Attr> NamedNodeMap::getNamedItemNS(const AtomString& namespaceURI, const AtomString& localName) const
{
    return element().getAttributeNodeNS(namespaceURI, localName);
}

ExceptionOr<Ref<Attr>> NamedNodeMap::removeNamedItem(const AtomString& name)
{
    auto& element = *m_element;
    if (!element.hasAttributes())
        return Exception { ExceptionCode::NotFoundError };
    auto index = element.findAttributeIndexByName(name, shouldIgnoreAttributeCase(element));
    if (index == ElementData::attributeNotFound)
        return Exception { ExceptionCode::NotFoundError };
    return element.detachAttribute(index);
}

Vector<String> NamedNodeMap::supportedPropertyNames() const
{
    auto& element = *m_element;
    Vector<String> names = element.getAttributeNames();
    if (is<HTMLElement>(element) && element.document().isHTMLDocument()) {
        names.removeAllMatching([](String& name) {
            for (auto character : StringView { name }.codeUnits()) {
                if (isASCIIUpper(character))
                    return true;
            }
            return false;
        });
    }
    return names;
}

ExceptionOr<Ref<Attr>> NamedNodeMap::removeNamedItemNS(const AtomString& namespaceURI, const AtomString& localName)
{
    auto& element = *m_element;
    if (!element.hasAttributes())
        return Exception { ExceptionCode::NotFoundError };
    auto index = element.findAttributeIndexByName(QualifiedName { nullAtom(), localName, namespaceURI });
    if (index == ElementData::attributeNotFound)
        return Exception { ExceptionCode::NotFoundError };
    return element.detachAttribute(index);
}

ExceptionOr<RefPtr<Attr>> NamedNodeMap::setNamedItem(Attr& attr)
{
    return element().setAttributeNode(attr);
}

RefPtr<Attr> NamedNodeMap::item(unsigned index) const
{
    if (index >= length())
        return nullptr;
    GCKeepAliveRef element = *m_element;
    return element->ensureAttr(element->attributeAt(index).name());
}

unsigned NamedNodeMap::length() const
{
    auto& element = *m_element;
    if (!element.hasAttributes())
        return 0;
    return element.attributeCount();
}

} // namespace WebCore
