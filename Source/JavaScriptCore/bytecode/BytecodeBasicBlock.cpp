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

#include "config.h"
#include "BytecodeBasicBlock.h"

#include "CodeBlock.h"
#include "PreciseJumpTargets.h"
#include "StrongInlines.h"
#include "UnlinkedCodeBlockGenerator.h"

namespace JSC {

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(BytecodeBasicBlock);

template<typename OpcodeTraits>
BytecodeBasicBlock<OpcodeTraits>::BytecodeBasicBlock(const typename InstructionStreamType::Ref& instruction, unsigned blockIndex)
    : m_leaderOffset(instruction.offset())
    , m_totalLength(0)
    , m_index(blockIndex)
{
    addLength(instruction->size());
}

template<typename OpcodeTraits>
BytecodeBasicBlock<OpcodeTraits>::BytecodeBasicBlock(typename BytecodeBasicBlock<OpcodeTraits>::SpecialBlockType blockType, unsigned blockIndex)
    : m_leaderOffset(blockType == BytecodeBasicBlock<OpcodeTraits>::EntryBlock ? 0 : UINT_MAX)
    , m_totalLength(blockType == BytecodeBasicBlock<OpcodeTraits>::EntryBlock ? 0 : UINT_MAX)
    , m_index(blockIndex)
{
}

template<typename OpcodeTraits>
void BytecodeBasicBlock<OpcodeTraits>::addLength(unsigned bytecodeLength)
{
    m_delta.append(bytecodeLength);
    m_totalLength += bytecodeLength;
}

template<typename OpcodeTraits>
void BytecodeBasicBlock<OpcodeTraits>::shrinkToFit()
{
    if (m_delta.capacity() > deltaInlineCapacity)
        m_delta.shrinkToFit();
    if (m_successors.capacity() > successorsInlineCapacity)
        m_successors.shrinkToFit();
}

template<typename OpcodeTraits>
template<typename Block>
auto BytecodeBasicBlock<OpcodeTraits>::computeImpl(Block* codeBlock, const InstructionStreamType& instructions) -> BasicBlockVector
{
    BasicBlockVector basicBlocks;
    Vector<typename InstructionStreamType::Offset, 32> jumpTargets;
    computePreciseJumpTargets(codeBlock, instructions, jumpTargets);
    ASSERT(std::ranges::is_sorted(jumpTargets));

    auto linkBlocks = [&] (BytecodeBasicBlock<OpcodeTraits>& from, BytecodeBasicBlock<OpcodeTraits>& to) {
        from.addSuccessor(to);
    };

    auto startsBlockAfter = [](typename OpcodeTraits::OpcodeID opcodeID) {
        return isBranch(opcodeID) || isTerminal(opcodeID) || isThrow(opcodeID);
    };

    auto isJumpTarget = [&](typename OpcodeTraits::OpcodeID opcodeID, size_t& cursor, unsigned bytecodeOffset) {
        while (cursor < jumpTargets.size() && jumpTargets[cursor] < bytecodeOffset)
            ++cursor;
        if (opcodeID == op_catch)
            return true;
        return cursor < jumpTargets.size() && jumpTargets[cursor] == bytecodeOffset;
    };

    {
        // Blocks hold inline buffers, so size the vector once to avoid moving them on growth.
        unsigned numberOfBlocks = 3;
        bool leaderFollows = false;
        size_t jumpTargetCursor = 0;
        for (const auto& instruction : instructions) {
            auto opcodeID = instruction->opcodeID();
            if (leaderFollows || isJumpTarget(opcodeID, jumpTargetCursor, instruction.offset()))
                ++numberOfBlocks;
            leaderFollows = startsBlockAfter(opcodeID);
        }
        basicBlocks.reserveInitialCapacity(numberOfBlocks);
        {
            // Entry block.
            basicBlocks.constructAndAppend(BytecodeBasicBlock<OpcodeTraits>::EntryBlock, basicBlocks.size());
            // First block.
            basicBlocks.constructAndAppend(BytecodeBasicBlock<OpcodeTraits>::EntryBlock, basicBlocks.size());
            linkBlocks(basicBlocks[0], basicBlocks[1]);
        }

        auto* current = &basicBlocks.last();
        auto appendBlock = [&] (const typename InstructionStreamType::Ref& instruction) -> BytecodeBasicBlock<OpcodeTraits>* {
            basicBlocks.constructAndAppend(instruction, basicBlocks.size());
            return &basicBlocks.last();
        };
        bool nextInstructionIsLeader = false;
        jumpTargetCursor = 0;
        for (const auto& instruction : instructions) {
            auto bytecodeOffset = instruction.offset();
            auto opcodeID = instruction->opcodeID();

            bool createdBlock = false;
            if (nextInstructionIsLeader || isJumpTarget(opcodeID, jumpTargetCursor, bytecodeOffset)) {
                current = appendBlock(instruction);
                createdBlock = true;
                nextInstructionIsLeader = false;
            }

            if (startsBlockAfter(opcodeID))
                nextInstructionIsLeader = true;

            if (createdBlock)
                continue;

            current->addLength(instruction->size());
        }
        // Exit block.
        basicBlocks.constructAndAppend(BytecodeBasicBlock<OpcodeTraits>::ExitBlock, basicBlocks.size());
        ASSERT(basicBlocks.size() == numberOfBlocks);
        ASSERT(basicBlocks.last().isExitBlock());
    }
    // After this point, we never change basicBlocks.
    ASSERT(std::ranges::is_sorted(basicBlocks, { }, &BytecodeBasicBlock<OpcodeTraits>::leaderOffset));

    auto blockWithLeader = [&](unsigned leaderOffset) -> auto& {
        auto* block = tryBinarySearch<BytecodeBasicBlock<OpcodeTraits>, unsigned>(basicBlocks, basicBlocks.size(), leaderOffset, [](auto* block) {
            return block->leaderOffset();
        });
        RELEASE_ASSERT(block);
        return *block;
    };

    // Link basic blocks together.
    for (unsigned i = 0; i < basicBlocks.size(); i++) {
        auto& block = basicBlocks[i];

        if (block.isEntryBlock() || block.isExitBlock())
            continue;

        bool fallsThrough = true;
        for (unsigned visitedLength = 0; visitedLength < block.totalLength();) {
            auto instruction = instructions.at(block.leaderOffset() + visitedLength);
            auto opcodeID = instruction->opcodeID();

            visitedLength += instruction->size();

            // If we found a terminal bytecode, link to the exit block.
            if (isTerminal(opcodeID)) {
                ASSERT(instruction.offset() + instruction->size() == block.leaderOffset() + block.totalLength());
                linkBlocks(block, basicBlocks.last());
                fallsThrough = false;
                break;
            }

            // If we found a throw, get the HandlerInfo for this instruction to see where we will jump.
            // If there isn't one, treat this throw as a terminal. This is true even if we have a finally
            // block because the finally block will create its own catch, which will generate a HandlerInfo.
            if (isThrow(opcodeID)) {
                ASSERT(instruction.offset() + instruction->size() == block.leaderOffset() + block.totalLength());
                auto* handler = codeBlock->handlerForBytecodeIndex(BytecodeIndex(instruction.offset()));
                fallsThrough = false;
                if (!handler) {
                    linkBlocks(block, basicBlocks.last());
                    break;
                }
                linkBlocks(block, blockWithLeader(handler->target));
                break;
            }

            // If we found a branch, link to the block(s) that we jump to.
            if (isBranch(opcodeID)) {
                ASSERT(instruction.offset() + instruction->size() == block.leaderOffset() + block.totalLength());
                Vector<typename InstructionStreamType::Offset, 1> bytecodeOffsetsJumpedTo;
                findJumpTargetsForInstruction(codeBlock, instruction, bytecodeOffsetsJumpedTo);

                ASSERT(!bytecodeOffsetsJumpedTo.isEmpty());
                std::ranges::sort(bytecodeOffsetsJumpedTo);
                removeRepeatedElements(bytecodeOffsetsJumpedTo);
                for (auto bytecodeOffset : bytecodeOffsetsJumpedTo)
                    linkBlocks(block, blockWithLeader(bytecodeOffset));

                if (isUnconditionalBranch(opcodeID))
                    fallsThrough = false;

                break;
            }
        }

        // If we fall through then link to the next block in program order.
        if (fallsThrough) {
            ASSERT(i + 1 < basicBlocks.size());
            auto& nextBlock = basicBlocks[i + 1];
            if (!block.successors().contains(nextBlock.index()))
                linkBlocks(block, nextBlock);
        }
    }

    unsigned index = 0;
    for (auto& basicBlock : basicBlocks) {
        basicBlock.shrinkToFit();
        ASSERT_UNUSED(index, basicBlock.index() == index++);
    }

    return basicBlocks;
}

template<>
auto BytecodeBasicBlock<JSOpcodeTraits>::compute(CodeBlock* codeBlock, const JSInstructionStream& instructions) -> BasicBlockVector
{
    return computeImpl(codeBlock, instructions);
}

template<>
auto BytecodeBasicBlock<JSOpcodeTraits>::compute(UnlinkedCodeBlockGenerator* codeBlock, const JSInstructionStream& instructions) -> BasicBlockVector
{
    return computeImpl(codeBlock, instructions);
}

} // namespace JSC
