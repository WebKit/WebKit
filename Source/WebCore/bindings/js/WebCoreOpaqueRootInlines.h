/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <WebCore/JSNodeCustom.h>
#include <WebCore/Node.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/WebCoreOpaqueRoot.h>

namespace WebCore {

template<typename Visitor>
ALWAYS_INLINE void assertVisitorCollectsNodeHeap(Visitor& visitor)
{
#if ASSERT_ENABLED
    ASSERT(nodeHeap);
    ASSERT(&visitor.collector() == &nodeHeap->collector());
#else
    UNUSED_PARAM(visitor);
#endif
}

template<typename Visitor>
ALWAYS_INLINE void visitGCNode(Visitor& visitor, const Node* node)
{
    if (!node)
        return;
    assertVisitorCollectsNodeHeap(visitor);
    visitor.appendUnbarriered(gcCellForNode(*node));
}

template<typename Visitor>
ALWAYS_INLINE void visitGCNode(Visitor& visitor, const Node& node)
{
    visitGCNode(visitor, &node);
}

template<typename Visitor>
ALWAYS_INLINE bool isGCNodeMarked(Visitor& visitor, const Node* node)
{
    if (!node)
        return false;
    assertVisitorCollectsNodeHeap(visitor);
    return visitor.isMarked(gcCellForNode(*node));
}

template<typename Visitor>
ALWAYS_INLINE bool isGCNodeMarked(Visitor& visitor, const Node& node)
{
    return isGCNodeMarked(visitor, &node);
}

template<typename Visitor>
ALWAYS_INLINE void addWebCoreOpaqueRoot(Visitor& visitor, WebCoreOpaqueRoot root)
{
    if (root.isNode()) [[unlikely]] {
        visitGCNode(visitor, root.node());
        return;
    }
    visitor.addOpaqueRoot(root.pointer());
}

template<typename Visitor, typename ImplType>
ALWAYS_INLINE void addWebCoreOpaqueRoot(Visitor& visitor, ImplType* impl)
{
    static_assert(!std::is_base_of_v<Node, std::remove_cv_t<ImplType>>, "A node has no opaque root; use visitGCNode()");
    addWebCoreOpaqueRoot(visitor, root(impl));
}

template<typename Visitor, typename ImplType>
ALWAYS_INLINE void addWebCoreOpaqueRoot(Visitor& visitor, ImplType& impl)
{
    static_assert(!std::is_base_of_v<Node, std::remove_cv_t<ImplType>>, "A node has no opaque root; use visitGCNode()");
    addWebCoreOpaqueRoot(visitor, &impl);
}

template<typename Visitor>
ALWAYS_INLINE bool containsWebCoreOpaqueRoot(Visitor& visitor, WebCoreOpaqueRoot root)
{
    if (root.isNode()) [[unlikely]]
        return isGCNodeMarked(visitor, root.node());
    return visitor.containsOpaqueRoot(root.pointer());
}

template<typename Visitor, typename ImplType>
ALWAYS_INLINE bool containsWebCoreOpaqueRoot(Visitor& visitor, ImplType& impl)
{
    static_assert(!std::is_base_of_v<Node, std::remove_cv_t<ImplType>>, "A node has no opaque root; use isGCNodeMarked()");
    return containsWebCoreOpaqueRoot(visitor, root(&impl));
}

template<typename Visitor, typename ImplType>
ALWAYS_INLINE bool containsWebCoreOpaqueRoot(Visitor& visitor, ImplType* impl)
{
    static_assert(!std::is_base_of_v<Node, std::remove_cv_t<ImplType>>, "A node has no opaque root; use isGCNodeMarked()");
    return containsWebCoreOpaqueRoot(visitor, root(impl));
}

} // namespace WebCore
