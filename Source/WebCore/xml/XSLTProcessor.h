/*
 * This file is part of the XSL implementation.
 *
 * Copyright (C) 2004, 2007, 2008 Apple, Inc. All rights reserved.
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

#if ENABLE(XSLT)

#include "Node.h"
#include "XSLStyleSheet.h"
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <libxml/parserInternals.h>
#include <libxslt/documents.h>
#include <wtf/HashMap.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

class Document;
class DocumentFragment;
class LocalFrame;

// GC allocated (GC DOM Phase 2): the object lives in its main-world JS wrapper cell, and
// Ref<XSLTProcessor> is a pin (Document::applyXSLTransform() holds one on the stack). The imported
// stylesheet node is a traced GCMember.
class XSLTProcessor final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(XSLTProcessor);
public:
    using GCRootType = XSLTProcessor;

    static Ref<XSLTProcessor> create() { return adoptRef(*new XSLTProcessor); }
    ~XSLTProcessor();

    void setXSLStyleSheet(RefPtr<XSLStyleSheet>&& styleSheet) { m_stylesheet = WTF::move(styleSheet); }
    bool transformToString(Node& source, String& resultMIMEType, String& resultString, String& resultEncoding);
    Ref<Document> createDocumentFromSource(const String& source, const String& sourceEncoding, const String& sourceMIMEType, Node* sourceNode, LocalFrame*);
    
    // DOM methods
    void importStylesheet(Node& style) { m_stylesheetRootNode.set(*this, &style); }
    RefPtr<DocumentFragment> transformToFragment(Document& callerDocument, Node& source, Document& ouputDocument);
    RefPtr<Document> transformToDocument(Document& callerDocument, Node& source);
    
    void setParameter(const String& namespaceURI, const String& localName, const String& value);
    String getParameter(const String& namespaceURI, const String& localName) const;
    void removeParameter(const String& namespaceURI, const String& localName);
    void clearParameters() { m_parameters.clear(); }

    void reset();

#if LIBXML_VERSION >= 21200
    static void parseErrorFunc(void* userData, const xmlError*);
#else
    static void parseErrorFunc(void* userData, xmlError*);
#endif
    NODELETE static void genericErrorFunc(void* userData, const char* msg, ...);
    
    // Only for libXSLT callbacks
    XSLStyleSheet* xslStylesheet() const LIFETIME_BOUND { return m_stylesheet.get(); }

    using ParameterMap = HashMap<String, String>;

    // GC thread (bound into s_gcTypeInfo).
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const { m_stylesheetRootNode.visit(visitor, *this); }

private:
    XSLTProcessor();

    // Not a node: XSLStyleSheet holds its owner node weakly. Set only for the duration of a
    // transform (transformToString() clears it), so it is not traced.
    RefPtr<XSLStyleSheet> m_stylesheet;
    GCMember<Node> m_stylesheetRootNode;
    ParameterMap m_parameters;
};

} // namespace WebCore

#endif // ENABLE(XSLT)
