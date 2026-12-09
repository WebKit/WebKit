/*
 * Copyright (C) 2007-2019 Apple Inc. All rights reserved.
 * Copyright (C) 2018 Yusuke Suzuki <utatane.tea@gmail.com>.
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

#pragma once

#include <WebCore/JSDOMBinding.h>
#include <WebCore/JSNode.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/ScriptWrappableInlines.h>
#include <WebCore/WebCoreOpaqueRoot.h>

namespace JSC::JSCastingHelpers {

template<>
struct InheritsTraits<WebCore::JSNode> {
    static constexpr std::optional<JSTypeRange> typeRange { { static_cast<JSType>(WebCore::JSNodeType), static_cast<JSType>(WebCore::JSNodeType + WebCore::JSNodeTypeMask) } };
    static_assert(std::numeric_limits<uint8_t>::max() == typeRange->last);
    template<typename From>
    static inline bool inherits(From* from)
    {
        return inheritsJSTypeImpl<WebCore::JSNode>(from, *typeRange);
    }
};

} // namespace JSC::JSCastingHelpers

namespace WebCore {

WEBCORE_EXPORT JSDOMGlobalObject* globalObjectForNode(Node&, JSDOMGlobalObject*);

// A node is its own main-world wrapper (phase3-spec §10.1). toJS and toJSNewlyCreated are generated
// (JSNode.h and its subclasses: toJSGCObject), which reach exposeNode() for an unexposed node and
// getOrCreateOutOfLineNodeWrapper() in isolated worlds (JSDOMGCWrapper.h).

// Exposes the node in the main-world realm of the given document. Like the refcounted
// createNodeWrapperInDocumentRealmSlowCase, it bypasses globalObjectForNode().
void exposeNodeInDocumentRealmSlowCase(Node&, Document&);

inline void ensureWrapperForAdoptedNodeWithForeignGlobalObjectIfNeeded(Node& node, Document& oldDocument, Document& newDocument)
{
    if (node.isGCExposed())
        return;
    if (&oldDocument.contextDocument() == &newDocument.contextDocument())
        return;
    exposeNodeInDocumentRealmSlowCase(node, oldDocument);
}

#if ASSERT_ENABLED
// The JS class this node's wrapper must have, from its node type and, for elements, the make_names.pl tables
// (expectedJSClassInfoFor<Namespace>Element). The JS class is fixed by the C++ class
// (WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER), and exposure asserts that the two agree (phase3-spec §3.3).
const JSC::ClassInfo* expectedJSClassInfoForNode(const Node&);
#endif

ALWAYS_INLINE JSC::JSValue JSNode::nodeType(JSC::JSGlobalObject&) const
{
    return JSC::jsNumber(static_cast<uint8_t>(type()) & JSNodeTypeMask);
}

} // namespace WebCore
