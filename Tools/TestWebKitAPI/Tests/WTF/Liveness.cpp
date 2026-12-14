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
#include <wtf/Liveness.h>

#include "Helpers/Test.h"
#include <wtf/FastBitVector.h>
#include <wtf/Vector.h>

namespace TestWebKitAPI {

namespace {

struct TestLivenessAction {
    unsigned variable;
    bool isDef;
};

struct TestLivenessNode {
    unsigned index() const { return m_index; }

    unsigned m_index { 0 };
    Vector<TestLivenessNode*> successors;
    Vector<TestLivenessNode*> predecessors;
    Vector<TestLivenessAction> actions;
};

class TestLivenessCFG {
public:
    using Node = TestLivenessNode*;

    explicit TestLivenessCFG(unsigned numNodes)
        : m_nodes(numNodes)
    {
        for (unsigned i = 0; i < numNodes; ++i)
            m_nodes[i].m_index = i;
    }

    void addEdge(unsigned from, unsigned to)
    {
        m_nodes[from].successors.append(&m_nodes[to]);
        m_nodes[to].predecessors.append(&m_nodes[from]);
    }

    void addUse(unsigned block, unsigned variable)
    {
        m_nodes[block].actions.append({ variable, false });
    }

    void addDef(unsigned block, unsigned variable)
    {
        m_nodes[block].actions.append({ variable, true });
    }

    Node root() { return &m_nodes[0]; }
    unsigned numNodes() const { return m_nodes.size(); }
    Node node(unsigned index) { return &m_nodes[index]; }
    unsigned index(Node node) const { return node->index(); }
    const Vector<Node>& successors(Node node) const { return node->successors; }
    const Vector<Node>& predecessors(Node node) const { return node->predecessors; }

private:
    Vector<TestLivenessNode> m_nodes;
};

struct TestLivenessAdapter {
    using CFG = TestLivenessCFG;
    using Thing = unsigned;

    struct ActionGroup {
        TestLivenessAction action;
    };

    TestLivenessAdapter(unsigned numVariables)
        : m_numVariables(numVariables)
    {
    }

    void prepareToCompute() { }

    unsigned numIndices() const { return m_numVariables; }
    static unsigned valueToIndex(unsigned index) { return index; }
    static unsigned indexToValue(unsigned index) { return index; }
    static unsigned blockSize(CFG::Node) { return 1; }

    template<typename Func>
    void forEachUseAtTail(CFG::Node, NOESCAPE const Func&) { }

    template<typename Func>
    void forEachActionGroupDescending(CFG::Node block, NOESCAPE const Func& func)
    {
        for (size_t i = block->actions.size(); i--;)
            func(0, ActionGroup { block->actions[i] });
    }

    template<typename Func>
    void forEachUseInGroup(ActionGroup group, NOESCAPE const Func& func)
    {
        if (!group.action.isDef)
            func(group.action.variable);
    }

    template<typename Func>
    void forEachDefInGroup(ActionGroup group, NOESCAPE const Func& func)
    {
        if (group.action.isDef)
            func(group.action.variable);
    }

private:
    unsigned m_numVariables { 0 };
};

class TestLiveness : public WTF::Liveness<TestLivenessAdapter> {
    using Base = WTF::Liveness<TestLivenessAdapter>;
public:
    TestLiveness(TestLivenessCFG& cfg, unsigned numVariables)
        : Base(cfg, numVariables)
    {
    }

    void runDense() { Base::computeDense(); }
    void runSparse() { Base::computeSparse(); }
    void compactResults(std::span<const unsigned> tailNodeIndices) { Base::compact(tailNodeIndices); }
    void releaseWorkset() { Base::releaseWorkset(); }
};

static FastBitVector makeBitVector(unsigned numBits, std::span<const unsigned> setBits)
{
    FastBitVector bits(numBits);
    for (unsigned bit : setBits) {
        if (bit < numBits)
            bits[bit] = true;
    }
    return bits;
}

static void expectBitVectorEquals(const FastBitVector& actual, const FastBitVector& expected)
{
    EXPECT_EQ(actual.numBits(), expected.numBits());
    for (size_t i = 0; i < expected.numBits(); ++i)
        EXPECT_EQ(actual[i], expected[i]) << "bit " << i << " (numBits=" << expected.numBits() << ")";
}

} // namespace

TEST(WTF_Liveness, CopyAndMergeAcrossWordSizes)
{
    constexpr unsigned wordSizes[] = { 0, 1, 31, 32, 33, 63, 64, 65, 95, 96, 97, 128, 193 };
    constexpr unsigned candidateBits[] = { 0, 1, 15, 31, 32, 33, 62, 63, 64, 65, 95, 96, 97, 127, 128, 160, 192 };

    for (unsigned numVariables : wordSizes) {
        TestLivenessCFG cfg(4);
        cfg.addEdge(0, 1);
        cfg.addEdge(0, 2);
        cfg.addEdge(1, 3);
        cfg.addEdge(2, 3);
        cfg.addEdge(3, 1);

        Vector<unsigned> usedInB1;
        Vector<unsigned> usedInB2;
        Vector<unsigned> usedInB3;
        Vector<unsigned> defInB1;
        Vector<unsigned> seedBits;

        for (size_t i = 0; i < std::size(candidateBits); ++i) {
            unsigned bit = candidateBits[i];
            if (bit >= numVariables)
                continue;
            switch (i % 4) {
            case 0:
                cfg.addDef(0, bit);
                cfg.addUse(1, bit);
                usedInB1.append(bit);
                break;
            case 1:
                cfg.addUse(2, bit);
                usedInB2.append(bit);
                break;
            case 2:
                cfg.addDef(1, bit);
                cfg.addUse(3, bit);
                defInB1.append(bit);
                usedInB3.append(bit);
                break;
            case 3:
                cfg.addUse(3, bit);
                usedInB3.append(bit);
                seedBits.append(bit);
                break;
            }
        }
        if (numVariables) {
            unsigned lastBit = numVariables - 1;
            cfg.addUse(2, lastBit);
            usedInB2.append(lastBit);
        }

        TestLiveness dense(cfg, numVariables);
        dense.runDense();

        TestLiveness sparse(cfg, numVariables);
        sparse.runSparse();

        FastBitVector expectedHead[4];
        FastBitVector expectedTail[4];
        for (unsigned b = 0; b < 4; ++b) {
            expectedHead[b] = FastBitVector(numVariables);
            expectedTail[b] = FastBitVector(numVariables);
        }

        // B3 uses usedInB3 and branches to B1.
        // B1 uses usedInB1, defines defInB1, and branches to B3.
        // B2 uses usedInB2 and branches to B3.
        // B0 defines usedInB1 and branches to B1 and B2.
        FastBitVector b1Gen = makeBitVector(numVariables, usedInB1);
        FastBitVector b1Kill = makeBitVector(numVariables, defInB1);
        FastBitVector b2Gen = makeBitVector(numVariables, usedInB2);
        FastBitVector b3Gen = makeBitVector(numVariables, usedInB3);

        // B3 head = B3 gen | (B1 head) where B1 head = B1 gen | (B3 head & ~B1 kill).
        // So B3 head = B3 gen | B1 gen, and B1 head = B1 gen | (B3 gen & ~B1 kill).
        expectedHead[3] = b3Gen | b1Gen;
        expectedTail[1] = expectedHead[3];
        expectedHead[1] = b1Gen | (expectedTail[1] & ~b1Kill);
        expectedTail[3] = expectedHead[1];
        expectedTail[2] = expectedHead[3];
        expectedHead[2] = b2Gen | expectedTail[2];
        expectedTail[0] = expectedHead[1] | expectedHead[2];
        expectedHead[0] = expectedTail[0] & ~b1Gen;

        FastBitVector seed = makeBitVector(numVariables, seedBits);

        auto verifyMode = [&](const TestLiveness& liveness) {
            for (unsigned b = 0; b < 4; ++b) {
                FastBitVector headFromZero(numVariables);
                liveness.copyLiveAtHeadInto(headFromZero, cfg.node(b));
                expectBitVectorEquals(headFromZero, expectedHead[b]);

                FastBitVector headFromOnes(numVariables);
                headFromOnes.setAll();
                liveness.copyLiveAtHeadInto(headFromOnes, cfg.node(b));
                expectBitVectorEquals(headFromOnes, expectedHead[b]);

                FastBitVector tailFromZero(numVariables);
                liveness.copyLiveAtTailInto(tailFromZero, cfg.node(b));
                expectBitVectorEquals(tailFromZero, expectedTail[b]);

                FastBitVector tailFromOnes(numVariables);
                tailFromOnes.setAll();
                liveness.copyLiveAtTailInto(tailFromOnes, cfg.node(b));
                expectBitVectorEquals(tailFromOnes, expectedTail[b]);

                FastBitVector merged = seed;
                liveness.mergeLiveAtHeadInto(merged, cfg.node(b));
                FastBitVector expectedMerged = seed | expectedHead[b];
                expectBitVectorEquals(merged, expectedMerged);
            }
        };

        verifyMode(dense);
        verifyMode(sparse);
    }
}

TEST(WTF_Liveness, CompactSplitNodes)
{
    constexpr unsigned wordSizes[] = { 0, 17, 64, 75, 130 };

    for (unsigned numVariables : wordSizes) {
        // Original blocks 0..3; blocks 1 and 2 are split into head nodes (1, 2) and tail nodes (4, 5)
        // with handler edges to block 3.
        TestLivenessCFG cfg(6);
        cfg.addEdge(0, 1);
        cfg.addEdge(1, 4);
        cfg.addEdge(1, 3);
        cfg.addEdge(4, 2);
        cfg.addEdge(2, 5);
        cfg.addEdge(2, 3);
        cfg.addEdge(5, 3);

        for (unsigned bit = 0; bit < numVariables; bit += 5)
            cfg.addUse(3, bit);
        for (unsigned bit = 1; bit < numVariables; bit += 7) {
            cfg.addDef(4, bit);
            cfg.addUse(5, bit);
        }
        for (unsigned bit = 2; bit < numVariables; bit += 11) {
            cfg.addDef(0, bit);
            cfg.addUse(4, bit);
        }
        if (numVariables) {
            cfg.addDef(5, numVariables - 1);
            cfg.addUse(3, numVariables - 1);
        }

        constexpr unsigned tailIndices[] = { 0, 4, 5, 3 };

        auto verifyCompact = [&](bool useSparse) {
            TestLiveness liveness(cfg, numVariables);
            if (useSparse)
                liveness.runSparse();
            else
                liveness.runDense();

            FastBitVector expectedHead[4];
            FastBitVector expectedTail[4];
            for (unsigned b = 0; b < 4; ++b) {
                expectedHead[b] = FastBitVector(numVariables);
                expectedTail[b] = FastBitVector(numVariables);
                liveness.copyLiveAtHeadInto(expectedHead[b], cfg.node(b));
                liveness.copyLiveAtTailInto(expectedTail[b], cfg.node(tailIndices[b]));
            }

            liveness.compactResults(tailIndices);
            liveness.releaseWorkset();

            FastBitVector seed(numVariables);
            if (numVariables > 3)
                seed[3] = true;

            for (unsigned b = 0; b < 4; ++b) {
                FastBitVector actualHead(numVariables);
                actualHead.setAll();
                liveness.copyLiveAtHeadInto(actualHead, cfg.node(b));
                expectBitVectorEquals(actualHead, expectedHead[b]);

                FastBitVector actualTail(numVariables);
                actualTail.setAll();
                liveness.copyLiveAtTailInto(actualTail, cfg.node(b));
                expectBitVectorEquals(actualTail, expectedTail[b]);

                FastBitVector actualMerged = seed;
                liveness.mergeLiveAtHeadInto(actualMerged, cfg.node(b));
                FastBitVector expectedMerged = seed | expectedHead[b];
                expectBitVectorEquals(actualMerged, expectedMerged);
            }
        };

        verifyCompact(false);
        verifyCompact(true);
    }
}

TEST(WTF_Liveness, CompactNoOpWhenUnchanged)
{
    TestLivenessCFG cfg(3);
    cfg.addEdge(0, 1);
    cfg.addEdge(1, 2);
    cfg.addUse(1, 0);
    cfg.addUse(2, 65);
    cfg.addDef(1, 65);

    constexpr unsigned identity[] = { 0, 1, 2 };

    for (bool useSparse : { false, true }) {
        TestLiveness liveness(cfg, 70);
        if (useSparse)
            liveness.runSparse();
        else
            liveness.runDense();

        FastBitVector expectedHead[3];
        FastBitVector expectedTail[3];
        for (unsigned b = 0; b < 3; ++b) {
            expectedHead[b] = FastBitVector(70);
            expectedTail[b] = FastBitVector(70);
            liveness.copyLiveAtHeadInto(expectedHead[b], cfg.node(b));
            liveness.copyLiveAtTailInto(expectedTail[b], cfg.node(b));
        }

        liveness.compactResults(identity);
        liveness.releaseWorkset();

        for (unsigned b = 0; b < 3; ++b) {
            FastBitVector actualHead(70);
            liveness.copyLiveAtHeadInto(actualHead, cfg.node(b));
            expectBitVectorEquals(actualHead, expectedHead[b]);

            FastBitVector actualTail(70);
            liveness.copyLiveAtTailInto(actualTail, cfg.node(b));
            expectBitVectorEquals(actualTail, expectedTail[b]);
        }
    }
}

} // namespace TestWebKitAPI
