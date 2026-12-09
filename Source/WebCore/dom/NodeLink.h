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

#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/Noncopyable.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>

#include <WebCore/GCLink.h>
#include <WebCore/GCMember.h>

namespace JSC {
class Heap;
class JSCell;
}

namespace WebCore {

class Node;

// Members whose owner is a node (phase3-spec §2.2, §13) that have no generic GC form: tree links (NodeLink) and
// the node-owned map and ordered set. Other node-owned members use the generic forms: GCMember / GCMemberVector
// (a strong, traced edge; the owner is the node), GCOwnedRef (a back-pointer to the owner) and WeakPtr (a cache).

// The heap of commonVM(), the only heap that holds nodes (both iOS WebThread threads use it). Set when
// commonVM() is created. The node barrier uses it instead of cell->vm(), which is a branch on the precise
// bit and a block header load (phase3-spec §4.4).
WEBCORE_EXPORT extern JSC::Heap* g_nodeHeap;

// Node is the GC root of every node class and the first base of each, so its cell is node - 16.
ALWAYS_INLINE JSC::JSCell* gcCellForNode(const Node& node)
{
    return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&node) - 16);
}

// The GCOwner of a member that lives in `node`'s cell. Node may be incomplete here, so this must not go through
// GCOwner's IsGCAllocated constructor (concept satisfaction is cached per TU, INTERFACE-CHANGES P3R-11).
ALWAYS_INLINE GCOwner nodeGCOwner(const Node& node)
{
    return GCOwner(*gcCellForNode(node));
}

#if ASSERT_ENABLED
// phase3-spec §7.1 rule 1 for node links: a GC destructor must not follow them to a cell that may
// be swept. T may be incomplete in the headers that read links inline (Node.h, Element.h), so this does not go
// through GCMemberTraits: every node class and every GC root is at cell + 16, and a TreeScope at a fixed offset.
template<typename T> ALWAYS_INLINE void checkNodeLinkReferentIsLive(T* pointer)
{
    if (!pointer || !isInGCDestructor())
        return;
    constexpr uintptr_t offset = std::is_same_v<std::remove_cv_t<T>, TreeScope> ? treeScopeOffsetInRoot + 16 : 16;
    RELEASE_ASSERT(gcCellIsLiveForDebugging(std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(pointer) - offset)));
}
#endif

// The write barrier for a store into `node`'s cell (store, then barrier).
ALWAYS_INLINE void nodeWriteBarrier(const Node& node)
{
    g_nodeHeap->writeBarrier(gcCellForNode(node));
}

// A tree link (parent, siblings, children, shadow root, host, tree scope): a GCLink<T>. The pointer is a raw
// T* at offset 0, so DOMJIT loads it at the field's offset, and any trace function may read it with a relaxed
// load. The accessors are always inlined, so node code compiles to plain loads and stores. Policies: Traced;
// Untraced (previous sibling, last child, shadow-including root).
//
// Not a plain GCLink, because the tree links are the hottest node members and are read inline in headers where
// T, and Node itself, are incomplete (Node.h, ContainerNode.h, TreeScope.h):
// - set() barriers through g_nodeHeap and node - 16, not GCOwner (whose heap() is a load from the cell's block,
//   and whose constructor needs Node complete);
// - the Debug liveness check works on an incomplete T (checkNodeLinkReferentIsLive), where GCLink's needs T
//   complete;
// - it reads like the CheckedPtr it replaced (implicit T*, release-asserting operator*).
template<typename T, GCLinkPolicy policy = GCLinkPolicy::Traced>
class NodeLink {
    WTF_MAKE_NONCOPYABLE(NodeLink);
public:
    NodeLink() = default;
    // For member initializers of the owner's constructor; the same as set(owner, value) on a null link.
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
    // Release-asserts non-null, as CheckedPtr's operator* does.
    ALWAYS_INLINE T& operator*() const
    {
        auto* pointer = get();
        RELEASE_ASSERT(pointer);
        return *pointer;
    }
    ALWAYS_INLINE explicit operator bool() const { return !!get(); }

    // `owner` is the node that contains the link.
    ALWAYS_INLINE void set(const Node& owner, T* value)
    {
        m_link.set(*g_nodeHeap, gcCellForNode(owner), value);
    }

    ALWAYS_INLINE void set(const Node& owner, std::nullptr_t)
    {
        set(owner, static_cast<T*>(nullptr));
    }

    // GC thread. A no-op unless Traced.
    template<typename Visitor> void visit(Visitor& visitor) const { m_link.visit(visitor); }

    static constexpr ptrdiff_t offsetOfPointer() { return 0; }

private:
    friend class Node;
    enum InitializingNewCellTag { InitializingNewCell };
    // Node::Node only (m_treeScope): the store, without the barrier. The allocation wrote a DefinitelyWhite header, and
    // between it and this store nothing reached a safepoint or stored the cell anywhere, so no collector visited the
    // cell. A visit is the only thing that makes a cell PossiblyBlack, and the barrier acts only on a PossiblyBlack cell
    // (Heap::writeBarrier(); writeBarrierSlowPath() rechecks after its fence), so it would do nothing. The DFG elides
    // barriers on new objects by the same argument. (The fence of the slow path is Node::Node's to make.)
    // If a nested allocation in the new-initializer's arguments did reach a safepoint, the store is still safe: the
    // referent is the constructor's `document` argument, which the caller holds at every such safepoint, so that GC
    // marked it (and promoted it with the cell). The Debug check below asks for the stricter condition.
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

// A map from keys to strong references, in memory a node owns (Document::m_cssCanvasElements): a
// HashMap<Key, T*> traced by the owner; mutations take the owner's cell lock, which the GC thread takes to
// visit it, and a store is followed by the owner's write barrier.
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
        Ref<T> value = create();
        T* result = value.ptr(); // Kept alive by the map.
        {
            Locker locker { nodeGCOwner(owner).lock() };
            m_map.add(key, value.ptr());
        }
        nodeWriteBarrier(owner);
        return *result;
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

    Vector<Ref<T>> values() const
    {
        Vector<Ref<T>> result;
        result.reserveInitialCapacity(m_map.size());
        for (auto& value : m_map.values()) {
            result.append(*value);
        }
        return result;
    }

    // Calls functor(const Key&, T&) for each entry; the functor must not mutate the map.
    template<typename Functor> void forEach(NOESCAPE Functor&& functor) const
    {
        for (auto& entry : m_map) {
            functor(entry.key, *entry.value);
        }
    }

    // GC thread.
    template<typename Visitor> void visit(Visitor& visitor, const Node& owner) const
    {
        Locker locker { nodeGCOwner(owner).lock() };
        for (auto* value : m_map.values())
            visitor.appendUnbarriered(gcCell(*value));
    }

private:
    HashMap<Key, T*> m_map;
};

// An entry of a NodeMemberOrderedSet: a raw reference with Ref-like accessors, so that the set reads
// like an OrderedHashSet<Ref<T>>. The owner traces it. A copy is a plain pointer: code that keeps an entry across
// a GC, or past a mutation of the set, must protect it.
template<typename T> class NodeMemberSetEntry {
public:
    NodeMemberSetEntry(T& object) : m_ptr(&object) { }
    NodeMemberSetEntry(WTF::HashTableDeletedValueType) : m_ptr(deletedValue()) { }
    NodeMemberSetEntry(WTF::HashTableEmptyValueType) : m_ptr(nullptr) { }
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

    // A taken value is protected: the owner no longer traces it.
    using TakeType = RefPtr<T>;
    static TakeType take(Value&& value) { return isEmptyValue(value) ? nullptr : RefPtr<T>(value.ptr()); }
};

} // namespace WTF

namespace WebCore {

// An insertion-ordered set of strong references, in memory a node owns (a document's top layer, popover and
// open dialog lists): an OrderedHashSet<NodeMemberSetEntry<T>> traced by the owner; mutations take the owner's
// cell lock, which the GC thread takes to visit it, and an insertion is followed by the owner's write barrier.
// Iteration yields Ref<T>-like entries (->, get(), ptr()), in insertion order, and the set is a bidirectional
// range (std::views::reverse).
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

    // Returns whether value was added (it was not in the set).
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

    // Returns whether value was in the set.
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

    // GC thread.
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
