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
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/GCObject.h>
#include <span>
#include <type_traits>
#include <utility>
#include <wtf/Assertions.h>
#include <wtf/Compiler.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/Noncopyable.h>

namespace WebCore {

template<typename Owner, typename Data>
class GCOwnedRefScope {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCOwnedRefScope);
public:
    ALWAYS_INLINE GCOwnedRefScope(Owner& owner, Data& data)
        : m_owner(&owner)
        , m_data(&data)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRefScope owner must be a GC-allocated type");
    }

    ALWAYS_INLINE GCOwnedRefScope(GCOwnedRefScope&& other)
        : m_owner(std::exchange(other.m_owner, nullptr))
        , m_data(other.m_data)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRefScope owner must be a GC-allocated type");
    }
    GCOwnedRefScope& operator=(GCOwnedRefScope&&) = delete;

    ALWAYS_INLINE ~GCOwnedRefScope()
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRefScope owner must be a GC-allocated type");
        gcKeepAliveHere(m_owner);
    }

    ALWAYS_INLINE Data* operator->() const LIFETIME_BOUND { return m_data; }
    ALWAYS_INLINE Data& operator*() const LIFETIME_BOUND { return *m_data; }
    ALWAYS_INLINE Data& get() const LIFETIME_BOUND { return *m_data; }
    ALWAYS_INLINE Data* ptr() const LIFETIME_BOUND { return m_data; }

    ALWAYS_INLINE operator Data&() const & LIFETIME_BOUND { return *m_data; }
    operator Data&() const && = delete;

    ALWAYS_INLINE Owner& owner() const { return *m_owner; }

private:
    Owner* m_owner;
    Data* m_data;
};

template<typename Owner, typename Data>
using GCOwnedDataScope = GCOwnedRefScope<Owner, Data>;

template<typename Owner, typename Data>
class GCOwnedPtrScope {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCOwnedPtrScope);
public:
    ALWAYS_INLINE GCOwnedPtrScope(Owner& owner, Data* data)
        : m_owner(data ? &owner : nullptr)
        , m_data(data)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedPtrScope owner must be a GC-allocated type");
    }

    ALWAYS_INLINE GCOwnedPtrScope(GCOwnedPtrScope&& other)
        : m_owner(std::exchange(other.m_owner, nullptr))
        , m_data(std::exchange(other.m_data, nullptr))
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedPtrScope owner must be a GC-allocated type");
    }
    GCOwnedPtrScope& operator=(GCOwnedPtrScope&&) = delete;

    ALWAYS_INLINE ~GCOwnedPtrScope()
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedPtrScope owner must be a GC-allocated type");
        gcKeepAliveHere(m_owner);
    }

    ALWAYS_INLINE explicit operator bool() const { return !!m_data; }
    ALWAYS_INLINE bool operator!() const { return !m_data; }

    ALWAYS_INLINE Data* operator->() const LIFETIME_BOUND { ASSERT(m_data); return m_data; }
    ALWAYS_INLINE Data& operator*() const LIFETIME_BOUND { ASSERT(m_data); return *m_data; }
    ALWAYS_INLINE Data* get() const LIFETIME_BOUND { return m_data; }

    ALWAYS_INLINE operator Data*() const & LIFETIME_BOUND { return m_data; }
    operator Data*() const && = delete;

    ALWAYS_INLINE Owner* owner() const { return m_owner; }

private:
    Owner* m_owner;
    Data* m_data;
};

template<typename Owner, typename T>
class GCOwnedSpan {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCOwnedSpan);
public:
    ALWAYS_INLINE GCOwnedSpan(Owner& owner, std::span<T> span)
        : m_owner(&owner)
        , m_span(span)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedSpan owner must be a GC-allocated type");
    }

    ALWAYS_INLINE GCOwnedSpan(GCOwnedSpan&& other)
        : m_owner(std::exchange(other.m_owner, nullptr))
        , m_span(other.m_span)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedSpan owner must be a GC-allocated type");
    }
    GCOwnedSpan& operator=(GCOwnedSpan&&) = delete;

    ALWAYS_INLINE ~GCOwnedSpan()
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedSpan owner must be a GC-allocated type");
        gcKeepAliveHere(m_owner);
    }

    ALWAYS_INLINE auto begin() const LIFETIME_BOUND { return m_span.begin(); }
    ALWAYS_INLINE auto end() const LIFETIME_BOUND { return m_span.end(); }
    ALWAYS_INLINE size_t size() const { return m_span.size(); }
    ALWAYS_INLINE bool empty() const { return m_span.empty(); }
    ALWAYS_INLINE bool isEmpty() const { return m_span.empty(); }
    ALWAYS_INLINE T* data() const LIFETIME_BOUND { return m_span.data(); }
    ALWAYS_INLINE T& operator[](size_t index) const LIFETIME_BOUND { return m_span[index]; }
    ALWAYS_INLINE T& front() const LIFETIME_BOUND { return m_span.front(); }
    ALWAYS_INLINE T& back() const LIFETIME_BOUND { return m_span.back(); }

    ALWAYS_INLINE std::span<T> span() const & LIFETIME_BOUND { return m_span; }
    std::span<T> span() const && = delete;

    ALWAYS_INLINE GCOwnedSpan subspan(size_t offset, size_t count = std::dynamic_extent) const
    {
        return { *m_owner, m_span.subspan(offset, count) };
    }

    ALWAYS_INLINE Owner& owner() const { return *m_owner; }

private:
    Owner* m_owner;
    std::span<T> m_span;
};

template<typename Owner, typename Container>
class GCOwnedRange {
    WTF_FORBID_HEAP_ALLOCATION;
    WTF_MAKE_NONCOPYABLE(GCOwnedRange);
public:
    ALWAYS_INLINE GCOwnedRange(Owner& owner, Container& container)
        : m_owner(&owner)
        , m_container(&container)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRange owner must be a GC-allocated type");
    }

    ALWAYS_INLINE GCOwnedRange(GCOwnedRange&& other)
        : m_owner(std::exchange(other.m_owner, nullptr))
        , m_container(other.m_container)
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRange owner must be a GC-allocated type");
    }
    GCOwnedRange& operator=(GCOwnedRange&&) = delete;

    ALWAYS_INLINE ~GCOwnedRange()
    {
        static_assert(IsGCAllocatedOrGCBase<Owner>, "GCOwnedRange owner must be a GC-allocated type");
        gcKeepAliveHere(m_owner);
    }

    ALWAYS_INLINE auto begin() const LIFETIME_BOUND { return m_container->begin(); }
    ALWAYS_INLINE auto end() const LIFETIME_BOUND { return m_container->end(); }
    ALWAYS_INLINE auto size() const requires requires(Container& c) { c.size(); } { return m_container->size(); }
    ALWAYS_INLINE bool isEmpty() const requires requires(Container& c) { c.isEmpty(); } { return m_container->isEmpty(); }
    ALWAYS_INLINE auto computeSize() const requires requires(Container& c) { c.computeSize(); } { return m_container->computeSize(); }
    ALWAYS_INLINE bool computeIsEmpty() const requires requires(Container& c) { c.computeIsEmpty(); } { return m_container->computeIsEmpty(); }
    ALWAYS_INLINE decltype(auto) operator[](size_t index) const LIFETIME_BOUND requires requires(Container& c, size_t i) { c[i]; } { return (*m_container)[index]; }

    ALWAYS_INLINE Container& container() const & LIFETIME_BOUND { return *m_container; }
    Container& container() const && = delete;

    ALWAYS_INLINE Owner& owner() const { return *m_owner; }

private:
    Owner* m_owner;
    Container* m_container;
};

} // namespace WebCore
