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

#include <span>
#include <wtf/Compiler.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/Noncopyable.h>
#include <wtf/Ref.h>
#include <wtf/TypeCasts.h>
#include <wtf/Vector.h>

namespace WebCore {

class GCDOMHeap;
class Node;

// GC DOM: a vector of nodes that roots its elements without pinning them (Phase 5 P5-pins). It replaces
// Vector<Ref<Node>, N> (NodeVector) in stack frames: the children collected for an insertion or a removal, the
// post-insertion notification targets. Script can run while such a vector is alive (mutation events, the removal
// steps of the old parent), so an element may be removed from the tree, and the vector may be its only holder.
//
// How the elements stay alive:
//  - In the inline buffer, they are in the stack frame that holds the vector, which the GC scans conservatively at
//    every collection (as it scans a GCKeepAliveRef). Hence the vector must be a local, a parameter or a temporary
//    (WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW, and a Debug check that the vector is on the current thread's stack); it must not
//    be a member of an object on the heap.
//  - Once the vector has gone out of line, its buffer is in fastMalloc memory, which the GC does not scan. The
//    vector then registers itself with the node heap (GCDOMHeap::m_rootedNodeVectors), and the "Dpin" constraint
//    marks every element precisely, with the world stopped, at every fixpoint (GreyedByExecution, as for the pin
//    list). The registration lasts until the vector is destroyed, even if the vector shrinks back to its inline
//    buffer; marking the elements of a registered vector is correct wherever its buffer is.
// Registration is the slow path of a growth past the inline capacity (99.5% of NodeVectors never get there, see
// webkit.org/b/80706), so the common case has no pin, no pin-list append and no registration.
//
// The elements are GCRootedRef<Node>: a raw reference with the Ref surface (get(), ptr(), ->, T&). They cannot be
// copied out of the vector (a lambda capture or a heap container must take a Ref or a GCMember); a raw Node& or
// Node* taken from an element is a raw pointer, which keeps the node alive only until its last use (H1).
template<typename T>
class GCRootedRef {
public:
    ALWAYS_INLINE GCRootedRef(T& object)
        : m_ptr(&object)
    {
    }
    GCRootedRef(GCRootedRef&&) = default;
    GCRootedRef& operator=(GCRootedRef&&) = default;
    GCRootedRef(const GCRootedRef&) = delete;
    GCRootedRef& operator=(const GCRootedRef&) = delete;

    T& get() const { return *m_ptr; }
    T* ptr() const RETURNS_NONNULL { return m_ptr; }
    T* operator->() const { return m_ptr; }
    T& operator*() const { return *m_ptr; }
    operator T&() const { return *m_ptr; }

    friend bool operator==(const GCRootedRef& a, const GCRootedRef& b) { return a.m_ptr == b.m_ptr; }

private:
    T* m_ptr;
};

class GCRootedNodeVectorBase {
    WTF_MAKE_NONCOPYABLE(GCRootedNodeVectorBase);
public:
    using Element = GCRootedRef<Node>;

protected:
    using ElementsFunction = std::span<const Element> (*)(const GCRootedNodeVectorBase&);

    ALWAYS_INLINE explicit GCRootedNodeVectorBase(ElementsFunction elements)
        : m_elements(elements)
    {
#if ASSERT_ENABLED
        assertIsOnCurrentThreadStack(this);
#endif
    }
    ~GCRootedNodeVectorBase() = default;

    ALWAYS_INLINE void registerIfOutOfLine(bool isOutOfLine)
    {
        if (isOutOfLine && !m_heap) [[unlikely]]
            registerWithHeap();
    }
    ALWAYS_INLINE void unregisterIfRegistered()
    {
        if (m_heap) [[unlikely]]
            unregisterFromHeap();
    }

private:
    friend class GCDOMHeap;

    // The node heap (g_nodeHeap's GCDOMHeap). Main thread (or the web thread), like every node mutation.
    WEBCORE_EXPORT void registerWithHeap();
    WEBCORE_EXPORT void unregisterFromHeap();
#if ASSERT_ENABLED
    WEBCORE_EXPORT static void assertIsOnCurrentThreadStack(const void*);
#endif

    std::span<const Element> elements() const { return m_elements(*this); }

    ElementsFunction m_elements;
    GCDOMHeap* m_heap { nullptr }; // Non-null while registered.
    GCRootedNodeVectorBase* m_previous { nullptr };
    GCRootedNodeVectorBase* m_next { nullptr };
};

template<size_t inlineCapacity>
class GCRootedNodeVector final : public GCRootedNodeVectorBase {
    // Placement new: ExceptionOr<NodeVector> and std::optional construct it in place (on the stack).
    WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW;
public:
    using Element = GCRootedNodeVectorBase::Element;
    using ValueType = Element;
    using value_type = Element;
    using iterator = Element*;
    using const_iterator = const Element*;

    GCRootedNodeVector()
        : GCRootedNodeVectorBase(&elementsOf)
    {
    }

    GCRootedNodeVector(ReserveCapacityTag, size_t capacity)
        : GCRootedNodeVectorBase(&elementsOf)
    {
        reserveInitialCapacity(capacity);
    }

    // The moved-from vector stays registered if it was (and is empty).
    GCRootedNodeVector(GCRootedNodeVector&& other)
        : GCRootedNodeVectorBase(&elementsOf)
        , m_vector(WTF::move(other.m_vector))
    {
        didGrow();
    }

    GCRootedNodeVector& operator=(GCRootedNodeVector&& other)
    {
        m_vector = WTF::move(other.m_vector);
        didGrow();
        return *this;
    }

    ~GCRootedNodeVector()
    {
        // Unregister while the buffer is still there; nothing can collect in between.
        unregisterIfRegistered();
    }

    size_t size() const { return m_vector.size(); }
    bool isEmpty() const { return m_vector.isEmpty(); }

    Element& operator[](size_t i) LIFETIME_BOUND { return m_vector[i]; }
    const Element& operator[](size_t i) const LIFETIME_BOUND { return m_vector[i]; }
    Element& at(size_t i) LIFETIME_BOUND { return m_vector.at(i); }
    const Element& at(size_t i) const LIFETIME_BOUND { return m_vector.at(i); }
    Element& first() LIFETIME_BOUND { return m_vector.first(); }
    const Element& first() const LIFETIME_BOUND { return m_vector.first(); }
    Element& last() LIFETIME_BOUND { return m_vector.last(); }
    const Element& last() const LIFETIME_BOUND { return m_vector.last(); }

    iterator begin() LIFETIME_BOUND { return m_vector.begin(); }
    iterator end() LIFETIME_BOUND { return m_vector.end(); }
    const_iterator begin() const LIFETIME_BOUND { return m_vector.begin(); }
    const_iterator end() const LIFETIME_BOUND { return m_vector.end(); }

    std::span<const Element> span() const LIFETIME_BOUND { return m_vector.span(); }

    ALWAYS_INLINE void append(Node& node)
    {
        m_vector.append(Element { node });
        didGrow();
    }

    // The Ref's pin ends here; the vector keeps the node alive from now on.
    template<typename U, typename PtrTraits, typename RefDerefTraits> requires std::is_convertible_v<U*, Node*>
    ALWAYS_INLINE void append(Ref<U, PtrTraits, RefDerefTraits>&& reference)
    {
        append(reference.get());
    }

    void insert(size_t position, Node& node)
    {
        m_vector.insert(position, Element { node });
        didGrow();
    }

    void reserveCapacity(size_t capacity)
    {
        m_vector.reserveCapacity(capacity);
        didGrow();
    }

    void reserveInitialCapacity(size_t capacity)
    {
        m_vector.reserveInitialCapacity(capacity);
        didGrow();
    }

    void removeAt(size_t position) { m_vector.removeAt(position); }
    void removeLast() { m_vector.removeLast(); }
    void clear() { m_vector.clear(); }

    bool contains(const Node& node) const
    {
        for (auto& element : m_vector) {
            if (element.ptr() == &node)
                return true;
        }
        return false;
    }

private:
    static std::span<const Element> elementsOf(const GCRootedNodeVectorBase& base)
    {
        return static_cast<const GCRootedNodeVector&>(base).m_vector.span();
    }

    // Right after every operation that can move the elements to a heap buffer, before anything can collect.
    ALWAYS_INLINE void didGrow() { registerIfOutOfLine(m_vector.capacity() > inlineCapacity); }

    Vector<Element, inlineCapacity> m_vector;
};

} // namespace WebCore

namespace WTF {

template<typename P> struct VectorTraits<WebCore::GCRootedRef<P>> : SimpleClassVectorTraits { };

// `Ref node = vector[i];` pins the node, as it did when the vector held Refs.
template<typename T> Ref(const WebCore::GCRootedRef<T>&) -> Ref<T, RawPtrTraits<T>, DefaultRefDerefTraits<T>>;
template<typename T> ALWAYS_INLINE Ref<T> protect(const WebCore::GCRootedRef<T>& reference) { return Ref<T>(reference.get()); }

// Casts of an element: the Ref forms, without a pin.
template<typename ExpectedType, typename ArgType>
inline bool is(const WebCore::GCRootedRef<ArgType>& source) { return is<ExpectedType>(source.get()); }

template<typename Target, typename Source>
inline match_constness_t<Source, Target>& downcast(const WebCore::GCRootedRef<Source>& source) { return downcast<Target>(source.get()); }

template<typename Target, typename Source>
inline match_constness_t<Source, Target>* dynamicDowncast(const WebCore::GCRootedRef<Source>& source) { return dynamicDowncast<Target>(source.get()); }

template<typename Target, typename Source>
inline match_constness_t<Source, Target>& uncheckedDowncast(const WebCore::GCRootedRef<Source>& source) { return uncheckedDowncast<Target>(source.get()); }

} // namespace WTF
