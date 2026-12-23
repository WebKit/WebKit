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

#include <JavaScriptCore/CollectionScope.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <bit>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <wtf/Compiler.h>
#include <wtf/Noncopyable.h>
#include <wtf/SentinelLinkedList.h>
#include <wtf/StdLibExtras.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {
class AbstractSlotVisitor;
class JSCell;
class SlotVisitor;
}

namespace WebCore {

class GCPersistentSet;

using PersistentSlot = JSC::JSCell**;

class GCPersistentBlock {
    WTF_MAKE_NONCOPYABLE(GCPersistentBlock);
public:
    static constexpr size_t blockSize = JSC::MarkedBlock::blockSize;

    class BlockListNode : public BasicRawSentinelNode<BlockListNode> {
    public:
        GCPersistentBlock& block() { return *blockContaining(this); }
        const GCPersistentBlock& block() const { return *blockContaining(this); }
    };

    using BlockList = SentinelLinkedList<BlockListNode, BasicRawSentinelNode<BlockListNode>>;

    struct Header {
        uint16_t m_usedCount { 0 };
        uint16_t m_freeNotifyThreshold { 0 };
        bool m_isCurrent { false };
        GCPersistentSet* m_persistentSet { nullptr };
        BlockListNode m_blocksNode;
        BlockListNode m_availableNode;
        BlockListNode m_dirtyNode;
        PersistentSlot m_freeListHead { nullptr };
    };

    static constexpr size_t headerSize = sizeof(Header);
    static constexpr unsigned capacity = static_cast<unsigned>((blockSize - headerSize) / sizeof(JSC::JSCell*));

    static_assert(!(headerSize % sizeof(JSC::JSCell*)), "The payload must begin slot-aligned and leave no slack.");
    static_assert(headerSize + capacity * sizeof(JSC::JSCell*) == blockSize);
    static_assert(capacity <= std::numeric_limits<uint16_t>::max(), "m_usedCount must hold capacity inclusive.");

    static GCPersistentBlock* create(GCPersistentSet*);
    static void destroy(GCPersistentBlock*);

    ~GCPersistentBlock();

    static GCPersistentBlock* blockFor(PersistentSlot);

    GCPersistentSet* persistentSet() const { return m_header.m_persistentSet; }

    PersistentSlot payload() const;
    PersistentSlot payloadEnd() const;

    unsigned usedCount() const { return m_header.m_usedCount; }
    bool isEmpty() const { return !m_header.m_usedCount; }
    bool isFull() const { return m_header.m_usedCount == capacity; }

    bool isAvailable() const { return m_header.m_availableNode.isOnList(); }
    bool isDirty() const { return m_header.m_dirtyNode.isOnList(); }
    bool isCurrent() const { return m_header.m_isCurrent; }

    PersistentSlot freeListHead() const { return m_header.m_freeListHead; }
    unsigned freeNotifyThreshold() const { return m_header.m_freeNotifyThreshold; }

    static JSC::JSCell* encodeFreeListEntry(PersistentSlot next);
    static PersistentSlot decodeFreeListEntry(JSC::JSCell*);
    static bool isLiveSlotValue(JSC::JSCell*);

private:
    friend class GCPersistentSet;

    explicit GCPersistentBlock(GCPersistentSet*);

    BlockListNode& blocksNode() { return m_header.m_blocksNode; }
    BlockListNode& availableNode() { return m_header.m_availableNode; }
    BlockListNode& dirtyNode() { return m_header.m_dirtyNode; }

    void setCurrent(bool isCurrent) { m_header.m_isCurrent = isCurrent; }
    void setFreeListHead(PersistentSlot);

    void pushFreeSlot(PersistentSlot slot)
    {
        *slot = encodeFreeListEntry(m_header.m_freeListHead);
        m_header.m_freeListHead = slot;
    }

    void setFreeNotifyThreshold(unsigned threshold)
    {
        ASSERT(threshold <= capacity);
        m_header.m_freeNotifyThreshold = static_cast<uint16_t>(threshold);
    }

    void incrementUsedCount();
    unsigned decrementUsedCount();
    void resetToBumpMode();

    static GCPersistentBlock* blockContaining(const void*);
    static constexpr size_t s_blockMask = ~(blockSize - 1);

    Header m_header;
};

static_assert(sizeof(GCPersistentBlock) == GCPersistentBlock::headerSize, "A member outside m_header would eat into the payload.");

class GCPersistentSet {
    WTF_MAKE_NONCOPYABLE(GCPersistentSet);
public:
    static constexpr unsigned s_reAdmissionWatermark = 64;
    static_assert(GCPersistentBlock::capacity > s_reAdmissionWatermark);
    static constexpr unsigned s_retiredNotifyThreshold = GCPersistentBlock::capacity - s_reAdmissionWatermark;

    GCPersistentSet() = default;
    ~GCPersistentSet();

    static GCPersistentSet* setFor(PersistentSlot);

    WEBCORE_EXPORT PersistentSlot allocate(JSC::JSCell*);
    WEBCORE_EXPORT static void deallocate(PersistentSlot);
    WEBCORE_EXPORT static void writeSlot(PersistentSlot, JSC::JSCell*);
    WEBCORE_EXPORT static PersistentSlot copySlot(PersistentSlot existingSlot);

    template<typename Visitor>
    void visitRoots(Visitor&, std::optional<JSC::CollectionScope>) const;

    void clearDirtyBlocksAtGCEnd();

    size_t liveSlotCount() const { return m_liveSlotCount; }
    unsigned blockCount() const { return m_blockCount; }

    void forEachLiveCell(NOESCAPE const Invocable<void(JSC::JSCell*)> auto&) const;

    unsigned dirtyBlockCountForTesting() const
    {
        unsigned count = 0;
        for (auto it = m_dirtyBlocks.begin(); it != m_dirtyBlocks.end(); ++it)
            ++count;
        return count;
    }

    unsigned availableBlockCountForTesting() const
    {
        unsigned count = 0;
        for (auto it = m_available.begin(); it != m_available.end(); ++it)
            ++count;
        return count;
    }

    bool hasSpareBlockForTesting() const { return !!m_spareBlock; }

private:
    PersistentSlot allocateSlow(JSC::JSCell*);
    PersistentSlot tryAllocateFromCurrent(JSC::JSCell*);
    void didFreeSlot(GCPersistentBlock*, unsigned usedCount);
    void deallocateFromCurrentBlock(GCPersistentBlock*, PersistentSlot);
    void didBecomeEmpty(GCPersistentBlock*);
    void markBlockDirty(GCPersistentBlock*);
    void appendAvailable(GCPersistentBlock*);
    GCPersistentBlock* takeAvailable();
    void installCurrentBlock(GCPersistentBlock*);
    void retireCurrentBlock();
    void destroyBlock(GCPersistentBlock*);

    void forEachLiveCellInBlock(const GCPersistentBlock&, NOESCAPE const Invocable<void(JSC::JSCell*)> auto&) const;

    PersistentSlot m_bumpCursor { nullptr };
    PersistentSlot m_bumpEnd { nullptr };
    PersistentSlot m_freeListHead { nullptr };
    GCPersistentBlock* m_currentBlock { nullptr };
    GCPersistentBlock::BlockList m_blocks;
    GCPersistentBlock::BlockList m_available;
    GCPersistentBlock::BlockList m_dirtyBlocks;
    GCPersistentBlock* m_spareBlock { nullptr };
    size_t m_liveSlotCount { 0 };
    unsigned m_blockCount { 0 };
};

inline GCPersistentBlock::~GCPersistentBlock()
{
    if (m_header.m_blocksNode.isOnList())
        m_header.m_blocksNode.remove();
    if (m_header.m_availableNode.isOnList())
        m_header.m_availableNode.remove();
    if (m_header.m_dirtyNode.isOnList())
        m_header.m_dirtyNode.remove();
}

inline GCPersistentBlock* GCPersistentBlock::blockContaining(const void* address)
{
    return std::bit_cast<GCPersistentBlock*>(std::bit_cast<uintptr_t>(address) & s_blockMask);
}

inline GCPersistentBlock* GCPersistentBlock::blockFor(PersistentSlot slot)
{
    return blockContaining(slot);
}

inline PersistentSlot GCPersistentBlock::payload() const
{
    return std::bit_cast<PersistentSlot>(std::bit_cast<uintptr_t>(this) + headerSize);
}

inline PersistentSlot GCPersistentBlock::payloadEnd() const
{
    return payload() + capacity;
}

inline JSC::JSCell* GCPersistentBlock::encodeFreeListEntry(PersistentSlot next)
{
    uintptr_t bits = std::bit_cast<uintptr_t>(next);
    ASSERT(!(bits & 1));
    return std::bit_cast<JSC::JSCell*>(bits | 1);
}

inline PersistentSlot GCPersistentBlock::decodeFreeListEntry(JSC::JSCell* entry)
{
    uintptr_t bits = std::bit_cast<uintptr_t>(entry);
    ASSERT(bits & 1);
    return std::bit_cast<PersistentSlot>(bits & ~static_cast<uintptr_t>(1));
}

inline bool GCPersistentBlock::isLiveSlotValue(JSC::JSCell* value)
{
    uintptr_t bits = std::bit_cast<uintptr_t>(value);
    return bits && !(bits & 1);
}

inline void GCPersistentBlock::setFreeListHead(PersistentSlot freeListHead)
{
    ASSERT(!freeListHead || blockFor(freeListHead) == this);
    m_header.m_freeListHead = freeListHead;
}

inline void GCPersistentBlock::incrementUsedCount()
{
    ASSERT(m_header.m_usedCount < capacity);
    ++m_header.m_usedCount;
}

inline unsigned GCPersistentBlock::decrementUsedCount()
{
    ASSERT(m_header.m_usedCount);
    return --m_header.m_usedCount;
}

inline void GCPersistentBlock::resetToBumpMode()
{
    ASSERT(isEmpty());
    m_header.m_freeListHead = nullptr;
}

inline GCPersistentSet* GCPersistentSet::setFor(PersistentSlot slot)
{
    return GCPersistentBlock::blockFor(slot)->persistentSet();
}

inline void GCPersistentSet::markBlockDirty(GCPersistentBlock* block)
{
    if (!block->isDirty()) [[unlikely]]
        m_dirtyBlocks.append(&block->dirtyNode());
}

inline void GCPersistentSet::clearDirtyBlocksAtGCEnd()
{
    while (!m_dirtyBlocks.isEmpty())
        (*m_dirtyBlocks.begin()).remove();
}

void GCPersistentSet::forEachLiveCellInBlock(const GCPersistentBlock& block, NOESCAPE const Invocable<void(JSC::JSCell*)> auto& functor) const
{
    if (block.isEmpty())
        return;
    PersistentSlot end = &block == m_currentBlock ? m_bumpCursor : block.payloadEnd();
    for (PersistentSlot slot = block.payload(); slot < end; ++slot) {
        JSC::JSCell* value = *slot;
        if (GCPersistentBlock::isLiveSlotValue(value))
            functor(value);
    }
}

void GCPersistentSet::forEachLiveCell(NOESCAPE const Invocable<void(JSC::JSCell*)> auto& functor) const
{
    for (const auto& node : m_blocks)
        forEachLiveCellInBlock(node.block(), functor);
}

template<typename Visitor>
void GCPersistentSet::visitRoots(Visitor& visitor, std::optional<JSC::CollectionScope> scope) const
{
    if constexpr (std::is_same_v<Visitor, JSC::SlotVisitor>) {
        if (scope == JSC::CollectionScope::Eden) {
            for (const auto& node : m_dirtyBlocks) {
                forEachLiveCellInBlock(node.block(), [&](JSC::JSCell* cell) {
                    visitor.appendUnbarriered(cell);
                });
            }
            return;
        }
    } else
        UNUSED_PARAM(scope);

    forEachLiveCell([&](JSC::JSCell* cell) {
        visitor.appendUnbarriered(cell);
    });
}

} // namespace WebCore

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
