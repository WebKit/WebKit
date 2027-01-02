/*
 * Copyright (C) 2019-2024, 2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/CPU.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <span>
#include <utility>
#include <wtf/Atomics.h>
#include <wtf/DebugHeap.h>
#include <wtf/FastBitVector.h>
#include <wtf/Lock.h>
#include <wtf/MathExtras.h>
#include <wtf/Noncopyable.h>
#include <wtf/PrintStream.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafetyAnalysis.h>

namespace JSC {

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(BlockDirectory);

#define FOR_EACH_BLOCK_DIRECTORY_BIT(macro) \
    macro(live, Live, BlockOwned) /* The set of block indices that have actual blocks. */\
    macro(empty, Empty, BlockOwned) /* The set of all blocks that have no live objects and are not free listed. */ \
    macro(allocated, Allocated, BlockOwned) /* The set of all blocks that are full of live objects. */\
    macro(canAllocate, CanAllocate, BlockOwned) /* The set of all blocks are live and not retired (i.e. are more than minMarkedBlockUtilization full). Note: This also implies they wouldn't be allocated. */ \
    macro(destructible, Destructible, BlockOwned) /* The set of all blocks that may have destructors to run. */\
    macro(eden, Eden, BlockOwned) /* The set of all blocks that have new objects since the last GC. */\
    macro(unswept, Unswept, BlockOwned) /* The set of all blocks that could be swept by the incremental sweeper. */\
    macro(available, Available, Unowned) /* This tells us if a block is available to be claimed for allocation or sweeping. Acts like an inverted lock bit (1 = available, 0 = held or ~isLive). */\
    \
    /* These are computed during marking, by any marker thread. */\
    macro(markingNotEmpty, MarkingNotEmpty, Unowned) /* The set of all blocks that are not empty. */ \
    macro(markingRetired, MarkingRetired, Unowned) /* The set of all blocks that are retired (i.e. are more than minMarkedBlockUtilization full). */

namespace BlockDirectoryDetail {

// Acquiring this capability means that the thread in question may write BlockOwned bits.
class WTF_CAPABILITY("block exclusive access") BlockOwnership { };
// Exclusive access allows bulk non-atomic bit writes (*Bits()); shared access allows bulk reads (*BitsView()).
class WTF_CAPABILITY("bulk bit access") BulkBitAccess { };

#define BLOCK_DIRECTORY_BIT_KIND_COUNT(lowerBitName, capitalBitName, ownership) + 1
static constexpr unsigned numberOfBitKinds = 0 FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_KIND_COUNT);
#undef BLOCK_DIRECTORY_BIT_KIND_COUNT

enum class BitKind : uint8_t {
#define BLOCK_DIRECTORY_BIT_KIND_DECLARATION(lowerBitName, capitalBitName, ownership) \
    capitalBitName,
    FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_KIND_DECLARATION)
#undef BLOCK_DIRECTORY_BIT_KIND_DECLARATION
};

struct Chunk {
    using Word = uint32_t;
    Chunk() = default;

    ALWAYS_INLINE Word& word(BitKind kind) { return m_data[static_cast<unsigned>(kind)]; }
    ALWAYS_INLINE Word word(BitKind kind) const { return m_data[static_cast<unsigned>(kind)]; }

    ALWAYS_INLINE Word loadRelaxed(BitKind kind) const
    {
        return WTF::atomicLoad<MemoryOrder::Relaxed>(const_cast<Word*>(&m_data[static_cast<unsigned>(kind)]));
    }

    template<BitKind kind>
    ALWAYS_INLINE Word& word() { return word(kind); }

    template<BitKind kind>
    ALWAYS_INLINE Word word() const { return word(kind); }

    template<BitKind kind>
    ALWAYS_INLINE Word loadRelaxed() const { return loadRelaxed(kind); }

    template<BitKind kind>
    ALWAYS_INLINE WTF::FastBitReference bit(Word mask) { return WTF::FastBitReference(&m_data[static_cast<unsigned>(kind)], mask); }

    template<BitKind kind>
    ALWAYS_INLINE const WTF::FastBitReference bit(Word mask) const { return const_cast<Chunk*>(this)->bit<kind>(mask); }

    std::array<Word, numberOfBitKinds> m_data { };
};

class BitsAndBlocks {
    WTF_MAKE_NONCOPYABLE(BitsAndBlocks);
    WTF_MAKE_TZONE_ALLOCATED(BitsAndBlocks);
public:
    using Kind = BitKind;
    using Chunk = BlockDirectoryDetail::Chunk;
    using Word = Chunk::Word;
    using BlockEntry = std::pair<MarkedBlock::Handle*, MarkedBlock*>;

    static constexpr unsigned bitsPerChunk = sizeof(Word) * CHAR_BIT;
    static constexpr unsigned chunkShift = WTF::ctz(bitsPerChunk);
    static constexpr unsigned indexMask = bitsPerChunk - 1;
    static_assert((1u << chunkShift) == bitsPerChunk);
    static_assert(std::is_same_v<Word, uint32_t>);

    // The bits are placed in an inline, doubling segmented buffer. Like WTF::SegmentedVector, the
    // segments are not reallocated while the directory is active.
    // 17 segments cover 32 * (2^17 - 1) = 4,194,272 blocks (~64 GB) on 64-bit; 12 cover ~2 GB on 32-bit.
    // Both are more than any single block directory will ever allocate in practice.
    //
    //   m_spine (inline spine of segments; each new segment extends the previous ones):
    //     [ 0 ] ---> [ Chunk 0     | BlockEntry 0..31    ]  ( 1 chunk,   32 blocks)
    //     [ 1 ] ---> [ Chunk 1..2  | BlockEntry 32..95   ]  ( 2 chunks,  64 blocks)
    //     [ 2 ] ---> [ Chunk 3..6  | BlockEntry 96..223  ]  ( 4 chunks, 128 blocks)
    //     ...
    //     [ k ] ---> [ Chunk (2^k-1)..(2^(k+1)-2) | BlockEntry 32*(2^k-1)..32*(2^(k+1)-1)-1 ]
    static constexpr uint64_t maxDirectoryBytes = isAddress64Bit() ? 64ULL * GB : 2ULL * GB;
    static constexpr uint64_t maxDirectoryChunks = maxDirectoryBytes / MarkedBlock::blockSize / bitsPerChunk;
    static_assert(std::has_single_bit(maxDirectoryChunks));
    static constexpr unsigned maxSegments = WTF::ctz(maxDirectoryChunks);

    static_assert(!(sizeof(Chunk) % alignof(BlockEntry)));

    struct WordLocation {
        unsigned segmentIndex;
        unsigned wordOffset;
    };

    ALWAYS_INLINE static WordLocation wordLocationFor(unsigned wordIndex);
    ALWAYS_INLINE static std::span<Chunk> segmentChunks(Chunk* segment, unsigned segmentIndex);
    ALWAYS_INLINE static std::span<BlockEntry> segmentBlocks(Chunk* segment, unsigned segmentIndex);
    static size_t segmentByteSize(unsigned segmentIndex);
    static constexpr unsigned blockCapacityForSegmentCount(unsigned numSegments)
    {
        // Segment k holds 2^k chunks, so numSegments segments hold (2^numSegments - 1) chunks.
        return ((1u << numSegments) - 1) * bitsPerChunk;
    }
    static constexpr Word lastWordMaskFor(unsigned numBlocks);

    class Slot {
    public:
        Slot() = default;
        ALWAYS_INLINE Slot(Chunk* chunk, unsigned index)
            : m_chunk(chunk)
            , m_index(index)
        {
        }

        ALWAYS_INLINE unsigned index() const { return m_index; }
        ALWAYS_INLINE Word bitMask() const { return 1u << (m_index & indexMask); }
        ALWAYS_INLINE Chunk* chunk() const { return m_chunk; }

        template<Kind kind>
        ALWAYS_INLINE WTF::FastBitReference bit() const { return m_chunk->bit<kind>(bitMask()); }

    protected:
        Chunk* m_chunk { nullptr };
        unsigned m_index { 0 };
    };

    struct SlotAndEntry {
        Slot slot;
        BlockEntry& entry;
    };

    template<Kind kind>
    struct KindExpr {
        static ALWAYS_INLINE Word word(const Chunk& chunk, unsigned) { return chunk.word<kind>(); }
        static ALWAYS_INLINE Word loadRelaxed(const Chunk& chunk, unsigned) { return chunk.loadRelaxed<kind>(); }
    };

    struct DynamicKindExpr {
        ALWAYS_INLINE Word word(const Chunk& chunk, unsigned) const { return chunk.word(kind); }
        ALWAYS_INLINE Word loadRelaxed(const Chunk& chunk, unsigned) const { return chunk.loadRelaxed(kind); }

        Kind kind;
    };

    template<typename Words>
    struct ExternalWordsExpr {
        ALWAYS_INLINE Word word(const Chunk&, unsigned wordIndex) const { return words.word(wordIndex); }
        ALWAYS_INLINE Word loadRelaxed(const Chunk&, unsigned wordIndex) const { return words.loadRelaxed(wordIndex); }

        Words words;
    };

    template<Kind> class BitRef;

    template<typename Expr>
    class BitView {
        template<typename> friend class BitView;
        template<Kind> friend class BitRef;
    public:
        explicit ALWAYS_INLINE BitView(const BitsAndBlocks& bits, Expr expr = { })
            : m_bitsAndBlocks(bits)
            , m_expr(expr)
        {
        }

        class Iterator : public Slot {
        public:
            ALWAYS_INLINE Iterator(const BitsAndBlocks&, Expr, unsigned startIndex);

            ALWAYS_INLINE explicit operator bool() const { return !!m_chunk; }

            ALWAYS_INLINE unsigned endIndex() const { return m_endIndex; }
            ALWAYS_INLINE BlockEntry& blockEntry() const { return segmentBlocks(m_segment.data(), m_segmentIndex)[(m_wordOffset << chunkShift) | (m_index & indexMask)]; }
            ALWAYS_INLINE MarkedBlock::Handle* handle() const { return blockEntry().first; }
            ALWAYS_INLINE MarkedBlock* block() const { return blockEntry().second; }

            ALWAYS_INLINE Iterator& operator++();

        private:
            ALWAYS_INLINE void setFromNonZeroWord(Chunk&, Word word);
            ALWAYS_INLINE void advanceToNextWord();
            ALWAYS_INLINE void scanFromCurrentSegment();

            std::span<Chunk> m_segment;
            const BitsAndBlocks& m_bitsAndBlocks;
            NO_UNIQUE_ADDRESS Expr m_expr;
            unsigned m_segmentIndex { 0 };
            unsigned m_wordOffset { 0 };
            unsigned m_wordIndex { 0 };
            unsigned m_numWords { 0 };
            unsigned m_endIndex { 0 };
        };

        template<typename OtherExpr>
        ALWAYS_INLINE BitView<WTF::FastBitVectorAndWords<Expr, OtherExpr>> operator&(const BitView<OtherExpr>& other) const
        {
            ASSERT(&m_bitsAndBlocks == &other.m_bitsAndBlocks);
            return BitView<WTF::FastBitVectorAndWords<Expr, OtherExpr>>(m_bitsAndBlocks, { m_expr, other.m_expr });
        }

        template<typename OtherExpr>
        ALWAYS_INLINE BitView<WTF::FastBitVectorOrWords<Expr, OtherExpr>> operator|(const BitView<OtherExpr>& other) const
        {
            ASSERT(&m_bitsAndBlocks == &other.m_bitsAndBlocks);
            return BitView<WTF::FastBitVectorOrWords<Expr, OtherExpr>>(m_bitsAndBlocks, { m_expr, other.m_expr });
        }

        ALWAYS_INLINE BitView<WTF::FastBitVectorNotWords<Expr>> operator~() const { return BitView<WTF::FastBitVectorNotWords<Expr>>(m_bitsAndBlocks, { m_expr }); }

        template<typename Words>
        ALWAYS_INLINE BitView<WTF::FastBitVectorAndWords<Expr, ExternalWordsExpr<typename Words::ViewType>>> operator&(const WTF::FastBitVectorImpl<Words>& other) const
        {
            RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(m_bitsAndBlocks.numBlocks() <= other.numBits());
            return BitView<WTF::FastBitVectorAndWords<Expr, ExternalWordsExpr<typename Words::ViewType>>>(m_bitsAndBlocks, { m_expr, { other.wordView() } });
        }

        template<typename Words>
        ALWAYS_INLINE BitView<WTF::FastBitVectorOrWords<Expr, ExternalWordsExpr<typename Words::ViewType>>> operator|(const WTF::FastBitVectorImpl<Words>& other) const
        {
            RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(m_bitsAndBlocks.numBlocks() <= other.numBits());
            return BitView<WTF::FastBitVectorOrWords<Expr, ExternalWordsExpr<typename Words::ViewType>>>(m_bitsAndBlocks, { m_expr, { other.wordView() } });
        }

        ALWAYS_INLINE Iterator findFrom(unsigned startIndex) const { return Iterator(m_bitsAndBlocks, m_expr, startIndex); }

        ALWAYS_INLINE bool isEmpty() const;
        size_t bitCount() const;
        ALWAYS_INLINE void forEachSetBit(NOESCAPE const WTF::Invocable<void(Slot, BlockEntry&)> auto&) const;
        ALWAYS_INLINE bool operator[](Slot) const;
        void dump(PrintStream&) const;

        const BitsAndBlocks& bitsAndBlocks() const { return m_bitsAndBlocks; }
        const Expr& expr() const { return m_expr; }

    protected:
        const BitsAndBlocks& m_bitsAndBlocks;
        NO_UNIQUE_ADDRESS Expr m_expr;
    };

    template<Kind kind>
    class BitRef final : public BitView<KindExpr<kind>> {
    public:
        using Base = BitView<KindExpr<kind>>;

        explicit ALWAYS_INLINE BitRef(BitsAndBlocks& bits)
            : Base(bits)
        {
        }

        // FIXME: Remove SUPPRESS_NODELETE once NoDeleteChecker sees through trivial lambdas (rdar://196192464).
        template<typename Expr> NODELETE SUPPRESS_NODELETE ALWAYS_INLINE BitRef& operator=(const BitView<Expr>&);
        template<typename Expr> NODELETE SUPPRESS_NODELETE ALWAYS_INLINE BitRef& operator|=(const BitView<Expr>&);
        NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void clearAll();

    private:
        template<typename Expr> ALWAYS_INLINE BitRef& apply(const BitView<Expr>&, NOESCAPE const WTF::Invocable<void(Word&, Word)> auto&);
    };

    BitsAndBlocks() = default;
    ~BitsAndBlocks();

    ALWAYS_INLINE SlotAndEntry slotAndEntryFor(unsigned blockIndex) const;

    ALWAYS_INLINE void forEachSegment(unsigned numBlocks, NOESCAPE const WTF::Invocable<void(std::span<Chunk>, std::span<BlockEntry>, unsigned)> auto&) const;
    ALWAYS_INLINE void forEachChunk(unsigned numBlocks, NOESCAPE const WTF::Invocable<void(Chunk&)> auto&) const;

    using DynamicBitView = BitView<DynamicKindExpr>;

    template<Kind kind> ALWAYS_INLINE BitView<KindExpr<kind>> view() const { return BitView<KindExpr<kind>>(*this); }
    ALWAYS_INLINE DynamicBitView view(Kind kind) const { return DynamicBitView(*this, { kind }); }
    template<Kind kind> ALWAYS_INLINE BitRef<kind> ref() { return BitRef<kind>(*this); }

#define BLOCK_DIRECTORY_BIT_ACCESSORS(lowerBitName, capitalBitName, ownership) \
    ALWAYS_INLINE BitView<KindExpr<Kind::capitalBitName>> lowerBitName() const { return view<Kind::capitalBitName>(); } \
    ALWAYS_INLINE BitRef<Kind::capitalBitName> lowerBitName() { return ref<Kind::capitalBitName>(); }
    FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_ACCESSORS)
#undef BLOCK_DIRECTORY_BIT_ACCESSORS

    Lock& growLock() const WTF_RETURNS_LOCK(m_growLock) { return m_growLock; }

    ALWAYS_INLINE unsigned numBlocks() const
    {
        assertMayReadLockFree();
        return m_numBlocks.load<MemoryOrder::Acquire>();
    }
    ALWAYS_INLINE unsigned numBlocksRelaxed() const
    {
        assertMayReadLockFree();
        return m_numBlocks.loadRelaxed();
    }
    ALWAYS_INLINE void setNumBlocks(unsigned numBlocks) WTF_REQUIRES_LOCK(m_growLock) { m_numBlocks.store<MemoryOrder::Release>(numBlocks); }

    ALWAYS_INLINE unsigned capacity() const
    {
        assertMayReadLockFree();
        return blockCapacityForSegmentCount(m_numSegments.load<MemoryOrder::Acquire>());
    }
    ALWAYS_INLINE unsigned capacityRelaxed() const
    {
        assertMayReadLockFree();
        return blockCapacityForSegmentCount(m_numSegments.loadRelaxed());
    }

    // Returns the new capacity if a segment was allocated, or 0 otherwise.
    unsigned ensureCapacityFor(unsigned index) WTF_REQUIRES_LOCK(m_growLock);

private:
    // Lock-free readers assert shared ownership so Clang still enforces exclusive m_growLock on writes.
    ALWAYS_INLINE void assertMayReadLockFree() const WTF_ASSERTS_ACQUIRED_SHARED_LOCK(m_growLock) { }

    Atomic<unsigned> m_numBlocks WTF_GUARDED_BY_LOCK(m_growLock) { 0 };
    Atomic<uint8_t> m_numSegments WTF_GUARDED_BY_LOCK(m_growLock) { 0 };
    mutable Lock m_growLock;
    std::array<Chunk*, maxSegments> m_spine WTF_GUARDED_BY_LOCK(m_growLock) { };
};

ALWAYS_INLINE BitsAndBlocks::WordLocation BitsAndBlocks::wordLocationFor(unsigned wordIndex)
{
    unsigned n = wordIndex + 1;
    unsigned segmentIndex = WTF::getMSBSet(n);
    unsigned wordOffset = n ^ (1u << segmentIndex);
    return { segmentIndex, wordOffset };
}

ALWAYS_INLINE std::span<BitsAndBlocks::Chunk> BitsAndBlocks::segmentChunks(Chunk* segment, unsigned segmentIndex)
{
    return unsafeMakeSpan(segment, 1uz << segmentIndex);
}

ALWAYS_INLINE std::span<BitsAndBlocks::BlockEntry> BitsAndBlocks::segmentBlocks(Chunk* segment, unsigned segmentIndex)
{
WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
    size_t chunkCount = 1uz << segmentIndex;
    return unsafeMakeSpan(reinterpret_cast<BlockEntry*>(segment + chunkCount), chunkCount * bitsPerChunk);
WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
}

inline size_t BitsAndBlocks::segmentByteSize(unsigned segmentIndex)
{
    size_t chunkCount = 1uz << segmentIndex;
    return chunkCount * (sizeof(Chunk) + bitsPerChunk * sizeof(BlockEntry));
}

constexpr BitsAndBlocks::Word BitsAndBlocks::lastWordMaskFor(unsigned numBlocks)
{
    unsigned remainder = numBlocks & indexMask;
    return remainder ? ((1u << remainder) - 1) : ~0u;
}

template<typename Expr>
ALWAYS_INLINE BitsAndBlocks::BitView<Expr>::Iterator::Iterator(const BitsAndBlocks& bits, Expr expr, unsigned startIndex)
    : m_bitsAndBlocks(bits)
    , m_expr(expr)
    , m_endIndex(bits.numBlocks())
{
    if (startIndex >= m_endIndex)
        return;

    m_bitsAndBlocks.assertMayReadLockFree();
    m_numWords = WTF::fastBitVectorArrayLength(m_endIndex);
    unsigned startWord = startIndex >> chunkShift;
    unsigned startBitInWord = startIndex & indexMask;

    auto [segmentIndex, wordOffset] = wordLocationFor(startWord);
    m_segmentIndex = segmentIndex;
    m_wordOffset = wordOffset;
    m_wordIndex = startWord;
    m_segment = segmentChunks(m_bitsAndBlocks.m_spine[segmentIndex], segmentIndex);

    if (startBitInWord) {
        Chunk& chunk = m_segment[wordOffset];
        Word word = m_expr.loadRelaxed(chunk, m_wordIndex) & (~0u << startBitInWord);
        if (word) {
            setFromNonZeroWord(chunk, word);
            return;
        }
        advanceToNextWord();
        return;
    }

    scanFromCurrentSegment();
}

template<typename Expr>
ALWAYS_INLINE void BitsAndBlocks::BitView<Expr>::Iterator::setFromNonZeroWord(Chunk& chunk, Word word)
{
    unsigned index = (m_wordIndex << chunkShift) | WTF::ctz(word);
    if (index < m_endIndex) [[likely]] {
        m_chunk = &chunk;
        m_index = index;
        return;
    }
    m_chunk = nullptr;
}

template<typename Expr>
ALWAYS_INLINE auto BitsAndBlocks::BitView<Expr>::Iterator::operator++() -> Iterator&
{
    ASSERT(m_chunk);
    unsigned nextBit = (m_index & indexMask) + 1;
    if (nextBit < bitsPerChunk) {
        Word word = m_expr.loadRelaxed(*m_chunk, m_wordIndex) & (~0u << nextBit);
        if (word) {
            setFromNonZeroWord(*m_chunk, word);
            return *this;
        }
    }
    advanceToNextWord();
    return *this;
}

template<typename Expr>
ALWAYS_INLINE void BitsAndBlocks::BitView<Expr>::Iterator::advanceToNextWord()
{
    ++m_wordIndex;
    if (m_wordIndex >= m_numWords) {
        m_chunk = nullptr;
        return;
    }
    ++m_wordOffset;
    if (m_wordOffset >= m_segment.size()) {
        m_bitsAndBlocks.assertMayReadLockFree();
        ++m_segmentIndex;
        m_wordOffset = 0;
        m_segment = segmentChunks(m_bitsAndBlocks.m_spine[m_segmentIndex], m_segmentIndex);
    }
    scanFromCurrentSegment();
}

template<typename Expr>
ALWAYS_INLINE void BitsAndBlocks::BitView<Expr>::Iterator::scanFromCurrentSegment()
{
    m_bitsAndBlocks.assertMayReadLockFree();
    for (;;) {
        unsigned endOffset = std::min<unsigned>(static_cast<unsigned>(m_segment.size()), m_wordOffset + (m_numWords - m_wordIndex));
        for (auto& chunk : m_segment.subspan(m_wordOffset, endOffset - m_wordOffset)) {
            Word word = m_expr.loadRelaxed(chunk, m_wordIndex);
            if (word) {
                setFromNonZeroWord(chunk, word);
                return;
            }
            ++m_wordOffset;
            ++m_wordIndex;
        }
        if (m_wordIndex >= m_numWords) {
            m_chunk = nullptr;
            return;
        }
        ++m_segmentIndex;
        m_wordOffset = 0;
        m_segment = segmentChunks(m_bitsAndBlocks.m_spine[m_segmentIndex], m_segmentIndex);
    }
}

template<typename Expr>
ALWAYS_INLINE bool BitsAndBlocks::BitView<Expr>::isEmpty() const
{
    m_bitsAndBlocks.assertMayReadLockFree();
    unsigned numBlocks = m_bitsAndBlocks.numBlocks();
    unsigned numWords = WTF::fastBitVectorArrayLength(numBlocks);
    if (!numWords)
        return true;
    Word lastMask = lastWordMaskFor(numBlocks);

    Word word0 = m_expr.loadRelaxed(*m_bitsAndBlocks.m_spine[0], 0);
    if (numWords == 1)
        return !(word0 & lastMask);
    if (word0)
        return false;

    unsigned wordIndex = 1;
    for (unsigned segmentIndex = 1; wordIndex < numWords; ++segmentIndex) {
        auto chunks = segmentChunks(m_bitsAndBlocks.m_spine[segmentIndex], segmentIndex);
        unsigned wordsInSegment = std::min<unsigned>(static_cast<unsigned>(chunks.size()), numWords - wordIndex);
        for (auto& chunk : chunks.first(wordsInSegment)) {
            Word word = m_expr.loadRelaxed(chunk, wordIndex);
            if (wordIndex + 1 == numWords)
                word &= lastMask;
            if (word)
                return false;
            ++wordIndex;
        }
    }
    return true;
}

template<typename Expr>
inline size_t BitsAndBlocks::BitView<Expr>::bitCount() const
{
    unsigned numBlocks = m_bitsAndBlocks.numBlocks();
    unsigned numWords = WTF::fastBitVectorArrayLength(numBlocks);
    if (!numWords)
        return 0;
    Word lastMask = lastWordMaskFor(numBlocks);

    size_t count = 0;
    m_bitsAndBlocks.forEachSegment(numBlocks, [&](std::span<Chunk> chunks, std::span<BlockEntry>, unsigned baseWordIndex) ALWAYS_INLINE_LAMBDA {
        for (unsigned i = 0; i < chunks.size(); ++i) {
            unsigned wordIndex = baseWordIndex + i;
            Word word = m_expr.loadRelaxed(chunks[i], wordIndex);
            if (wordIndex + 1 == numWords)
                word &= lastMask;
            count += std::popcount(word);
        }
    });
    return count;
}

template<typename Expr>
ALWAYS_INLINE void BitsAndBlocks::BitView<Expr>::forEachSetBit(NOESCAPE const WTF::Invocable<void(Slot, BlockEntry&)> auto& functor) const
{
    unsigned numBlocks = m_bitsAndBlocks.numBlocks();
    unsigned numWords = WTF::fastBitVectorArrayLength(numBlocks);
    if (!numWords)
        return;
    Word lastMask = lastWordMaskFor(numBlocks);

    m_bitsAndBlocks.forEachSegment(numBlocks, [&](std::span<Chunk> chunks, std::span<BlockEntry> entries, unsigned baseWordIndex) ALWAYS_INLINE_LAMBDA {
        for (unsigned wordOffset = 0; wordOffset < chunks.size(); ++wordOffset) {
            unsigned wordIndex = baseWordIndex + wordOffset;
            Word word = m_expr.loadRelaxed(chunks[wordOffset], wordIndex);
            if (wordIndex + 1 == numWords)
                word &= lastMask;
            unsigned entryBase = wordOffset << chunkShift;
            unsigned blockBase = wordIndex << chunkShift;
            while (word) {
                unsigned bit = WTF::ctz(word);
                functor(Slot(&chunks[wordOffset], blockBase | bit), entries[entryBase | bit]);
                word &= word - 1;
            }
        }
    });
}

template<typename Expr>
ALWAYS_INLINE bool BitsAndBlocks::BitView<Expr>::operator[](Slot slot) const
{
    return !!(m_expr.loadRelaxed(*slot.chunk(), slot.index() >> chunkShift) & slot.bitMask());
}

template<typename Expr>
inline void BitsAndBlocks::BitView<Expr>::dump(PrintStream& out) const
{
    unsigned numBlocks = m_bitsAndBlocks.numBlocks();
    m_bitsAndBlocks.forEachSegment(numBlocks, [&](std::span<Chunk> chunks, std::span<BlockEntry>, unsigned baseWordIndex) {
        for (unsigned i = 0; i < chunks.size(); ++i) {
            unsigned wordIndex = baseWordIndex + i;
            Word word = m_expr.loadRelaxed(chunks[i], wordIndex);
            unsigned bitCount = std::min<unsigned>(bitsPerChunk, numBlocks - (wordIndex << chunkShift));
            for (unsigned bit = 0; bit < bitCount; ++bit)
                out.print((word & (1u << bit)) ? "1" : "-");
        }
    });
}

template<BitKind kind>
template<typename Expr>
ALWAYS_INLINE auto BitsAndBlocks::BitRef<kind>::apply(const BitView<Expr>& other, NOESCAPE const WTF::Invocable<void(Word&, Word)> auto& functor) -> BitRef&
{
    ASSERT(&Base::bitsAndBlocks() == &other.bitsAndBlocks());
    unsigned numBlocks = Base::m_bitsAndBlocks.numBlocksRelaxed();
    unsigned numWords = WTF::fastBitVectorArrayLength(numBlocks);
    Word lastMask = lastWordMaskFor(numBlocks);
    Expr expr = other.expr();
    Base::m_bitsAndBlocks.forEachSegment(numBlocks, [&](std::span<Chunk> chunks, std::span<BlockEntry>, unsigned baseWordIndex) ALWAYS_INLINE_LAMBDA {
        for (unsigned i = 0; i < chunks.size(); ++i) {
            unsigned wordIndex = baseWordIndex + i;
            Word word = expr.word(chunks[i], wordIndex);
            if (wordIndex + 1 == numWords)
                word &= lastMask;
            functor(chunks[i].template word<kind>(), word);
        }
    });
    return *this;
}

template<BitKind kind>
template<typename Expr>
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE auto BitsAndBlocks::BitRef<kind>::operator=(const BitView<Expr>& other) -> BitRef&
{
    return apply(other, [](Word& dst, Word src) ALWAYS_INLINE_LAMBDA {
        dst = src;
    });
}

template<BitKind kind>
template<typename Expr>
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE auto BitsAndBlocks::BitRef<kind>::operator|=(const BitView<Expr>& other) -> BitRef&
{
    return apply(other, [](Word& dst, Word src) ALWAYS_INLINE_LAMBDA {
        dst |= src;
    });
}

template<BitKind kind>
NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void BitsAndBlocks::BitRef<kind>::clearAll()
{
    Base::m_bitsAndBlocks.forEachChunk(Base::m_bitsAndBlocks.numBlocksRelaxed(), [](Chunk& chunk) ALWAYS_INLINE_LAMBDA {
        chunk.template word<kind>() = 0;
    });
}

ALWAYS_INLINE BitsAndBlocks::SlotAndEntry BitsAndBlocks::slotAndEntryFor(unsigned blockIndex) const
{
    assertMayReadLockFree();
    ASSERT(blockIndex < capacityRelaxed());
    auto [segmentIndex, wordOffset] = wordLocationFor(blockIndex >> chunkShift);
    Chunk* segment = m_spine[segmentIndex];
    return { Slot(&segmentChunks(segment, segmentIndex)[wordOffset], blockIndex), segmentBlocks(segment, segmentIndex)[(wordOffset << chunkShift) | (blockIndex & indexMask)] };
}

ALWAYS_INLINE void BitsAndBlocks::forEachSegment(unsigned numBlocks, NOESCAPE const WTF::Invocable<void(std::span<Chunk>, std::span<BlockEntry>, unsigned)> auto& functor) const
{
    assertMayReadLockFree();
    unsigned numWords = WTF::fastBitVectorArrayLength(numBlocks);
    if (!numWords)
        return;

    functor(segmentChunks(m_spine[0], 0), segmentBlocks(m_spine[0], 0), 0u);
    if (numWords <= 1)
        return;

    unsigned wordIndex = 1;
    for (unsigned segmentIndex = 1; wordIndex < numWords; ++segmentIndex) {
        auto chunks = segmentChunks(m_spine[segmentIndex], segmentIndex);
        unsigned wordsInSegment = std::min<unsigned>(static_cast<unsigned>(chunks.size()), numWords - wordIndex);
        functor(chunks.first(wordsInSegment), segmentBlocks(m_spine[segmentIndex], segmentIndex), wordIndex);
        wordIndex += wordsInSegment;
    }
}

ALWAYS_INLINE void BitsAndBlocks::forEachChunk(unsigned numBlocks, NOESCAPE const WTF::Invocable<void(Chunk&)> auto& functor) const
{
    forEachSegment(numBlocks, [&](std::span<Chunk> chunks, std::span<BlockEntry>, unsigned) ALWAYS_INLINE_LAMBDA {
        for (auto& chunk : chunks)
            functor(chunk);
    });
}

static_assert(sizeof(BitsAndBlocks::Slot) <= 2 * sizeof(void*));
static_assert(sizeof(BitsAndBlocks::BitView<BitsAndBlocks::KindExpr<BitsAndBlocks::Kind::Live>>) == sizeof(void*));
#if !OS(WINDOWS)
// MSVC ABI does not collapse nested [[msvc::no_unique_address]] empty structs.
static_assert(sizeof(BitsAndBlocks::BitView<WTF::FastBitVectorAndWords<BitsAndBlocks::KindExpr<BitsAndBlocks::Kind::Empty>, WTF::FastBitVectorNotWords<BitsAndBlocks::KindExpr<BitsAndBlocks::Kind::Destructible>>>>) == sizeof(void*));
#endif

} // namespace BlockDirectoryDetail

} // namespace JSC
