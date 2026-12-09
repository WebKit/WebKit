/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <bit>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <wtf/Assertions.h>

namespace WebCore {

class Document;
class HTMLCanvasElement;
class Node;

// Either a pointer added to the GC's opaque-root set, or (forNode) a node, which is a GC object: adding a node form marks
// the node's cell (visitGCNode), and checking one tests that mark (isGCNodeMarked). A node's cell mark stands for its
// whole shadow-including tree (INTERFACE-CHANGES P5-L2). The node form is a tagged pointer (bit 0); opaque-root pointers
// are object addresses, so their bit 0 is clear.
class WebCoreOpaqueRoot {
public:
    template<typename T>
        requires (!std::same_as<T, void>)
    explicit WebCoreOpaqueRoot(T* pointer)
        : m_bits(std::bit_cast<uintptr_t>(static_cast<void*>(pointer)))
    {
        // A node is not an opaque root: use forNode(), visitGCNode() or isGCNodeMarked() (INTERFACE-CHANGES P5-L2C6).
        static_assert(!std::is_base_of_v<Node, std::remove_cv_t<T>>, "A node has no opaque root; use WebCoreOpaqueRoot::forNode()");
        ASSERT(!(m_bits & nodeTag));
    }

    WebCoreOpaqueRoot(std::nullptr_t) { }

    static WebCoreOpaqueRoot forNode(const Node& node)
    {
        auto bits = std::bit_cast<uintptr_t>(&node);
        ASSERT(!(bits & nodeTag));
        return WebCoreOpaqueRoot { NodeBits, bits | nodeTag };
    }

    bool isNull() const { return !m_bits; }
    bool isNode() const { return m_bits & nodeTag; }

    Node* node() const
    {
        ASSERT(isNode());
        return std::bit_cast<Node*>(m_bits & ~nodeTag);
    }

    // The opaque-root pointer. Not for a node form (use isNull() to test for null).
    void* pointer() const
    {
        ASSERT(!isNode());
        return std::bit_cast<void*>(m_bits);
    }

private:
    static constexpr uintptr_t nodeTag = 1;

    enum NodeBitsTag { NodeBits };
    WebCoreOpaqueRoot(NodeBitsTag, uintptr_t bits)
        : m_bits(bits)
    {
    }

    uintptr_t m_bits { 0 };
};

// A node has no opaque root (INTERFACE-CHANGES P5-L2C6): "keep node N alive" is visitGCNode(), "alive while node N's tree
// lives" is isGCNodeMarked(), and a root that is only sometimes a node is WebCoreOpaqueRoot::forNode(). These are deleted
// rather than removed so that a node argument is a compile error instead of silently binding to another overload:
// root(ScriptExecutionContext*) for a Document, root(CanvasBase*) for an HTMLCanvasElement.
WebCoreOpaqueRoot root(const Node*) = delete;
WebCoreOpaqueRoot root(const Document*) = delete;
WebCoreOpaqueRoot root(const HTMLCanvasElement*) = delete;

template<typename Visitor>
inline void addWebCoreOpaqueRoot(Visitor&, WebCoreOpaqueRoot);

template<typename Visitor, typename ImplType>
inline void addWebCoreOpaqueRoot(Visitor&, ImplType*);

template<typename Visitor, typename ImplType>
inline void addWebCoreOpaqueRoot(Visitor&, ImplType&);

template<typename Visitor>
inline bool containsWebCoreOpaqueRoot(Visitor&, WebCoreOpaqueRoot);

template<typename Visitor, typename ImplType>
inline bool containsWebCoreOpaqueRoot(Visitor&, ImplType&);

template<typename Visitor, typename ImplType>
inline bool containsWebCoreOpaqueRoot(Visitor&, ImplType*);

} // namespace WebCore
