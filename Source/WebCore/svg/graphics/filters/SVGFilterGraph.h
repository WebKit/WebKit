/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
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

#include "SourceAlpha.h"
#include "SourceGraphic.h"
#include <WebCore/GCPersistent.h>
#include <WebCore/GCRootedContainers.h>
#include <wtf/text/AtomStringHash.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

template<typename NodeType>
struct SVGFilterGraphRefTraits {
    using StoredRef = Ref<NodeType>;
    using StoredPtr = RefPtr<NodeType>;
    using PassNode = Ref<NodeType>&&;
    using ReturnPtr = RefPtr<NodeType>;
    using NodeVector = Vector<Ref<NodeType>>;
    using StackVector = Vector<Ref<NodeType>>;

    static NodeType* toRaw(const StoredRef& node) { return node.ptr(); }
    static NodeType* toRaw(const StoredPtr& node) { return node.get(); }
    static NodeType& toRef(const StoredRef& node) { return node.get(); }
    static StoredRef toStoredRef(ReturnPtr&& node) { return node.releaseNonNull(); }
    static StoredRef makeKey(NodeType& node) { return { node }; }
    static NodeType& lookupKey(NodeType& node) { return node; }
};

template<typename NodeType>
struct SVGFilterGraphGCTraits {
    using StoredRef = GCPersistent<NodeType>;
    using StoredPtr = GCPersistent<NodeType>;
    using PassNode = NodeType&;
    using ReturnPtr = NodeType*;
    using NodeVector = Vector<GCPersistent<NodeType>>;
    using StackVector = GCRootedVector<NodeType*>;

    static NodeType* toRaw(const StoredRef& node) { return node.get(); }
    static NodeType* toRaw(NodeType* node) { return node; }
    static NodeType& toRef(const StoredRef& node) { return *node; }
    static StoredRef toStoredRef(NodeType* node) { return { node }; }
    static StoredRef makeKey(NodeType& node) { return { node }; }
    static NodeType* lookupKey(NodeType& node) { return &node; }
};

template<typename NodeType, typename Traits = SVGFilterGraphRefTraits<NodeType>>
class SVGFilterGraph {
public:
    using StoredRef = typename Traits::StoredRef;
    using StoredPtr = typename Traits::StoredPtr;
    using PassNode = typename Traits::PassNode;
    using ReturnPtr = typename Traits::ReturnPtr;
    using NodeVector = typename Traits::NodeVector;
    using StackVector = typename Traits::StackVector;

    virtual ~SVGFilterGraph() = default;

    virtual void addNamedNode(const AtomString& id, PassNode) = 0;
    virtual ReturnPtr getNamedNode(const AtomString& id) const = 0;

    std::optional<NodeVector> getNamedNodes(std::span<const AtomString> names) const
    {
        NodeVector nodes(ReserveCapacityTag { }, names.size());

        for (auto& name : names) {
            if (auto node = getNamedNode(name))
                nodes.append(Traits::toStoredRef(WTF::move(node)));
            else if (!isSourceName(name))
                return std::nullopt;
        }

        return nodes;
    }

    void setNodeInputs(NodeType& node, NodeVector&& inputs)
    {
        m_nodeInputs.set(Traits::makeKey(node), WTF::move(inputs));
    }

    NodeVector getNodeInputs(NodeType& node) const
    {
        return m_nodeInputs.get(Traits::lookupKey(node));
    }

    NodeVector nodes() const
    {
        return WTF::map(m_nodeInputs, [](auto& pair) -> StoredRef {
            return pair.key;
        });
    }

    NodeType* lastNode() const LIFETIME_BOUND { return m_lastNode.get(); }

    template<typename Callback>
    bool visit(NOESCAPE const Callback& callback)
    {
        ReturnPtr lastNode = m_lastNode.get();
        if (!lastNode)
            return false;

        StackVector stack;
        return visit(*lastNode, stack, 0, callback);
    }

protected:
    static bool isSourceName(const AtomString& name)
    {
        return name == SourceGraphic::effectName() || name == SourceAlpha::effectName();
    }

    template<typename Callback>
    bool visit(NodeType& node, StackVector& stack, unsigned level, NOESCAPE const Callback& callback)
    {
        // A cycle is detected.
        if (stack.findIf([&](auto& item) { return Traits::toRaw(item) == &node; }) != notFound)
            return false;

        if constexpr (std::is_pointer_v<typename StackVector::ValueType>)
            stack.append(&node);
        else
            stack.append(node);

        callback(node, level);

        for (auto& input : getNodeInputs(node)) {
            if (!visit(Traits::toRef(input), stack, level + 1, callback))
                return false;
        }

        ASSERT(!stack.isEmpty());
        ASSERT(Traits::toRaw(stack.last()) == &node);

        stack.removeLast();
        return true;
    }

    HashMap<AtomString, StoredRef> m_namedNodes;
    HashMap<StoredRef, NodeVector> m_nodeInputs;
    StoredPtr m_lastNode;
};

} // namespace WebCore
