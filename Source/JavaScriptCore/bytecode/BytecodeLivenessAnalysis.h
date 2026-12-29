/*
 * Copyright (C) 2013-2023 Apple Inc. All rights reserved.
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

#include "BytecodeBasicBlock.h"
#include "BytecodeGraph.h"
#include "CodeBlock.h"
#include <array>
#include <optional>
#include <wtf/BitSet.h>
#include <wtf/FastBitVector.h>
#include <wtf/Liveness.h>

namespace JSC {

class BytecodeKills;
class FullBytecodeLiveness;

// We model our bytecode effects like the following and insert the liveness calculation points.
//
// <- BeforeUse
//     Use
// <- AfterUse
//     Use by exception handlers
//     Def
enum class LivenessCalculationPoint : uint8_t {
    BeforeUse,
    AfterUse,
};

// Splits each BytecodeGraph block covered by an exception handler into an empty head node (with
// edges to the tail node and handler target) and a tail node so handler edges are ordinary CFG edges.
class BytecodeLivenessCFG {
    WTF_MAKE_NONCOPYABLE(BytecodeLivenessCFG);
public:
    struct Node {
        unsigned m_index { UINT_MAX };

        unsigned index() const { return m_index; }
        explicit operator bool() const { return m_index != UINT_MAX; }
        const Node* operator->() const LIFETIME_BOUND { return this; }
        bool operator==(const Node&) const = default;
    };

    struct NodeData {
        unsigned blockIndex;
        unsigned predBegin;
        unsigned predEnd;
        std::array<unsigned, 2> splitSuccessors { UINT_MAX, UINT_MAX };
    };

    BytecodeLivenessCFG() = default;

    template<typename CodeBlockType>
    void initialize(CodeBlockType*, BytecodeGraph&);

    void releaseTemporaryData()
    {
        m_graph = nullptr;
        m_nodes.clear();
        m_predStorage.clear();
        m_tailNodeIndex.clear();
    }

    unsigned numNodes() const { return m_nodes.size(); }
    Node node(unsigned index) const { return Node { index }; }
    Node root() const { return Node { 0 }; }
    unsigned index(Node node) const { return node.index(); }
    unsigned index(unsigned node) const { return node; }

    const BytecodeGraph& graph() const LIFETIME_BOUND { return *m_graph; }
    NodeData data(Node node) const { return m_nodes[node.index()]; }

    std::span<const unsigned> successors(Node node) const LIFETIME_BOUND
    {
        NodeData info = m_nodes[node.index()];
        if (info.splitSuccessors[0] != UINT_MAX)
            return m_nodes[node.index()].splitSuccessors;
        return m_graph->at(info.blockIndex).successors().span();
    }

    std::span<const Node> predecessors(Node node) const LIFETIME_BOUND
    {
        NodeData info = m_nodes[node.index()];
        return m_predStorage.span().subspan(info.predBegin, info.predEnd - info.predBegin);
    }

    bool hasSplitBlocks() const { return !m_tailNodeIndex.isEmpty(); }
    std::span<const unsigned> tailNodeIndices() const LIFETIME_BOUND { return m_tailNodeIndex.span(); }

private:
    BytecodeGraph* m_graph { nullptr };
    Vector<NodeData> m_nodes;
    Vector<Node> m_predStorage;
    Vector<unsigned> m_tailNodeIndex;
};

template<typename CodeBlockType>
struct BytecodeLivenessAdapter {
    typedef BytecodeLivenessCFG CFG;
    typedef unsigned Thing;

    struct ActionGroup {
        BytecodeIndex step;
        bool isDef;
    };

    explicit BytecodeLivenessAdapter(const BytecodeLivenessCFG& cfg LIFETIME_BOUND)
        : m_bytecodeCFG(cfg)
    {
    }

    void prepareToCompute() { }

    unsigned numIndices() const { return m_numVariables; }
    static unsigned valueToIndex(unsigned index) { return index; }
    static unsigned indexToValue(unsigned index) { return index; }

    // Bytecode has no late uses at block tails; returning 1 keeps boundary 0 below blockSize.
    static unsigned blockSize(CFG::Node) { return 1; }

    template<typename Func>
    void forEachUseAtTail(CFG::Node, NOESCAPE const Func&) { }

    template<typename Func>
    void forEachActionGroupDescending(CFG::Node, NOESCAPE const Func&);

    template<typename Func>
    void forEachUseInGroup(ActionGroup, NOESCAPE const Func&);
    template<typename Func>
    void forEachDefInGroup(ActionGroup, NOESCAPE const Func&);

protected:
    const BytecodeLivenessCFG& m_bytecodeCFG;
    CodeBlockType* m_codeBlock { nullptr };
    const JSInstructionStream* m_instructions { nullptr };
    unsigned m_numVariables { 0 };
};

struct BytecodeLivenessCFGStorage {
    BytecodeLivenessCFG m_bytecodeCFG;
};

template<typename CodeBlockType>
class BytecodeLiveness : private BytecodeLivenessCFGStorage, private WTF::Liveness<BytecodeLivenessAdapter<CodeBlockType>> {
    using Base = WTF::Liveness<BytecodeLivenessAdapter<CodeBlockType>>;
public:
    BytecodeLiveness()
        : Base(m_bytecodeCFG, m_bytecodeCFG)
    {
    }

    void compute(CodeBlockType*, const JSInstructionStream&, BytecodeGraph&);

    void copyLiveAtHeadOfBlock(unsigned blockIndex, FastBitVector& out) const
    {
        Base::copyLiveAtHeadInto(out, BytecodeLivenessCFG::Node { blockIndex });
    }

    void copyLiveAtTailOfBlock(unsigned blockIndex, FastBitVector& out) const
    {
        Base::copyLiveAtTailInto(out, BytecodeLivenessCFG::Node { blockIndex });
    }

    void mergeLiveAtHeadOfBlock(unsigned blockIndex, FastBitVector& out) const
    {
        Base::mergeLiveAtHeadInto(out, BytecodeLivenessCFG::Node { blockIndex });
    }

    unsigned numVariables() const { return this->m_numVariables; }
};

class BytecodeLivenessPropagation {
public:
    template<typename CodeBlockType>
    static std::optional<unsigned> handlerBlockIndexForBlock(CodeBlockType*, BytecodeGraph&, const JSBytecodeBasicBlock&);

    template<typename CodeBlockType, typename UseFunctor>
    static void stepOverBytecodeIndexUse(CodeBlockType*, const JSInstructionStream&, BytecodeIndex, NOESCAPE const UseFunctor&);
    template<typename CodeBlockType, typename DefFunctor>
    static void stepOverBytecodeIndexDef(CodeBlockType*, const JSInstructionStream&, BytecodeIndex, NOESCAPE const DefFunctor&);

    template<typename CodeBlockType>
    static void stepOverInstruction(CodeBlockType*, const JSInstructionStream&, const BytecodeLiveness<CodeBlockType>&, std::optional<unsigned> handlerBlockIndex, BytecodeIndex, FastBitVector& out);

    template<typename CodeBlockType, typename Instructions>
    static FastBitVector getLivenessInfoAtInstruction(CodeBlockType*, const Instructions&, BytecodeGraph&, const BytecodeLiveness<CodeBlockType>&, BytecodeIndex);
};

class BytecodeLivenessAnalysis : private BytecodeLivenessPropagation {
    WTF_MAKE_TZONE_ALLOCATED(BytecodeLivenessAnalysis);
    WTF_MAKE_NONCOPYABLE(BytecodeLivenessAnalysis);
public:
    friend class BytecodeLivenessPropagation;
    BytecodeLivenessAnalysis(CodeBlock*);

    FastBitVector getLivenessInfoAtInstruction(CodeBlock* codeBlock, BytecodeIndex bytecodeIndex) { return BytecodeLivenessPropagation::getLivenessInfoAtInstruction(codeBlock, codeBlock->instructions(), m_graph, m_liveness, bytecodeIndex); }

    std::unique_ptr<FullBytecodeLiveness> computeFullLiveness(CodeBlock*);

    BytecodeGraph& graph() LIFETIME_BOUND { return m_graph; }

private:
    void dumpResults(CodeBlock*);

    BytecodeGraph m_graph;
    BytecodeLiveness<CodeBlock> m_liveness;
};

NODELETE WTF::BitSet<maxNumCheckpointTmps> tmpLivenessForCheckpoint(const CodeBlock&, BytecodeIndex);

inline bool operandIsAlwaysLive(int operand);
inline bool operandThatIsNotAlwaysLiveIsLive(const FastBitVector& out, int operand);
inline bool operandIsLive(const FastBitVector& out, int operand);
inline bool isValidRegisterForLiveness(int operand);

} // namespace JSC
