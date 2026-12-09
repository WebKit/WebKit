/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2008, 2016 Apple Inc. All rights reserved.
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

#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <WebCore/XMLDocument.h>

namespace WebCore {

// A GC object (L2 C3): its main-world JS wrapper is its cell. The document traces it (Document::m_implementation)
// and it traces the document, so document.implementation keeps its identity and expandos while the document
// lives, script holding only the implementation keeps the document alive, and doc.implementation.x = doc is
// collectible. Ref<DOMImplementation> is a pin of the implementation (GCObject::ref()), which traces the document.
class DOMImplementation final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(DOMImplementation);
public:
    using GCRootType = DOMImplementation;
    static Ref<DOMImplementation> create(Document&);

    Document& document() { return *m_document; }

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const { m_document.visit(visitor, *this); }

    WEBCORE_EXPORT ExceptionOr<Ref<DocumentType>> createDocumentType(const AtomString& qualifiedName, const String& publicId, const String& systemId);
    WEBCORE_EXPORT ExceptionOr<Ref<XMLDocument>> createDocument(const AtomString& namespaceURI, const AtomString& qualifiedName, DocumentType*);
    WEBCORE_EXPORT Ref<HTMLDocument> createHTMLDocument(String&& title);
    static bool hasFeature() { return true; }

    static Ref<Document> createDocument(const String& contentType, LocalFrame*, const Settings&, const URL&, std::optional<ScriptExecutionContextIdentifier> = std::nullopt);

private:
    explicit DOMImplementation(Document&);

    GCMember<Document> m_document; // The owner. Set once, by the constructor. Never null.
};

} // namespace WebCore
