/*
 * Copyright (C) 2007-2021 Apple Inc. All rights reserved.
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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#include "config.h"
#include "JSNode.h"

#include "Attr.h"
#include "CDATASection.h"
#include "Comment.h"
#include "Document.h"
#include "DocumentFragment.h"
#include "DocumentType.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLCanvasElement.h"
#include "HTMLElement.h"
#include "HTMLNames.h"
#include "JSAttr.h"
#include "JSCDATASection.h"
#include "JSComment.h"
#include "JSDOMBinding.h"
#include "JSDOMWindowCustom.h"
#include "JSDocument.h"
#include "JSDocumentFragment.h"
#include "JSDocumentType.h"
#include "JSEventListener.h"
#include "JSHTMLElement.h"
#include "JSHTMLElementWrapperFactory.h"
#include "JSMathMLElementWrapperFactory.h"
#include "JSProcessingInstruction.h"
#include "JSSVGElementWrapperFactory.h"
#include "JSShadowRoot.h"
#include "JSText.h"
#include "LocalDOMWindow.h"
#include "MathMLElement.h"
#include "Node.h"
#include "ProcessingInstruction.h"
#include "RegisteredEventListener.h"
#include "SVGElement.h"
#include "ShadowRoot.h"
#include "Text.h"
#include "WebCoreOpaqueRootInlines.h"

#include "HTMLDocument.h"
#include "JSDOMGCWrapper.h"
#include "JSHTMLDocument.h"
#include "JSXMLDocument.h"
#include "XMLDocument.h"

namespace WebCore {

using namespace JSC;
using namespace HTMLNames;

JSDOMGlobalObject* globalObjectForNode(Node& node, JSDOMGlobalObject* globalObject)
{
    // window is owned by node's document, which outlives this call.
    SUPPRESS_UNCOUNTED_LOCAL auto* window = globalObject->worldIsNormal() ? node.document().window() : nullptr;
    if (window && window->cachedMainWorldGlobalObject() == globalObject) [[likely]]
        return globalObject;

    // node keeps its document alive.
    SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG if (auto* documentGlobalObject = toJSDOMGlobalObject(node.document(), globalObject->world()))
        return documentGlobalObject;
    return globalObject;
}

static void createWindowWrapperFirst(JSDOMGlobalObject& globalObject, Document& document)
{
    if (RefPtr window = document.window())
        toJS(&globalObject, *window);
}

NEVER_INLINE JSObject* exposeNode(JSDOMGlobalObject& globalObject, Node& node)
{
    ASSERT(globalObject.world().isNormal());
    auto* cell = gcCell(node);
    if (node.isGCExposed())
        return asObject(cell);
    if (auto* document = dynamicDowncast<Document>(node)) [[unlikely]] {
        createWindowWrapperFirst(globalObject, *document);
        if (node.isGCExposed())
            return asObject(cell);
    }
    return exposeGCObject(*globalObjectForNode(node, &globalObject), cell, static_cast<const GCObject&>(node));
}

JSObject* getOrCreateOutOfLineNodeWrapper(JSDOMGlobalObject& globalObject, Node& node)
{
    auto& world = globalObject.world();
    ASSERT(!world.isNormal());
    auto* cell = gcCell(node);
    if (auto* wrapper = getCachedGCWrapper(world, cell))
        return wrapper;
    if (auto* document = dynamicDowncast<Document>(node)) [[unlikely]] {
        createWindowWrapperFirst(globalObject, *document);
        if (auto* wrapper = getCachedGCWrapper(world, cell))
            return wrapper;
    }
    return getOrCreateOutOfLineGCWrapper(*globalObjectForNode(node, &globalObject), cell);
}

void exposeNodeInDocumentRealmSlowCase(Node& node, Document& document)
{
    ASSERT(!node.isGCExposed());

    // FIXME: This only preserves the realm for the main world.
    auto* globalObject = [&] -> JSDOMGlobalObject* {
        auto& contextDocument = document.contextDocument();
        if (RefPtr frame = contextDocument.frame())
            return &mainWorldGlobalObject(*frame);
        if (RefPtr window = contextDocument.window())
            return window->cachedMainWorldGlobalObject();
        return nullptr;
    }();
    if (!globalObject)
        return;

    JSLockHolder lock(globalObject);
    exposeGCObject(*globalObject, gcCell(node), static_cast<const GCObject&>(node));
}

#if ASSERT_ENABLED
const ClassInfo* expectedJSClassInfoForNode(const Node& node)
{
    switch (node.nodeType()) {
    case NodeType::Element:
        if (auto* element = dynamicDowncast<HTMLElement>(node))
            return expectedJSClassInfoForHTMLElement(*element);
        if (auto* element = dynamicDowncast<SVGElement>(node))
            return expectedJSClassInfoForSVGElement(*element);
#if ENABLE(MATHML)
        if (auto* element = dynamicDowncast<MathMLElement>(node))
            return expectedJSClassInfoForMathMLElement(*element);
#endif
        return JSElement::info();
    case NodeType::Attribute:
        return JSAttr::info();
    case NodeType::Text:
        return JSText::info();
    case NodeType::CDATASection:
        return JSCDATASection::info();
    case NodeType::ProcessingInstruction:
        return JSProcessingInstruction::info();
    case NodeType::Comment:
        return JSComment::info();
    case NodeType::Document:
        if (is<HTMLDocument>(node))
            return JSHTMLDocument::info();
        if (is<XMLDocument>(node))
            return JSXMLDocument::info();
        return JSDocument::info();
    case NodeType::DocumentType:
        return JSDocumentType::info();
    case NodeType::DocumentFragment:
        if (node.isShadowRoot())
            return JSShadowRoot::info();
        return JSDocumentFragment::info();
    }
    return JSNode::info();
}
#endif // ASSERT_ENABLED

void createAttrWrapperInElementRealmSlowCase(Attr& attr, Element& element)
{
    ASSERT(!attr.isGCExposed());

    // FIXME: This only preserves the realm for the main world.
    if (!element.isGCExposed())
        return;

    auto* globalObject = downcast<JSDOMGlobalObject>(gcCell(element)->structure()->realm());
    JSLockHolder lock(globalObject);
    exposeGCObject(*globalObject, gcCell(attr), static_cast<const GCObject&>(attr));
}

bool isNodeInDocumentRealm(Node& node, Document& document)
{
    // A node that is not exposed yet is exposed in its document's realm.
    if (!node.isGCExposed())
        return true;
    auto* globalObject = dynamicDowncast<JSDOMWindowBase>(gcCell(node)->structure()->realm());
    return globalObject && &globalObject->wrapped() == document.contextDocument().window();
}

} // namespace WebCore
