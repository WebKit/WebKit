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

#include <WebCore/GCMember.h>
#include <atomic>

namespace WebCore {

enum class GCLinkPolicy : uint8_t {
    Traced, // visited, barriered on non-null stores
    Untraced, // a plain word: not visited, no barrier
};

template<typename T, GCLinkPolicy> class NodeLink; // dom/NodeLink.h

// A raw pointer from a GC object to another GC object, with a per-field tracing policy (phase3-spec §2.2,
// N4). It works for any GC owner; node tree links wrap it in NodeLink (dom/NodeLink.h). Unlike
// GCMember it has no tag bits and no refcounted kind: the word is always a T*, so code that reads the
// field at a fixed offset (DOMJIT) keeps working, and any thread may read it with a relaxed load.
//
// An untraced link must point to a cell that something else keeps alive whenever the owner is marked
// (previous sibling, last child); verifyEmbedderTracing checks that every such word points to a marked cell.
template<typename T, GCLinkPolicy policy = GCLinkPolicy::Traced>
class GCLink {
    WTF_MAKE_NONCOPYABLE(GCLink);
public:
    GCLink() = default; // all-zero: valid in a zeroed body

    T* get() const
    {
        auto* pointer = loadFromMutator();
#if ASSERT_ENABLED
        // phase3-spec §7.1 rule 1: a GC destructor must not follow a link to another cell, which may be swept.
        if (pointer && isInGCDestructor())
            RELEASE_ASSERT(gcCellIsLiveForDebugging(cellFor(*pointer)));
#endif
        return pointer;
    }
    T* operator->() const { return get(); }
    explicit operator bool() const { return !!loadFromMutator(); }
    // No Debug liveness check, which needs T complete (NodeLink does its own, dom/NodeLink.h).
    T* getWithoutLivenessCheck() const { return loadFromMutator(); }

    // `ownerCell` is the cell that contains the link, `heap` its heap. Store, then barrier.
    void set(JSC::Heap& heap, JSC::JSCell* ownerCell, T* value)
    {
        store(value);
        if constexpr (policy != GCLinkPolicy::Untraced) {
            if (value)
                heap.writeBarrier(ownerCell);
        } else {
            UNUSED_PARAM(heap);
            UNUSED_PARAM(ownerCell);
        }
    }
    void set(GCOwner owner, T* value) { set(owner.heap(), owner.cell(), value); }

    // GC thread. A no-op unless Traced.
    template<typename Visitor> void visit(Visitor& visitor) const
    {
        if constexpr (policy == GCLinkPolicy::Traced) {
            if (auto* pointer = load())
                visitor.appendUnbarriered(cellFor(*pointer));
        } else
            UNUSED_PARAM(visitor);
    }

    static constexpr ptrdiff_t offsetOfPointer() { return 0; }

private:
    static JSC::JSCell* cellFor(T& referent)
    {
        if constexpr (IsGCAllocated<T>)
            return gcCell(referent);
        else {
            static_assert(GCMemberTraits<T>::kind != GCMemberKind::RefCounted, "A GCLink must point to a GC object");
            return GCMemberTraits<T>::gcCellForGCObject(referent);
        }
    }

    // The GC thread's read: relaxed, because the mutator may store at the same time.
    T* load() const { return std::atomic_ref<T*>(const_cast<T*&>(m_pointer)).load(std::memory_order_relaxed); }
    // The owner's thread (the mutator) is the only one that stores, so its own reads never race with a store: a plain
    // load, like JSC's WriteBarrier<T>::get(). It compiles to the same instruction as the relaxed load, but the compiler
    // may combine it with other loads of the field (it never merges atomic loads: `if (n->firstChild()) return
    // n->firstChild();` loaded the link twice). A GC destructor reads the links of a dead cell, which nothing stores to.
    T* loadFromMutator() const { return m_pointer; }
    void store(T* value) { std::atomic_ref<T*>(m_pointer).store(value, std::memory_order_relaxed); }

    template<typename, GCLinkPolicy> friend class NodeLink;
    // NodeLink's InitializingNewCell constructor (dom/NodeLink.h): the store, without the barrier.
    explicit GCLink(T* value)
        : m_pointer(value)
    {
    }

    T* m_pointer { nullptr };
};

} // namespace WebCore
