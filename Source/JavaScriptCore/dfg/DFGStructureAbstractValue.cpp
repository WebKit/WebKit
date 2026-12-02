/*
 * Copyright (C) 2014, 2015 Apple Inc. All rights reserved.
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
#include "DFGStructureAbstractValue.h"

#if ENABLE(DFG_JIT)

#include "DFGGraph.h"
#include "JSCJSValueInlines.h"

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC::DFG {

#if ASSERT_ENABLED
void StructureAbstractValue::assertIsRegistered(Graph& graph) const
{
    if (isTop())
        return;
    
    for (unsigned i = size(); i--;)
        graph.assertIsRegistered(atUnwatched(i).get());
}
#endif // ASSERT_ENABLED

void StructureAbstractValue::watchSlow(Graph& graph) const
{
    ASSERT(needsWatch());
    ASSERT(!isTop());
    m_set.forEach([&](RegisteredStructure structure) {
        graph.watch(structure.get());
    });
}

void StructureAbstractValue::clearWatchedOrMakeTopIfUnwatched(Graph& graph)
{
    if (!needsWatch())
        return;

    bool allWatched = true;
    m_set.forEach([&](RegisteredStructure structure) {
        if (!graph.isWatched(structure.get()))
            allWatched = false;
    });
    if (allWatched)
        setNeedsWatch(false);
    else
        makeTop();
}

void StructureAbstractValue::clobber()
{
    if (isTop())
        return;

    setClobbered(true);
        
    if (m_set.isThin()) {
        if (!m_set.singleEntry())
            return;
        if (!m_set.singleEntry()->dfgMayWatch()) {
            makeTopWhenThin();
            return;
        }
        setNeedsWatch(true);
        return;
    }

    for (auto& item : m_set.list()->lengthSpan() | std::views::reverse) {
        if (!item->dfgMayWatch()) {
            makeTop();
            return;
        }
    }

    setNeedsWatch(true);
}

void StructureAbstractValue::observeTransition(RegisteredStructure from, RegisteredStructure to)
{
    ASSERT(!from->dfgMayWatch());

    if (isTop())
        return;
    
    if (!m_set.contains(from))
        return;

    if (needsWatch()) {
        makeTop();
        return;
    }
    
    if (!m_set.add(to))
        return;
    
    if (m_set.size() > polymorphismLimit)
        makeTop();
}

void StructureAbstractValue::observeTransitions(const TransitionVector& vector)
{
    if (isTop())
        return;
    
    RegisteredStructureSet newStructures;
    for (unsigned i = vector.size(); i--;) {
        ASSERT(!vector[i].previous->dfgMayWatch());

        if (!m_set.contains(vector[i].previous))
            continue;

        if (needsWatch()) {
            makeTop();
            return;
        }
        
        newStructures.add(vector[i].next);
    }
    
    if (!m_set.merge(newStructures))
        return;
    
    if (m_set.size() > polymorphismLimit)
        makeTop();
}

bool StructureAbstractValue::add(RegisteredStructure structure)
{
    if (isTop())
        return false;

    if (needsWatch() && !structure->dfgMayWatch()) {
        makeTop();
        return true;
    }
    
    if (!m_set.add(structure))
        return false;
    
    if (m_set.size() > polymorphismLimit)
        makeTop();
    
    return true;
}

bool StructureAbstractValue::merge(const RegisteredStructureSet& other)
{
    if (isTop())
        return false;

    if (needsWatch()) {
        bool allWatchable = true;
        other.forEach([&](RegisteredStructure structure) {
            if (!structure->dfgMayWatch())
                allWatchable = false;
        });
        if (!allWatchable) {
            makeTop();
            return true;
        }
    }
    
    return mergeNotTop(other);
}

bool StructureAbstractValue::mergeSlow(const StructureAbstractValue& other)
{
    // It isn't immediately obvious that the code below is doing the right thing, so let's go
    // through it.
    //
    // This not clobbered, other not clobbered: Clearly, we don't want to make anything clobbered
    // since we just have two sets and we are merging them. mergeNotTop() can handle this just
    // fine.
    //
    // This clobbered, other clobbered: Clobbered means that we have a set of things, plus we
    // temporarily have the set of all things but the latter will go away once we hit the next
    // invalidation point. This allows us to merge two clobbered sets the natural way. For now
    // the set will still be TOP (and so we keep the clobbered bit set), but we know that after
    // invalidation, we will have the union of the this and other.
    //
    // This clobbered, other not clobbered: It's safe to merge in other for both before and after
    // invalidation, so long as we leave the clobbered bit set. Before invalidation this has no
    // effect since the set will still appear to have all things in it. The way to think about
    // what invalidation would do is imagine if we had a set A that was clobbered and a set B
    // that wasn't and we considered the following two cases. Note that we expect A to be the
    // same at the end in both cases:
    //
    //            A.merge(B)                             InvalidationPoint
    //            InvalidationPoint                      A.merge(B)
    //
    // The fact that we expect A to be the same in both cases means that we want to merge other
    // into this but keep the clobbered bit.
    //
    // This not clobbered, other clobbered: This is just the converse of the previous case. We
    // want to merge other into this and set the clobbered bit.
    
    bool changed = false;
    
    if (!isClobbered() && other.isClobbered()) {
        setClobbered(true);
        changed = true;
    }

    if (needsWatch() != other.needsWatch()) {
        const RegisteredStructureSet& unwatchedSet = needsWatch() ? other.m_set : m_set;
        bool allWatchable = true;
        unwatchedSet.forEach([&](RegisteredStructure structure) {
            if (!structure->dfgMayWatch())
                allWatchable = false;
        });
        if (!allWatchable) {
            makeTop();
            return true;
        }
        if (!needsWatch()) {
            setNeedsWatch(true);
            changed = true;
        }
    }
    
    changed |= mergeNotTop(other.m_set);
    
    return changed;
}

bool StructureAbstractValue::mergeNotTop(const RegisteredStructureSet& other)
{
    if (!m_set.merge(other))
        return false;
    
    if (m_set.size() > polymorphismLimit)
        makeTop();
    
    return true;
}

void StructureAbstractValue::filter(Graph& graph, const RegisteredStructureSet& other)
{
    if (isTop()) {
        m_set = other;
        setNeedsWatch(false);
        return;
    }
    
    if (isClobbered()) {
        if (other.size() > m_set.size() + clobberedSupremacyThreshold)
            return; // Keep the clobbered set.
        
        m_set = other;
        setClobbered(false);
        setNeedsWatch(false);
        return;
    }

    if (!needsWatch()) {
        m_set.filter(other);
        return;
    }

    if (m_set.isSubsetOf(other))
        return;

    if (other.isSubsetOf(m_set)) {
        m_set = other;
        setNeedsWatch(false);
        return;
    }

    watchSlow(graph);
    m_set.filter(other);
    setNeedsWatch(false);
}

void StructureAbstractValue::filter(const StructureAbstractValue& other)
{
    if (other.isTop())
        return;
    
    if (other.isClobbered()) {
        if (isTop())
            return;
        
        if (!isClobbered()) {
            if (m_set.size() > other.m_set.size() + clobberedSupremacyThreshold)
                *this = other; // Keep the clobbered set.
            return;
        }

        m_set.filter(other.m_set);
        if (other.needsWatch())
            setNeedsWatch(true);
        return;
    }

    if (isTop()) {
        *this = other;
        return;
    }

    if (isClobbered()) {
        if (other.m_set.size() > m_set.size() + clobberedSupremacyThreshold)
            return;
        *this = other;
        return;
    }

    size_t oldSize = m_set.size();
    m_set.filter(other.m_set);
    if (m_set.size() == other.m_set.size())
        setNeedsWatch(other.needsWatch());
    else if (m_set.size() != oldSize && other.needsWatch())
        setNeedsWatch(true);
}

void StructureAbstractValue::filterSlow(SpeculatedType type)
{
    if (!(type & SpecCell)) {
        clear();
        return;
    }
    
    ASSERT(!isTop());
    
    m_set.genericFilter(
        [&] (RegisteredStructure structure) {
            return !!(speculationFromStructure(structure.get()) & type);
        });
}

void StructureAbstractValue::filterClassInfoSlow(Graph& graph, const ClassInfo* classInfo)
{
    ASSERT(!isTop());
    if (needsWatch()) {
        bool allMatch = true;
        m_set.forEach([&](RegisteredStructure structure) {
            if (!structure->classInfoForCells()->isSubClassOf(classInfo))
                allMatch = false;
        });
        if (allMatch)
            return;
        watchSlow(graph);
        setNeedsWatch(false);
    }
    m_set.genericFilter(
        [&] (RegisteredStructure structure) {
            return structure->classInfoForCells()->isSubClassOf(classInfo);
        });
}

bool StructureAbstractValue::contains(Graph& graph, RegisteredStructure structure) const
{
    if (isInfinite())
        return true;
    
    if (m_set.contains(structure))
        return true;

    watch(graph);
    return false;
}

bool StructureAbstractValue::containsUnwatched(Structure* structure) const
{
    ASSERT(!needsWatch());
    if (isInfinite())
        return true;
    
    return m_set.toStructureSet().contains(structure);
}

bool StructureAbstractValue::isSubsetOf(Graph& graph, const RegisteredStructureSet& other) const
{
    if (!isSubsetOfUnwatched(other))
        return false;

    watch(graph);
    return true;
}

bool StructureAbstractValue::isSubsetOfUnwatched(const RegisteredStructureSet& other) const
{
    if (isInfinite())
        return false;
    
    return m_set.isSubsetOf(other);
}

bool StructureAbstractValue::isSubClassOf(Graph& graph, const ClassInfo* classInfo) const
{
    if (isInfinite())
        return false;

    // Note that this function returns true if the structure set is empty.
    for (const RegisteredStructure structure : m_set) {
        if (!structure->classInfoForCells()->isSubClassOf(classInfo))
            return false;
    }
    watch(graph);
    return true;
}

bool StructureAbstractValue::isNotSubClassOf(Graph& graph, const ClassInfo* classInfo) const
{
    if (isInfinite())
        return false;

    // Note that this function returns true if the structure set is empty.
    for (const RegisteredStructure structure : m_set) {
        if (structure->classInfoForCells()->isSubClassOf(classInfo))
            return false;
    }
    watch(graph);
    return true;
}

bool StructureAbstractValue::equalsSlow(const StructureAbstractValue& other) const
{
    ASSERT(m_set.m_pointer != other.m_set.m_pointer);
    ASSERT(!isTop());
    ASSERT(!other.isTop());
    
    return m_set == other.m_set
        && m_set.getReservedFlags() == other.m_set.getReservedFlags();
}

void StructureAbstractValue::dumpInContext(PrintStream& out, DumpContext* context) const
{
    if (isClobbered())
        out.print("Clobbered:");
    
    if (isTop())
        out.print("TOP");
    else
        out.print(inContext(m_set.toStructureSet(), context));
}

void StructureAbstractValue::dump(PrintStream& out) const
{
    dumpInContext(out, nullptr);
}

void StructureAbstractValue::validateReferences(const TrackedReferences& trackedReferences) const
{
    if (isTop())
        return;
    m_set.validateReferences(trackedReferences);
}

} // namespace JSC::DFG

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

#endif // ENABLE(DFG_JIT)
