/*
 * Copyright (C) 2013-2017 Apple Inc. All rights reserved.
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

#include "BytecodeGraph.h"
#include "BytecodeLivenessAnalysis.h"
#include "BytecodeUseDef.h"
#include "CodeBlock.h"
#include "InterpreterInlines.h"

namespace JSC {

inline bool virtualRegisterIsAlwaysLive(VirtualRegister reg)
{
    return !reg.isLocal();
}

inline bool virtualRegisterThatIsNotAlwaysLiveIsLive(const FastBitVector& out, VirtualRegister reg)
{
    unsigned local = reg.toLocal();
    if (local >= out.numBits())
        return false;
    return out[local];
}

inline bool virtualRegisterIsLive(const FastBitVector& out, VirtualRegister operand)
{
    return virtualRegisterIsAlwaysLive(operand) || virtualRegisterThatIsNotAlwaysLiveIsLive(out, operand);
}

inline bool isValidRegisterForLiveness(VirtualRegister operand)
{
    if (operand.isConstant())
        return false;
    return operand.isLocal();
}

template<typename CodeBlockType>
inline void BytecodeLivenessCFG::initialize(CodeBlockType* codeBlock, BytecodeGraph& graph)
{
    m_graph = &graph;
    unsigned numBlocks = graph.size();
    bool hasExceptionHandlers = codeBlock->numberOfExceptionHandlers() > 0;
    m_nodes.reserveInitialCapacity(hasExceptionHandlers ? numBlocks * 2 : numBlocks);
    for (unsigned b = 0; b < numBlocks; ++b)
        m_nodes.append(NodeData { b, 0, 0, { UINT_MAX, UINT_MAX } });

    if (hasExceptionHandlers) {
        m_tailNodeIndex.resize(numBlocks);
        for (unsigned b = 0; b < numBlocks; ++b) {
            m_tailNodeIndex[b] = b;
            if (graph[b].isEntryBlock() || graph[b].isExitBlock())
                continue;
            auto handlerBlockIndex = BytecodeLivenessPropagation::handlerBlockIndexForBlock(codeBlock, graph, graph[b]);
            if (!handlerBlockIndex)
                continue;
            unsigned nextNodeIndex = m_nodes.size();
            m_nodes[b].splitSuccessors = { nextNodeIndex, *handlerBlockIndex };
            m_nodes.append(NodeData { b, 0, 0, { UINT_MAX, UINT_MAX } });
            m_tailNodeIndex[b] = nextNodeIndex;
        }
        if (m_nodes.size() == numBlocks)
            m_tailNodeIndex.clear();
    }

    unsigned numNodes = m_nodes.size();
    Vector<unsigned, 64> predCounts;
    predCounts.fill(0, numNodes);
    unsigned totalEdges = 0;
    for (unsigned u = 0; u < numNodes; ++u) {
        for (unsigned succ : successors(Node { u })) {
            ++predCounts[succ];
            ++totalEdges;
        }
    }
    m_predStorage.resize(totalEdges);
    unsigned offset = 0;
    for (unsigned u = 0; u < numNodes; ++u) {
        unsigned count = predCounts[u];
        m_nodes[u].predBegin = offset;
        m_nodes[u].predEnd = offset + count;
        predCounts[u] = offset;
        offset += count;
    }
    for (unsigned u = 0; u < numNodes; ++u) {
        for (unsigned succ : successors(Node { u }))
            m_predStorage[predCounts[succ]++] = Node { u };
    }
}

template<typename CodeBlockType>
template<typename Func>
inline void BytecodeLivenessAdapter<CodeBlockType>::forEachActionGroupDescending(CFG::Node block, NOESCAPE const Func& func)
{
    BytecodeLivenessCFG::NodeData info = m_bytecodeCFG.data(block);
    if (info.splitSuccessors[0] != UINT_MAX)
        return;
    const auto& graph = m_bytecodeCFG.graph();
    if (graph.at(info.blockIndex).isEntryBlock() || graph.at(info.blockIndex).isExitBlock())
        return;
    unsigned cursor = graph.at(info.blockIndex).leaderOffset() + graph.at(info.blockIndex).totalLength();
    unsigned instCount = graph.at(info.blockIndex).delta().size();
    for (unsigned i = instCount; i--;) {
        cursor -= graph.at(info.blockIndex).delta()[i];
        BytecodeIndex bytecodeIndex(cursor);
        auto numberOfCheckpoints = m_instructions->at(bytecodeIndex)->numberOfCheckpoints();
        for (Checkpoint checkpoint = numberOfCheckpoints; checkpoint--;) {
            BytecodeIndex step = bytecodeIndex.withCheckpoint(checkpoint);
            func(0, ActionGroup { step, true });
            func(0, ActionGroup { step, false });
        }
    }
}

template<typename CodeBlockType>
template<typename Func>
inline void BytecodeLivenessAdapter<CodeBlockType>::forEachUseInGroup(ActionGroup group, NOESCAPE const Func& func)
{
    if (!group.isDef) {
        BytecodeLivenessPropagation::stepOverBytecodeIndexUse(m_codeBlock, *m_instructions, group.step, [&](unsigned bitIndex) {
            ASSERT(bitIndex < m_numVariables);
            func(bitIndex);
        });
    }
}

template<typename CodeBlockType>
template<typename Func>
inline void BytecodeLivenessAdapter<CodeBlockType>::forEachDefInGroup(ActionGroup group, NOESCAPE const Func& func)
{
    if (group.isDef) {
        BytecodeLivenessPropagation::stepOverBytecodeIndexDef(m_codeBlock, *m_instructions, group.step, [&](unsigned bitIndex) {
            ASSERT(bitIndex < m_numVariables);
            func(bitIndex);
        });
    }
}

template<typename CodeBlockType>
inline void BytecodeLiveness<CodeBlockType>::compute(CodeBlockType* codeBlock, const JSInstructionStream& instructions, BytecodeGraph& graph)
{
    m_bytecodeCFG.initialize(codeBlock, graph);
    this->m_codeBlock = codeBlock;
    this->m_instructions = &instructions;
    this->m_numVariables = codeBlock->numCalleeLocals();
    Base::compute();
    this->m_codeBlock = nullptr;
    this->m_instructions = nullptr;
    if (m_bytecodeCFG.hasSplitBlocks())
        Base::compact(m_bytecodeCFG.tailNodeIndices());
    Base::releaseWorkset();
    m_bytecodeCFG.releaseTemporaryData();
}

template<typename CodeBlockType>
inline std::optional<unsigned> BytecodeLivenessPropagation::handlerBlockIndexForBlock(CodeBlockType* codeBlock, BytecodeGraph& graph, const JSBytecodeBasicBlock& block)
{
    ASSERT(!block.isEntryBlock() && !block.isExitBlock());
    if (!codeBlock->numberOfExceptionHandlers())
        return std::nullopt;
    unsigned leaderOffset = block.leaderOffset();
    auto* handler = codeBlock->handlerForBytecodeIndex(BytecodeIndex(leaderOffset));
#if ASSERT_ENABLED
    unsigned cursor = leaderOffset;
    for (uint8_t delta : block.delta()) {
        ASSERT(codeBlock->handlerForBytecodeIndex(BytecodeIndex(cursor)) == handler);
        cursor += delta;
    }
    ASSERT(cursor == leaderOffset + block.totalLength());
#endif
    if (!handler)
        return std::nullopt;
    auto* handlerBlock = graph.findBasicBlockWithLeaderOffset(handler->target);
    ASSERT(handlerBlock);
    return handlerBlock->index();
}

template<typename CodeBlockType, typename DefFunctor>
inline void BytecodeLivenessPropagation::stepOverBytecodeIndexDef(CodeBlockType* codeBlock, const JSInstructionStream& instructions, BytecodeIndex bytecodeIndex, NOESCAPE const DefFunctor& def)
{
    auto* instruction = instructions.at(bytecodeIndex).ptr();
    computeDefsForBytecodeIndex(
        codeBlock, instruction, bytecodeIndex.checkpoint(),
        [&](VirtualRegister operand) {
            if (isValidRegisterForLiveness(operand))
                def(operand.toLocal());
        });
}

template<typename CodeBlockType, typename UseFunctor>
inline void BytecodeLivenessPropagation::stepOverBytecodeIndexUse(CodeBlockType* codeBlock, const JSInstructionStream& instructions, BytecodeIndex bytecodeIndex, NOESCAPE const UseFunctor& use)
{
    auto* instruction = instructions.at(bytecodeIndex).ptr();
    computeUsesForBytecodeIndex(
        codeBlock, instruction, bytecodeIndex.checkpoint(),
        [&](VirtualRegister operand) {
            if (isValidRegisterForLiveness(operand))
                use(operand.toLocal());
        });
}

template<typename CodeBlockType>
inline void BytecodeLivenessPropagation::stepOverInstruction(CodeBlockType* codeBlock, const JSInstructionStream& instructions, const BytecodeLiveness<CodeBlockType>& liveness, std::optional<unsigned> handlerBlockIndex, BytecodeIndex bytecodeIndex, FastBitVector& out)
{
    auto use = [&](unsigned bitIndex) {
        out[bitIndex] = true;
    };
    auto def = [&](unsigned bitIndex) {
        out[bitIndex] = false;
    };
    auto numberOfCheckpoints = instructions.at(bytecodeIndex)->numberOfCheckpoints();
    for (Checkpoint checkpoint = numberOfCheckpoints; checkpoint--;) {
        BytecodeIndex step = bytecodeIndex.withCheckpoint(checkpoint);
        stepOverBytecodeIndexDef(codeBlock, instructions, step, def);
        if (handlerBlockIndex)
            liveness.mergeLiveAtHeadOfBlock(*handlerBlockIndex, out);
        stepOverBytecodeIndexUse(codeBlock, instructions, step, use);
    }
}

template<typename CodeBlockType, typename Instructions>
inline FastBitVector BytecodeLivenessPropagation::getLivenessInfoAtInstruction(CodeBlockType* codeBlock, const Instructions& instructions, BytecodeGraph& graph, const BytecodeLiveness<CodeBlockType>& liveness, BytecodeIndex bytecodeIndex)
{
    ASSERT_WITH_MESSAGE(!bytecodeIndex.checkpoint(), "getLivenessInfoAtInstruction can't be used to ask questions about checkpoints");
    auto* block = graph.findBasicBlockForBytecodeOffset(bytecodeIndex.offset());
    ASSERT(block);
    ASSERT(!block->isEntryBlock());
    ASSERT(!block->isExitBlock());

    unsigned blockIndex = block->index();
    unsigned leaderOffset = block->leaderOffset();
    FastBitVector out(codeBlock->numCalleeLocals());
    if (bytecodeIndex.offset() == leaderOffset) {
        liveness.copyLiveAtHeadOfBlock(blockIndex, out);
        return out;
    }

    liveness.copyLiveAtTailOfBlock(blockIndex, out);
    auto handlerBlockIndex = handlerBlockIndexForBlock(codeBlock, graph, *block);

    unsigned cursor = graph.at(blockIndex).totalLength();
    unsigned instCount = graph.at(blockIndex).delta().size();
    for (unsigned i = instCount; i--;) {
        cursor -= graph.at(blockIndex).delta()[i];
        BytecodeIndex currentIndex(leaderOffset + cursor);
        if (bytecodeIndex.offset() > currentIndex.offset())
            break;
        stepOverInstruction(codeBlock, instructions, liveness, handlerBlockIndex, currentIndex, out);
    }

    return out;
}

} // namespace JSC
