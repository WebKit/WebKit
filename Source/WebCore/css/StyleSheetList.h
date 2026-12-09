/*
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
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

#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <wtf/Forward.h>
#include <wtf/Vector.h>

namespace WebCore {

class Document;
class Node;
class ShadowRoot;
class StyleSheet;
class CSSStyleSheet;

// A GC object (L2 C3): its main-world JS wrapper is its cell. Its owner (a document or a shadow root) traces it
// (m_styleSheetList) and it traces its owner, so styleSheets keeps its identity and expandos while the owner
// lives, script holding only the list keeps the owner alive (the list always reflects its owner's sheets),
// and owner.styleSheets.x = owner is collectible. Ref<StyleSheetList> is a pin of the list (GCObject::ref()).
class StyleSheetList final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(StyleSheetList);
public:
    using GCRootType = StyleSheetList;
    static Ref<StyleSheetList> create(Document&);
    static Ref<StyleSheetList> create(ShadowRoot&);
    ~StyleSheetList(); // At sweep, possibly after its owner's sweep. Out of line: Document and ShadowRoot are incomplete here.

    bool isSupportedPropertyIndex(unsigned index) const { return index < length(); }
    WEBCORE_EXPORT unsigned length() const;
    WEBCORE_EXPORT RefPtr<StyleSheet> item(unsigned index) const;

    RefPtr<CSSStyleSheet> namedItem(const AtomString&) const;
    bool isSupportedPropertyName(const AtomString&) const;
    NODELETE Vector<AtomString> supportedPropertyNames();

    NODELETE Node* ownerNode() const;

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        m_document.visit(visitor, *this);
        m_shadowRoot.visit(visitor, *this);
    }

private:
    explicit StyleSheetList(Document&);
    explicit StyleSheetList(ShadowRoot&);

    template<typename Func>
    auto callOnStyleSheets(NOESCAPE const Func&) const;

    // Exactly one is set, once, by the constructor.
    GCMember<Document> m_document;
    GCMember<ShadowRoot> m_shadowRoot;
};

} // namespace WebCore
