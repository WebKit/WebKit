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
#include "BytecodeExecutionCostEstimate.h"

#include "CodeBlock.h"
#include "PreciseJumpTargetsInlines.h"
#include <algorithm>
#include <wtf/CommaPrinter.h>

namespace JSC {

static unsigned executionCostWeight(OpcodeID opcodeID)
{
    switch (opcodeID) {
    case op_loop_hint:
    case op_check_traps:
    case op_jmp:
    case op_nop:
    case op_debug:
    case op_profile_type:
    case op_profile_control_flow:
    case op_super_sampler_begin:
    case op_super_sampler_end:
        return 0;
    default:
        return 1;
    }
}

double BytecodeExecutionCostEstimate::loopIterationCost(JSInstructionStream::Offset header) const
{
    auto* loop = tryBinarySearch<const Loop, JSInstructionStream::Offset>(m_loops, m_loops.size(), header, [](const Loop* loop) {
        return loop->header;
    });
    if (!loop)
        return 0;
    return loop->iterationCost;
}

template<typename Block>
BytecodeExecutionCostEstimate BytecodeExecutionCostEstimate::computeImpl(Block* codeBlock, const JSInstructionStream& instructions)
{
    using Offset = JSInstructionStream::Offset;

    Vector<Offset, 8> targets;
    auto collectTargets = [&](const JSInstructionStream::Ref& instruction) {
        targets.shrink(0);
        extractStoredJumpTargetsForInstruction(codeBlock, instruction, [&](int32_t relativeOffset) {
            targets.append(instruction.offset() + relativeOffset);
        });
    };

    // A backward jump to an op_loop_hint ends an iteration of that loop, and the loop body spans
    // from there to the last such jump. Other backward jumps, such as the ones from out-of-line
    // exception handler entries back into a try body, do not form loops.
    struct LoopRange {
        Offset header;
        Offset end;
    };
    Vector<LoopRange, 8> loopRanges;
    for (const auto& instruction : instructions) {
        if (!isBranch(instruction->opcodeID()))
            continue;
        collectTargets(instruction);
        for (Offset target : targets) {
            if (target <= instruction.offset() && instructions.at(target)->opcodeID() == op_loop_hint)
                loopRanges.append({ target, instruction.offset() });
        }
    }
    if (!loopRanges.isEmpty()) {
        std::ranges::sort(loopRanges, [](const LoopRange& a, const LoopRange& b) {
            return a.header < b.header || (a.header == b.header && a.end > b.end);
        });
        unsigned uniqueCount = 0;
        for (auto& range : loopRanges) {
            if (uniqueCount && loopRanges[uniqueCount - 1].header == range.header)
                continue;
            loopRanges[uniqueCount++] = range;
        }
        loopRanges.shrink(uniqueCount);
    }

    struct Region {
        Offset header;
        Offset end;
        unsigned id;
        unsigned parentId;
        double savedProbability;
        double savedCost;
    };
    Vector<Region, 8> regions;

    // Probability that the current bytecode runs, per entry of the innermost region: one call of the
    // function body, or one iteration of a loop.
    double probability = 1;
    double cost = 0;
    unsigned currentRegionId = 0;
    unsigned nextRegionId = 1;
    Offset currentRegionEnd = std::numeric_limits<Offset>::max();

    // Pending flow remembers the region it was sent from, so that a jump that enters a loop body
    // from outside its header (such as a generator resuming inside a loop) is not mixed into that
    // loop's per-iteration probabilities. It is a min-heap on the target since the walk visits
    // offsets in increasing order.
    struct Flow {
        Offset target;
        unsigned regionId;
        double amount;
    };
    Vector<Flow, 16> pending;

    BytecodeExecutionCostEstimate result;
    result.m_loops.reserveInitialCapacity(loopRanges.size());

    auto popRegion = [&] {
        Region region = regions.takeLast();
        result.m_loops.append({ region.header, static_cast<float>(cost) });
        // Inner loop work is charged by the inner loop itself, and execution that entered the loop
        // is assumed to leave through its end.
        probability = region.savedProbability;
        cost = region.savedCost;
        currentRegionId = region.parentId;
        currentRegionEnd = regions.isEmpty() ? std::numeric_limits<Offset>::max() : regions.last().end;
    };

    auto sendFlow = [&](Offset from, Offset target, double amount) {
        // Backward jumps end the iteration, and jumps past the end of the innermost loop leave it.
        if (target <= from || target > currentRegionEnd || !(amount > 0))
            return;
        pending.append({ target, currentRegionId, amount });
        std::ranges::push_heap(pending, std::ranges::greater { }, &Flow::target);
    };

    size_t nextLoop = 0;
    for (const auto& instruction : instructions) {
        Offset offset = instruction.offset();
        while (!regions.isEmpty() && offset > regions.last().end)
            popRegion();

        while (!pending.isEmpty() && pending.first().target <= offset) {
            std::ranges::pop_heap(pending, std::ranges::greater { }, &Flow::target);
            Flow flow = pending.takeLast();
            if (flow.target == offset && flow.regionId == currentRegionId)
                probability += flow.amount;
        }

        while (nextLoop < loopRanges.size() && loopRanges[nextLoop].header < offset)
            ++nextLoop;
        if (nextLoop < loopRanges.size() && loopRanges[nextLoop].header == offset) {
            Offset end = std::min(loopRanges[nextLoop].end, currentRegionEnd);
            regions.append({ offset, end, nextRegionId, currentRegionId, probability, cost });
            currentRegionId = nextRegionId++;
            currentRegionEnd = end;
            probability = 1;
            cost = 0;
            ++nextLoop;
        }

        OpcodeID opcodeID = instruction->opcodeID();
        cost += probability * executionCostWeight(opcodeID);

        if (isBranch(opcodeID)) {
            collectTargets(instruction);
            switch (opcodeID) {
            case op_switch_imm:
            case op_switch_char:
            case op_switch_string: {
                double share = probability / std::max<size_t>(targets.size(), 1);
                for (Offset target : targets)
                    sendFlow(offset, target, share);
                probability = 0;
                break;
            }
            case op_jmp:
                for (Offset target : targets)
                    sendFlow(offset, target, probability);
                probability = 0;
                break;
            default: {
                double share = probability * 0.5;
                for (Offset target : targets)
                    sendFlow(offset, target, share);
                probability -= share;
                break;
            }
            }
        } else if (isTerminal(opcodeID) || isThrow(opcodeID))
            probability = 0;
    }

    while (!regions.isEmpty())
        popRegion();
    std::ranges::sort(result.m_loops, { }, &Loop::header);
    return result;
}

BytecodeExecutionCostEstimate BytecodeExecutionCostEstimate::compute(CodeBlock* codeBlock)
{
    return computeImpl(codeBlock, codeBlock->instructions());
}

void BytecodeExecutionCostEstimate::dump(PrintStream& out) const
{
    CommaPrinter comma;
    for (auto& loop : m_loops)
        out.print(comma, "loop bc#", loop.header, " ", loop.iterationCost);
}

} // namespace JSC
