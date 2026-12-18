/*
 * Copyright (C) 2026 Igalia S.L.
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

#if USE(VULKAN)
#include "VulkanVolk.h"
#include <cstddef>
#include <type_traits>
#include <utility>
#include <wtf/Noncopyable.h>
#include <wtf/StdLibExtras.h>

namespace WebCore {
namespace Vulkan {

//
// Keeps track of the structures before and after a structure in a "pNext"
// chain, so that the chain can be fixed up when one of them is moved to
// another address, or destroyed. Every Vulkan structure starts with the
// same "sType" and "pNext" members as VkBaseOutStructure, which is used to
// write "pNext" without knowing the actual structure type.
//
class StructureChainLink {
    WTF_MAKE_NONCOPYABLE(StructureChainLink)

public:
    explicit StructureChainLink(VkBaseOutStructure* structure)
        : m_structure(structure)
    {
    }

    // Joins the neighbors, so that destroying a structure does not cut the chain.
    ~StructureChainLink()
    {
        unlink();
    }

    const VkBaseOutStructure* nextStructure() const { return m_next ? m_next->m_structure : nullptr; }

    // Takes the place of another structure, whose contents were copied into this one.
    void takeLinks(StructureChainLink& other)
    {
        ASSERT(!m_previous && !m_next);
        m_previous = std::exchange(other.m_previous, nullptr);
        m_next = std::exchange(other.m_next, nullptr);
        if (m_previous)
            m_previous->setNext(this);
        if (m_next)
            m_next->m_previous = this;
        other.updateStructureNextPointer();
    }

    // Makes "next" follow this structure, which must not have a "next" yet.
    void append(StructureChainLink& next)
    {
        RELEASE_ASSERT(!m_next);
        // Chains are short and only built during setup, so always check for cycles.
        for (auto* link = this; link; link = link->m_previous)
            RELEASE_ASSERT(link != &next);
        if (next.m_previous)
            std::exchange(next.m_previous, nullptr)->setNext(nullptr);
        next.m_previous = this;
        setNext(&next);
    }

private:
    void setNext(StructureChainLink* next)
    {
        m_next = next;
        updateStructureNextPointer();
    }

    // Copies the pointer, as assigning to pNext through VkBaseOutStructure breaks strict aliasing.
    void updateStructureNextPointer()
    {
        auto* next = nextStructure();
        memcpySpan(asMutableByteSpan(m_structure->pNext), asByteSpan(next));
    }

    void unlink()
    {
        if (m_next)
            m_next->m_previous = m_previous;
        if (m_previous)
            m_previous->setNext(m_next);
    }

    VkBaseOutStructure* m_structure { nullptr };
    StructureChainLink* m_previous { nullptr };
    StructureChainLink* m_next { nullptr };
};

template <typename VulkanType, VkStructureType vulkanStructureType>
    requires std::is_class_v<VulkanType> && std::is_trivially_copyable_v<VulkanType>
struct Structure {
    using Type = VulkanType;
    using Base = Structure<VulkanType, vulkanStructureType>;

    static constexpr VkStructureType typeCode = vulkanStructureType;

    static_assert(offsetof(VulkanType, sType) == offsetof(VkBaseOutStructure, sType));
    static_assert(offsetof(VulkanType, pNext) == offsetof(VkBaseOutStructure, pNext));

    Structure()
    {
        zeroBytes(m_inner);
        m_inner.sType = typeCode;
    }

    // Chains are only built with next() and chain(), never through "pNext".
    Structure(VulkanType&& value)
        : m_inner(WTF::move(value))
    {
        ASSERT(m_inner.sType == typeCode);
        RELEASE_ASSERT(!m_inner.pNext);
    }

    // Copying a chained structure is ambiguous, moving it keeps its "pNext" chain valid.
    WTF_MAKE_NONCOPYABLE(Structure)

    Structure(Structure&& other)
        : m_inner(other.m_inner)
    {
        other.assertNextIsValid();
        m_link.takeLinks(other.m_link);
    }

    Structure& operator=(Structure&&) = delete;

    // Create another structure, make it the "next" to this, and return it.
    // This enables the following handy idiom to create chained Structure
    // subtype instances:
    //
    //   struct A : Structure<...> { };
    //   struct B : Structure<...> { };
    //   struct C : Structure<...> { };
    //
    //   A first;
    //   auto second = first.next<B>();
    //   auto third = second.next<C>();
    //
    // Then the resulting chain of structures is: first -> second -> third.
    // Chains of any length stay valid when their structures are moved, so
    // it does not matter whether the returned value is moved or elided.
    //
    template <typename OtherType, typename... Args>
    requires std::derived_from<OtherType, Structure<typename OtherType::Type, OtherType::typeCode>>
    [[nodiscard]] OtherType next(Args&&... params) &
    { // NOLINT
        OtherType nextStructure(std::forward<Args>(params)...);
        chain(nextStructure);
        return nextStructure;
    }

    // Make an existing structure the "next" to this one, which must not have a "next" yet.
    template <typename OtherType>
    requires std::derived_from<OtherType, Structure<typename OtherType::Type, OtherType::typeCode>>
    void chain(OtherType& nextStructure) &
    { // NOLINT
        using OtherBase = Structure<typename OtherType::Type, OtherType::typeCode>;
        m_link.append(static_cast<OtherBase&>(nextStructure).m_link);
    }

    // The "pNext" member is managed by next() and chain(), and must not be written through these.
    const VulkanType& value() const LIFETIME_BOUND { return m_inner; }
    VulkanType& value() LIFETIME_BOUND { return m_inner; }

    // Vulkan calls get the structure through ptr(), so check there that "pNext" was not modified.
    const VulkanType* ptr() const LIFETIME_BOUND
    {
        assertNextIsValid();
        return &m_inner;
    }

    VulkanType* ptr() LIFETIME_BOUND
    {
        assertNextIsValid();
        return &m_inner;
    }

    const VulkanType* operator->() const LIFETIME_BOUND { return ptr(); }
    VulkanType* operator->() LIFETIME_BOUND { return ptr(); }

private:
    template <typename OtherVulkanType, VkStructureType otherVulkanStructureType>
        requires std::is_class_v<OtherVulkanType> && std::is_trivially_copyable_v<OtherVulkanType>
    friend struct Structure;

    void assertNextIsValid() const
    {
        ASSERT(m_inner.pNext == m_link.nextStructure());
    }

    // Mutable because the links update "pNext" and the neighbors, which may be const.
    mutable VulkanType m_inner;
    mutable StructureChainLink m_link { reinterpret_cast<VkBaseOutStructure*>(std::addressof(m_inner)) };
};

} // namespace Vulkan
} // namespace WebCore

#endif // USE(VULKAN)
