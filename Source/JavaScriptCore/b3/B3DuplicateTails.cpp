/*
 * Copyright (C) 2016-2019 Apple Inc. All rights reserved.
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

#include "config.h"
#include "B3DuplicateTails.h"

#if ENABLE(B3_JIT)

#include "B3BasicBlockInlines.h"
#include "B3BreakCriticalEdges.h"
#include "B3CaseCollectionInlines.h"
#include "B3FixSSA.h"
#include "B3InsertionSetInlines.h"
#include "B3PhaseScope.h"
#include "B3ProcedureInlines.h"
#include "B3SwitchValue.h"
#include "B3UpsilonValue.h"
#include "B3ValueInlines.h"
#include "B3VariableValue.h"
#include <wtf/IndexSet.h>
#include <wtf/ListDump.h>

namespace JSC { namespace B3 {

namespace {

namespace B3DuplicateTailsInternal {
static constexpr bool verbose = false;
static constexpr unsigned maxThreadableBlockSize = 12;
static constexpr unsigned maxThreadableBlockSuccessors = 4;
}

class DuplicateTails {
public:
    DuplicateTails(Procedure& proc)
        : m_proc(proc)
        , m_insertionSet(proc)
        , m_maxSize(Options::maxB3TailDupBlockSize())
        , m_maxSuccessors(Options::maxB3TailDupBlockSuccessors())
    {
    }

    void run()
    {
        // Breaking critical edges introduces blocks that jump to things. Those Jumps' successors
        // become candidates for tail duplication. Prior to critical edge breaking, some of those
        // Jumps would have been Branches, and so no tail duplication would have happened.
        breakCriticalEdges(m_proc);

        m_proc.resetValueOwners();

        if (Options::useB3JumpThreading() && threadJumps()) {
            m_proc.resetReachability();
            m_proc.invalidateCFG();
            m_proc.resetValueOwners();
        }

        // Every predecessor knows the value of a Phi whose inputs are all constants, so each copy of a
        // block branching on it can fold the branch. Polymorphic calls switch on such a Phi of the callee.
        IndexSet<Value*> phisWithConstantInputs;
        IndexSet<Value*> phisWithNonConstantInputs;
        for (Value* value : m_proc.values()) {
            if (value->opcode() != Upsilon)
                continue;
            Value* phi = value->as<UpsilonValue>()->phi();
            if (value->child(0)->isConstant())
                phisWithConstantInputs.add(phi);
            else
                phisWithNonConstantInputs.add(phi);
        }
        auto branchesOnConstantPhi = [&](BasicBlock* block) {
            Value* terminal = block->last();
            if (terminal->opcode() != Branch && terminal->opcode() != Switch)
                return false;
            auto isConstantPhi = [&](Value* value) {
                return value->opcode() == Phi && value->owner == block
                    && phisWithConstantInputs.contains(value) && !phisWithNonConstantInputs.contains(value);
            };
            Value* condition = terminal->child(0);
            if (isConstantPhi(condition))
                return true;
            if (condition->numChildren() != 2)
                return false;
            return (isConstantPhi(condition->child(0)) && condition->child(1)->isConstant())
                || (isConstantPhi(condition->child(1)) && condition->child(0)->isConstant());
        };

        // Find blocks that would be candidates for tail duplication. They must be small enough
        // and they must not have too many successors.
        IndexSet<BasicBlock*> candidates;

        for (BasicBlock* block : m_proc) {
            bool threadable = branchesOnConstantPhi(block);
            if (block->size() > (threadable ? B3DuplicateTailsInternal::maxThreadableBlockSize : m_maxSize))
                continue;
            if (block->numSuccessors() > (threadable ? B3DuplicateTailsInternal::maxThreadableBlockSuccessors : m_maxSuccessors))
                continue;
            if (block->last()->type() != Void) // Demoting doesn't handle terminals with values.
                continue;

            bool canCopyBlock = true;
            for (Value* value : *block) {
                if (value->kind().isCloningForbidden()) {
                    canCopyBlock = false;
                    break;
                }
            }

            if (canCopyBlock)
                candidates.add(block);
        }

        // Collect the set of values that must be de-SSA'd.
        IndexSet<Value*> valuesToDemote;
        for (BasicBlock* block : m_proc) {
            for (Value* value : *block) {
                if (value->opcode() == Phi && candidates.contains(block))
                    valuesToDemote.add(value);
                for (Value* child : value->children()) {
                    if (child->owner != block && candidates.contains(child->owner))
                        valuesToDemote.add(child);
                }
            }
        }
        demoteValues(m_proc, valuesToDemote);
        if (B3DuplicateTailsInternal::verbose) {
            dataLog("Procedure after value demotion:\n");
            dataLog(m_proc);
        }

        for (BasicBlock* block : m_proc) {
            if (block->last()->opcode() != Jump)
                continue;

            BasicBlock* tail = block->successorBlock(0);
            if (!candidates.contains(tail))
                continue;

            // Don't tail duplicate a trivial self-loop, because the code below can't handle block and
            // tail being the same block.
            if (block == tail)
                continue;

            // We're about to change 'block'. Make sure that nobody duplicates block after this
            // point.
            candidates.remove(block);

            if (B3DuplicateTailsInternal::verbose)
                dataLog("Duplicating ", *tail, " into ", *block, "\n");

            block->removeLast(m_proc);

            HashMap<Value*, Value*> map;
            for (Value* value : *tail) {
                Value* clone = m_proc.clone(value);
                for (Value*& child : clone->children()) {
                    if (Value* replacement = map.get(child))
                        child = replacement;
                }
                if (value->type() != Void)
                    map.add(value, clone);
                block->append(clone);
            }
            block->successors() = tail->successors();
        }

        m_proc.resetReachability();
        m_proc.invalidateCFG();
    }
    
private:
    struct Thread {
        BasicBlock* predecessor { nullptr };
        FrequentedBlock target;
        Vector<BasicBlock*, 4> skippedBlocks;
        Vector<Value*, 8> valuesToClone;
        HashMap<Value*, int64_t> knownValues;
        HashMap<Value*, UpsilonValue*> phiInputs;
        bool canRemovePhiInputs { false };
    };

    static std::optional<int64_t> knownValue(Value* value, const HashMap<Value*, int64_t>& knownValues)
    {
        if (value->hasInt())
            return value->asInt();
        auto iterator = knownValues.find(value);
        if (iterator == knownValues.end())
            return std::nullopt;
        return iterator->value;
    }

    static std::optional<int64_t> evaluate(Value* value, const HashMap<Value*, int64_t>& knownValues)
    {
        auto compare = [&](auto int32Comparator, auto int64Comparator) -> std::optional<int64_t> {
            Value* left = value->child(0);
            Value* right = value->child(1);
            if (!left->type().isInt() || left->type() != right->type())
                return std::nullopt;
            auto leftValue = knownValue(left, knownValues);
            auto rightValue = knownValue(right, knownValues);
            if (!leftValue || !rightValue)
                return std::nullopt;
            if (left->type() == Int32)
                return int32Comparator(static_cast<int32_t>(*leftValue), static_cast<int32_t>(*rightValue)) ? 1 : 0;
            return int64Comparator(*leftValue, *rightValue) ? 1 : 0;
        };

        switch (value->opcode()) {
        case Equal:
            return compare([](int32_t a, int32_t b) { return a == b; }, [](int64_t a, int64_t b) { return a == b; });
        case NotEqual:
            return compare([](int32_t a, int32_t b) { return a != b; }, [](int64_t a, int64_t b) { return a != b; });
        case LessThan:
            return compare([](int32_t a, int32_t b) { return a < b; }, [](int64_t a, int64_t b) { return a < b; });
        case GreaterThan:
            return compare([](int32_t a, int32_t b) { return a > b; }, [](int64_t a, int64_t b) { return a > b; });
        case LessEqual:
            return compare([](int32_t a, int32_t b) { return a <= b; }, [](int64_t a, int64_t b) { return a <= b; });
        case GreaterEqual:
            return compare([](int32_t a, int32_t b) { return a >= b; }, [](int64_t a, int64_t b) { return a >= b; });
        case Above:
            return compare([](int32_t a, int32_t b) { return static_cast<uint32_t>(a) > static_cast<uint32_t>(b); }, [](int64_t a, int64_t b) { return static_cast<uint64_t>(a) > static_cast<uint64_t>(b); });
        case Below:
            return compare([](int32_t a, int32_t b) { return static_cast<uint32_t>(a) < static_cast<uint32_t>(b); }, [](int64_t a, int64_t b) { return static_cast<uint64_t>(a) < static_cast<uint64_t>(b); });
        case AboveEqual:
            return compare([](int32_t a, int32_t b) { return static_cast<uint32_t>(a) >= static_cast<uint32_t>(b); }, [](int64_t a, int64_t b) { return static_cast<uint64_t>(a) >= static_cast<uint64_t>(b); });
        case BelowEqual:
            return compare([](int32_t a, int32_t b) { return static_cast<uint32_t>(a) <= static_cast<uint32_t>(b); }, [](int64_t a, int64_t b) { return static_cast<uint64_t>(a) <= static_cast<uint64_t>(b); });
        default:
            return std::nullopt;
        }
    }

    static void addFactsFromIncomingEdge(BasicBlock* from, BasicBlock* to, HashMap<Value*, int64_t>& knownValues)
    {
        Value* terminal = from->last();
        switch (terminal->opcode()) {
        case Branch: {
            if (from->taken().block() == from->notTaken().block())
                return;
            bool taken = from->taken().block() == to;
            Value* condition = terminal->child(0);
            if (condition->hasInt())
                return;
            if (!taken)
                knownValues.add(condition, 0);
            else if (condition->returnsBool())
                knownValues.add(condition, 1);
            return;
        }
        case Switch: {
            SwitchValue* switchValue = terminal->as<SwitchValue>();
            if (switchValue->child(0)->hasInt())
                return;
            std::optional<int64_t> caseValue;
            for (SwitchCase switchCase : switchValue->cases(from)) {
                if (switchCase.targetBlock() != to)
                    continue;
                if (caseValue)
                    return;
                caseValue = switchCase.caseValue();
            }
            if (caseValue && switchValue->fallThrough(from) != to)
                knownValues.add(switchValue->child(0), *caseValue);
            return;
        }
        default:
            return;
        }
    }

    // A predecessor that jumps to a block whose branch is already decided on the path through the
    // predecessor, either by the constants it feeds to the block's Phis or by a branch dominating it,
    // can run a copy of the block's remaining work and jump straight to the block the branch selects.
    std::optional<Thread> findThread(BasicBlock* predecessor, BasicBlock* head)
    {
        static constexpr unsigned maxSkippedBlocks = 8;
        static constexpr unsigned maxValuesToClone = 8;
        static constexpr unsigned maxDominatingEdges = 4;

        Thread thread;
        thread.predecessor = predecessor;

        BasicBlock* edgeTarget = predecessor;
        for (unsigned i = 0; i < maxDominatingEdges && edgeTarget->numPredecessors() == 1 && edgeTarget != m_proc.at(0); ++i) {
            BasicBlock* edgeSource = edgeTarget->predecessor(0);
            if (edgeSource == edgeTarget)
                break;
            addFactsFromIncomingEdge(edgeSource, edgeTarget, thread.knownValues);
            edgeTarget = edgeSource;
        }

        for (Value* value : *predecessor) {
            if (UpsilonValue* upsilon = value->as<UpsilonValue>()) {
                if (upsilon->phi()->owner == head)
                    thread.phiInputs.set(upsilon->phi(), upsilon);
            }
        }

        std::optional<Thread> decidedThread;
        IndexSet<Value*> usedByClonedValues;
        BasicBlock* block = head;
        while (thread.skippedBlocks.size() < maxSkippedBlocks) {
            if (block == predecessor || thread.skippedBlocks.contains(block))
                break;

            FrequentedBlock next;
            bool canSkipBlock = true;
            Vector<Value*, 8> valuesToClone;
            HashMap<Value*, int64_t> knownValues = thread.knownValues;
            for (Value* value : *block) {
                if (value == block->last()) {
                    switch (value->opcode()) {
                    case Jump:
                        next = block->successor(0);
                        break;
                    case Branch:
                        if (auto condition = knownValue(value->child(0), knownValues))
                            next = *condition ? block->taken() : block->notTaken();
                        break;
                    case Switch: {
                        SwitchValue* switchValue = value->as<SwitchValue>();
                        if (auto condition = knownValue(switchValue->child(0), knownValues)) {
                            next = block->fallThrough();
                            for (SwitchCase switchCase : switchValue->cases(block)) {
                                if (switchCase.caseValue() == *condition) {
                                    next = switchCase.target();
                                    break;
                                }
                            }
                        }
                        break;
                    }
                    default:
                        break;
                    }
                    break;
                }

                // A value cloned earlier on the path reads the previous definition of this one.
                if (usedByClonedValues.contains(value)) {
                    canSkipBlock = false;
                    break;
                }

                // The facts gathered above the predecessor describe values that this path redefines.
                knownValues.remove(value);

                if (value->opcode() == Phi) {
                    UpsilonValue* upsilon = thread.phiInputs.get(value);
                    if (block != head || !upsilon) {
                        canSkipBlock = false;
                        break;
                    }
                    if (upsilon->child(0)->hasInt())
                        knownValues.add(value, upsilon->child(0)->asInt());
                    continue;
                }

                if (value->opcode() == Upsilon || value->opcode() == Get || value->opcode() == Set || value->kind().isCloningForbidden()) {
                    canSkipBlock = false;
                    break;
                }

                if (value->hasInt())
                    continue;

                if (auto result = evaluate(value, knownValues)) {
                    knownValues.add(value, *result);
                    continue;
                }

                valuesToClone.append(value);
            }

            if (!canSkipBlock || !next)
                break;
            if (thread.valuesToClone.size() + valuesToClone.size() > maxValuesToClone)
                break;

            thread.skippedBlocks.append(block);
            thread.valuesToClone.appendVector(valuesToClone);
            for (Value* value : valuesToClone) {
                for (Value* child : value->children())
                    usedByClonedValues.add(child);
            }
            thread.knownValues = WTF::move(knownValues);
            if (block->last()->opcode() != Jump && next.block() != predecessor && !thread.skippedBlocks.contains(next.block())) {
                decidedThread = thread;
                decidedThread->target = next;
            }
            block = next.block();
        }

        if (decidedThread)
            decidedThread->canRemovePhiInputs = everyOtherPredecessorSetsPhis(*decidedThread, head);
        return decidedThread;
    }

    // A Phi keeps the last value given to it, so the predecessor's Upsilons can only be dropped when
    // every other way into the head sets the Phi again.
    static bool everyOtherPredecessorSetsPhis(const Thread& thread, BasicBlock* head)
    {
        for (BasicBlock* otherPredecessor : head->predecessors()) {
            if (otherPredecessor == thread.predecessor)
                continue;
            HashSet<Value*> phis;
            for (Value* value : *otherPredecessor) {
                if (UpsilonValue* upsilon = value->as<UpsilonValue>()) {
                    if (thread.phiInputs.contains(upsilon->phi()))
                        phis.add(upsilon->phi());
                }
            }
            if (phis.size() != thread.phiInputs.size())
                return false;
        }
        return true;
    }

    bool threadJumps()
    {
        Vector<Thread> threads;
        {
            IndexSet<BasicBlock*> skippedBlocks;
            IndexSet<BasicBlock*> threadedPredecessors;
            for (BasicBlock* block : m_proc) {
                if (block->last()->opcode() != Jump)
                    continue;
                if (skippedBlocks.contains(block))
                    continue;
                BasicBlock* head = block->successorBlock(0);
                if (head == block)
                    continue;
                auto thread = findThread(block, head);
                if (!thread)
                    continue;
                bool conflicts = false;
                for (BasicBlock* skippedBlock : thread->skippedBlocks) {
                    if (threadedPredecessors.contains(skippedBlock)) {
                        conflicts = true;
                        break;
                    }
                }
                if (conflicts)
                    continue;
                for (BasicBlock* skippedBlock : thread->skippedBlocks)
                    skippedBlocks.add(skippedBlock);
                threadedPredecessors.add(block);
                threads.append(WTF::move(*thread));
            }
        }

        if (threads.isEmpty())
            return false;

        IndexSet<BasicBlock*> allSkippedBlocks;
        for (Thread& thread : threads) {
            for (BasicBlock* skippedBlock : thread.skippedBlocks)
                allSkippedBlocks.add(skippedBlock);
        }

        // Values that the skipped blocks define and other blocks use can reach those uses either
        // from their definition or from a threaded predecessor, so they go through Variables.
        HashMap<Value*, Variable*> variables;
        Vector<Value*> demotedValues;
        for (BasicBlock* block : m_proc) {
            for (Value* value : *block) {
                for (Value* child : value->children()) {
                    if (child->owner == block || !allSkippedBlocks.contains(child->owner))
                        continue;
                    if (variables.add(child, nullptr).isNewEntry)
                        demotedValues.append(child);
                }
            }
        }
        for (Value* value : demotedValues)
            variables.set(value, m_proc.addVariable(value->type()));

        HashMap<Value*, Value*> originalForGet;
        for (BasicBlock* block : m_proc) {
            for (unsigned index = 0; index < block->size(); ++index) {
                Value* value = block->at(index);
                for (Value*& child : value->children()) {
                    if (child->owner == block)
                        continue;
                    if (Variable* variable = variables.get(child)) {
                        Value* original = child;
                        child = m_insertionSet.insert<VariableValue>(index, Get, value->origin(), variable);
                        originalForGet.add(child, original);
                    }
                }
                if (Variable* variable = variables.get(value)) {
                    unsigned insertionIndex = index + 1;
                    if (value->opcode() == Phi) {
                        while (block->at(insertionIndex)->opcode() == Phi)
                            ++insertionIndex;
                    }
                    m_insertionSet.insert<VariableValue>(insertionIndex, Set, value->origin(), variable, value);
                }
            }
            m_insertionSet.execute(block);
        }

        Vector<Vector<Value*>> newValuesForThreads;
        for (Thread& thread : threads) {
            Origin origin = thread.predecessor->last()->origin();
            Vector<Value*> newValues;
            HashMap<Value*, Value*> clones;

            auto replacementFor = [&](Value* original) -> Value* {
                if (auto known = knownValue(original, thread.knownValues)) {
                    Value* constant = m_proc.addIntConstant(origin, original->type(), *known);
                    newValues.append(constant);
                    return constant;
                }
                if (UpsilonValue* upsilon = thread.phiInputs.get(original))
                    return upsilon->child(0);
                return clones.get(original);
            };

            for (Value* value : thread.valuesToClone) {
                Value* clone = m_proc.clone(value);
                for (Value*& child : clone->children()) {
                    Value* original = originalForGet.get(child);
                    if (!original)
                        original = child;
                    if (thread.skippedBlocks.contains(original->owner)) {
                        child = replacementFor(original);
                        RELEASE_ASSERT(child);
                    } else if (original != child) {
                        child = m_proc.add<VariableValue>(Get, origin, variables.get(original));
                        newValues.append(child);
                    }
                }
                newValues.append(clone);
                clones.add(value, clone);
            }

            for (Value* value : demotedValues) {
                if (!thread.skippedBlocks.contains(value->owner))
                    continue;
                Value* replacement = replacementFor(value);
                RELEASE_ASSERT(replacement);
                newValues.append(m_proc.add<VariableValue>(Set, origin, variables.get(value), replacement));
            }
            newValuesForThreads.append(WTF::move(newValues));
        }

        for (unsigned threadIndex = 0; threadIndex < threads.size(); ++threadIndex) {
            Thread& thread = threads[threadIndex];
            BasicBlock* predecessor = thread.predecessor;
            BasicBlock* head = thread.skippedBlocks.first();
            Origin origin = predecessor->last()->origin();

            if (B3DuplicateTailsInternal::verbose)
                dataLogLn("Threading ", *predecessor, " through ", listDump(thread.skippedBlocks), " to ", thread.target);

            if (thread.canRemovePhiInputs) {
                for (Value* value : *predecessor) {
                    if (UpsilonValue* upsilon = value->as<UpsilonValue>()) {
                        if (upsilon->phi()->owner == head)
                            upsilon->replaceWithNop();
                    }
                }
            }

            predecessor->removeLast(m_proc);
            for (Value* value : newValuesForThreads[threadIndex])
                predecessor->append(value);
            predecessor->appendNew<Value>(m_proc, Jump, origin);
            predecessor->setSuccessors(thread.target);
        }

        return true;
    }

    Procedure& m_proc;
    InsertionSet m_insertionSet;
    unsigned m_maxSize;
    unsigned m_maxSuccessors;
};

} // anonymous namespace

void duplicateTails(Procedure& proc)
{
    PhaseScope phaseScope(proc, "duplicateTails"_s);
    DuplicateTails duplicateTails(proc);
    duplicateTails.run();
}

} } // namespace JSC::B3

#endif // ENABLE(B3_JIT)

