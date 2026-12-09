/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "TypeConversions.h"

#include "JSTypeConversions.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/SlotVisitorMacros.h>
#include <wtf/Locker.h>

namespace WebCore {

// A node stored here is alive while JS can reach this object (see the class comment).
static Ref<Node> nodeOrCrash(Node* node)
{
    RELEASE_ASSERT(node);
    return *node;
}

Vector<KeyValuePair<String, Ref<Node>>> TypeConversions::testNodeRecord() const
{
    Locker locker { m_nodesLock };
    Vector<KeyValuePair<String, Ref<Node>>> result;
    for (auto& entry : m_nodeRecord)
        result.append({ entry.key, nodeOrCrash(entry.value.get()) });
    return result;
}

void TypeConversions::setTestNodeRecord(const Vector<KeyValuePair<String, Ref<Node>>>& value)
{
    auto record = WTF::map(value, [](auto& entry) {
        return KeyValuePair<String, WeakNode> { entry.key, WeakNode { entry.value.get() } };
    });
    Locker locker { m_nodesLock };
    m_nodeRecord = WTF::move(record);
}

auto TypeConversions::testUnion() const -> TestUnion
{
    Locker locker { m_nodesLock };
    if (m_unionNode)
        return nodeOrCrash(m_unionNode.get());
    return m_union;
}

void TypeConversions::setTestUnion(TestUnion&& value)
{
    Locker locker { m_nodesLock };
    if (auto* node = std::get_if<Ref<Node>>(&value)) {
        m_unionNode = node->get();
        m_union = String();
        return;
    }
    m_unionNode = nullptr;
    m_union = WTF::move(value);
}

auto TypeConversions::testDictionary() const -> Dictionary
{
    Locker locker { m_nodesLock };
    Dictionary result = m_testDictionary;
    if (m_testDictionaryUnionNode)
        result.unionValue = nodeOrCrash(m_testDictionaryUnionNode.get());
    return result;
}

void TypeConversions::setTestDictionary(Dictionary&& dictionary)
{
    Locker locker { m_nodesLock };
    if (auto* node = std::get_if<Ref<Node>>(&dictionary.unionValue)) {
        m_testDictionaryUnionNode = node->get();
        dictionary.unionValue = OtherDictionary { };
    } else
        m_testDictionaryUnionNode = nullptr;
    m_testDictionary = WTF::move(dictionary);
}

template<typename Visitor>
void TypeConversions::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    // Cannot ref on the GC thread.
    Locker locker { m_nodesLock };
    for (auto& entry : m_nodeRecord) {
        if (SUPPRESS_UNCOUNTED_LOCAL auto* node = entry.value.get())
            visitGCNode(visitor, *node);
    }
    if (SUPPRESS_UNCOUNTED_LOCAL auto* node = m_unionNode.get())
        visitGCNode(visitor, *node);
    if (SUPPRESS_UNCOUNTED_LOCAL auto* node = m_testDictionaryUnionNode.get())
        visitGCNode(visitor, *node);
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(TypeConversions);

template<typename Visitor>
void JSTypeConversions::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    SUPPRESS_UNCOUNTED_ARG wrapped().visitAdditionalChildrenInGCThread(visitor);
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSTypeConversions);

} // namespace WebCore
