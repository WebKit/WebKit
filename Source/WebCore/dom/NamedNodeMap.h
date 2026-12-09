/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003, 2004, 2005, 2006, 2008, 2010, 2013 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/Element.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>

namespace WebCore {

class Attr;
template<typename> class ExceptionOr;

// element.attributes. A GC object (like DOMTokenList, INTERFACE-CHANGES P4-H67 H6): its main-world JS wrapper is
// its cell. The element traces it (ElementRareData::m_attributeMap) and it traces the element, so the map keeps
// its identity and expandos while the element lives, the element lives while script holds the map, and
// el.x = el.attributes is collectible. Ref<NamedNodeMap> is a pin of the map (GCObject::ref()).
class NamedNodeMap final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(NamedNodeMap);
public:
    using GCRootType = NamedNodeMap;
    static Ref<NamedNodeMap> create(Element&);

    bool isSupportedPropertyIndex(unsigned index) const { return index < length(); }
    WEBCORE_EXPORT unsigned length() const;
    WEBCORE_EXPORT RefPtr<Attr> item(unsigned index) const;
    WEBCORE_EXPORT RefPtr<Attr> getNamedItem(const AtomString&) const;
    WEBCORE_EXPORT RefPtr<Attr> getNamedItemNS(const AtomString& namespaceURI, const AtomString& localName) const;
    WEBCORE_EXPORT ExceptionOr<RefPtr<Attr>> setNamedItem(Attr&);
    WEBCORE_EXPORT ExceptionOr<Ref<Attr>> removeNamedItem(const AtomString& name);
    WEBCORE_EXPORT ExceptionOr<Ref<Attr>> removeNamedItemNS(const AtomString& namespaceURI, const AtomString& localName);
    bool isSupportedPropertyName(const AtomString&) const;

    Vector<String> supportedPropertyNames() const;

    Element& element() const { return *m_element; }

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const { m_element.visit(visitor, *this); }

private:
    explicit NamedNodeMap(Element&);

    GCMember<Element> m_element; // Set once, by the constructor. Never null.
};

} // namespace WebCore
