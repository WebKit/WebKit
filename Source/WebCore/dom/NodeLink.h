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

#pragma once

#include <WebCore/GCLink.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCPersistent.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/Noncopyable.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>

namespace JSC {
class Heap;
class JSCell;
}

namespace WebCore {

class Node;

WEBCORE_EXPORT extern JSC::Heap* nodeHeap;

ALWAYS_INLINE JSC::JSCell* gcCellForNode(const Node& node)
{
    return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&node) - 16);
}

ALWAYS_INLINE GCOwner nodeGCOwner(const Node& node)
{
    return GCOwner(*gcCellForNode(node));
}

#if ASSERT_ENABLED
template<typename T> ALWAYS_INLINE void checkNodeLinkReferentIsLive(T* pointer)
{
    if (pointer)
        RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not dereference edges to other GC cells");
}
#endif

ALWAYS_INLINE void nodeWriteBarrier(const Node& node)
{
    nodeHeap->writeBarrier(gcCellForNode(node));
}

template<typename T, GCLinkPolicy policy = GCLinkPolicy::Traced>
class NodeLink {
    WTF_MAKE_NONCOPYABLE(NodeLink);
public:
    NodeLink() = default;
    ALWAYS_INLINE NodeLink(const Node& owner, T* value)
    {
        set(owner, value);
    }

    ALWAYS_INLINE T* get() const
    {
        auto* pointer = m_link.getWithoutLivenessCheck();
#if ASSERT_ENABLED
        checkNodeLinkReferentIsLive(pointer);
#endif
        return pointer;
    }
    ALWAYS_INLINE operator T*() const { return get(); }
    ALWAYS_INLINE T* operator->() const { return get(); }
    ALWAYS_INLINE T& operator*() const
    {
        auto* pointer = get();
        ASSERT(pointer);
        return *pointer;
    }
    ALWAYS_INLINE explicit operator bool() const { return !!get(); }

    ALWAYS_INLINE void set(const Node& owner, T* value)
    {
        m_link.set(*nodeHeap, gcCellForNode(owner), value);
    }

    ALWAYS_INLINE void set(const Node& owner, std::nullptr_t)
    {
        set(owner, static_cast<T*>(nullptr));
    }

    template<typename Visitor> void visit(Visitor& visitor) const { m_link.visit(visitor); }

    static constexpr ptrdiff_t offsetOfPointer() { return 0; }

private:
    friend class Node;
    enum InitializingNewCellTag { InitializingNewCell };
    ALWAYS_INLINE NodeLink(InitializingNewCellTag, const Node& owner, T* value)
        : m_link(value)
    {
#if ASSERT_ENABLED
        ASSERT_WITH_MESSAGE(!value || gcCellForNode(owner)->cellState() == JSC::CellState::DefinitelyWhite,
            "A GC visited the new node's cell before Node::Node: does a node constructor's argument allocate GC objects?");
#else
        UNUSED_PARAM(owner);
#endif
    }

    GCLink<T, policy> m_link;
};

template<typename Key, typename T>
class NodeMemberMap {
    WTF_MAKE_NONCOPYABLE(NodeMemberMap);
public:
    NodeMemberMap() = default;

    T* get(const Key& key) const
    {
        return m_map.get(key);
    }

    template<typename Functor> T& ensure(const Node& owner, const Key& key, NOESCAPE Functor&& create)
    {
        if (auto* value = get(key))
            return *value;
        T& value = create();
        {
            Locker locker { nodeGCOwner(owner).lock() };
            m_map.add(key, &value);
        }
        nodeWriteBarrier(owner);
        return value;
    }

    bool contains(const Key& key) const { return m_map.contains(key); }

    void set(const Node& owner, const Key& key, T& value)
    {
        {
            Locker locker { nodeGCOwner(owner).lock() };
            m_map.set(key, &value);
        }
        nodeWriteBarrier(owner);
    }

    void remove(const Node& owner, const Key& key)
    {
        Locker locker { nodeGCOwner(owner).lock() };
        m_map.remove(key);
    }

    void clear(const Node& owner)
    {
        Locker locker { nodeGCOwner(owner).lock() };
        m_map.clear();
    }

    Vector<GCPersistent<T>> values() const
    {
        Vector<GCPersistent<T>> result;
        result.reserveInitialCapacity(m_map.size());
        for (auto& value : m_map.values())
            result.append(*value);
        return result;
    }

    template<typename Functor> void forEach(NOESCAPE Functor&& functor) const
    {
        for (auto& entry : m_map)
            functor(entry.key, *entry.value);
    }

    template<typename Visitor> void visit(Visitor& visitor, const Node& owner) const
    {
        Locker locker { nodeGCOwner(owner).lock() };
        for (auto* value : m_map.values())
            visitor.appendUnbarriered(gcCell(*value));
    }

private:
    HashMap<Key, T*> m_map;
};

template<typename T> class NodeMemberSetEntry {
public:
    NodeMemberSetEntry(T& object)
        : m_ptr(&object)
    {
    }

    NodeMemberSetEntry(WTF::HashTableDeletedValueType)
        : m_ptr(deletedValue())
    {
    }

    NodeMemberSetEntry(WTF::HashTableEmptyValueType)
        : m_ptr(nullptr)
    {
    }

    bool isHashTableDeletedValue() const { return m_ptr == deletedValue(); }
    bool isHashTableEmptyValue() const { return !m_ptr; }

    T* operator->() const { return m_ptr; }
    T* ptr() const { return m_ptr; }
    T& get() const { return *m_ptr; }
    operator T&() const { return *m_ptr; }

    friend bool operator==(const NodeMemberSetEntry&, const NodeMemberSetEntry&) = default;

private:
    static T* deletedValue() { return std::bit_cast<T*>(static_cast<uintptr_t>(-1)); }
    T* m_ptr;
};

} // namespace WebCore

namespace WTF {

template<typename T> struct DefaultHash<WebCore::NodeMemberSetEntry<T>> {
    static unsigned hash(const WebCore::NodeMemberSetEntry<T>& key) { return PtrHash<T*>::hash(key.ptr()); }
    static bool equal(const WebCore::NodeMemberSetEntry<T>& a, const WebCore::NodeMemberSetEntry<T>& b) { return a.ptr() == b.ptr(); }
    static constexpr bool safeToCompareToEmptyOrDeleted = true;
};

template<typename T> struct HashTraits<WebCore::NodeMemberSetEntry<T>> : SimpleClassHashTraits<WebCore::NodeMemberSetEntry<T>> {
    using Value = WebCore::NodeMemberSetEntry<T>;
    static constexpr bool emptyValueIsZero = true;
    static Value emptyValue() { return HashTableEmptyValue; }
    template<typename> static void constructEmptyValue(Value& slot) { new (NotNull, std::addressof(slot)) Value(HashTableEmptyValue); }
    static constexpr bool hasIsEmptyValueFunction = true;
    static bool isEmptyValue(const Value& value) { return value.isHashTableEmptyValue(); }

    using PeekType = T*;
    static PeekType peek(const Value& value) { return value.ptr(); }
    static PeekType peek(std::nullptr_t) { return nullptr; }

    using TakeType = T*;
    static TakeType take(Value&& value) { return isEmptyValue(value) ? nullptr : value.ptr(); }
};

} // namespace WTF

namespace WebCore {

template<typename T>
class NodeMemberOrderedSet {
    WTF_MAKE_NONCOPYABLE(NodeMemberOrderedSet);
public:
    using Set = OrderedHashSet<NodeMemberSetEntry<T>>;

    NodeMemberOrderedSet() = default;

    const Set& set() const LIFETIME_BOUND { return m_set; }
    auto begin() const { return m_set.begin(); }
    auto end() const { return m_set.end(); }
    bool isEmpty() const { return m_set.isEmpty(); }
    unsigned size() const { return m_set.size(); }
    bool contains(T& value) const { return m_set.contains(value); }
    T& last() const { return m_set.last().get(); }

    bool add(const Node& owner, T& value)
    {
        bool isNewEntry;
        {
            Locker locker { nodeGCOwner(owner).lock() };
            isNewEntry = m_set.add(value).isNewEntry;
        }
        nodeWriteBarrier(owner);
        return isNewEntry;
    }

    bool remove(const Node& owner, T& value)
    {
        Locker locker { nodeGCOwner(owner).lock() };
        return m_set.remove(value);
    }

    void clear(const Node& owner)
    {
        Locker locker { nodeGCOwner(owner).lock() };
        m_set.clear();
    }

    template<typename Visitor> void visit(Visitor& visitor, const Node& owner) const
    {
        Locker locker { nodeGCOwner(owner).lock() };
        for (auto& value : m_set)
            visitor.appendUnbarriered(gcCell(value.get()));
    }

private:
    Set m_set;
};

} // namespace WebCore
