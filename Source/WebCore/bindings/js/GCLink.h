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
    Traced,
    Untraced,
};

template<typename T, GCLinkPolicy> class NodeLink;

template<typename T, GCLinkPolicy policy = GCLinkPolicy::Traced>
class GCLink {
    WTF_MAKE_NONCOPYABLE(GCLink);
public:
    GCLink() = default;

    T* get() const
    {
        auto* pointer = loadFromMutator();
#if ASSERT_ENABLED
        if (pointer)
            RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not dereference edges to other GC cells");
#endif
        return pointer;
    }
    T* operator->() const { return get(); }
    explicit operator bool() const { return !!loadFromMutator(); }
    T* getWithoutLivenessCheck() const { return loadFromMutator(); }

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

    T* load() const { return std::atomic_ref<T*>(const_cast<T*&>(m_pointer)).load(std::memory_order_relaxed); }
    T* loadFromMutator() const { return m_pointer; }
    void store(T* value) { std::atomic_ref<T*>(m_pointer).store(value, std::memory_order_relaxed); }

    template<typename, GCLinkPolicy> friend class NodeLink;
    explicit GCLink(T* value)
        : m_pointer(value)
    {
    }

    T* m_pointer { nullptr };
};

} // namespace WebCore
