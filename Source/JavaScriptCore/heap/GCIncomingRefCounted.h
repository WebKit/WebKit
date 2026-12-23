/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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

#include <wtf/DeferrableRefCounted.h>
#include <wtf/Forward.h>
#include <wtf/StdLibExtras.h>

namespace JSC {

class JSCell;
template<typename> class GCIncomingRefCountedSet;

// A C-heap-allocated object that may have additional reference counts
// due to incoming references from the heap, which are tracked in
// reverse: the object knows its incoming references. Such objects also
// have the invariant that they don't have references back into the GC
// heap.

template<typename T>
class GCIncomingRefCounted : public DeferrableRefCounted<T> {
public:
    GCIncomingRefCounted() = default;

    ~GCIncomingRefCounted()
    {
        if (hasVectorOfCells())
            delete vectorOfCells();
    }

    size_t numberOfIncomingReferences() const
    {
        if (hasVectorOfCells())
            return vectorOfCells()->size();
        size_t count = 0;
        while (count < numberOfInlineCells && m_cells[count])
            ++count;
        return count;
    }

    JSCell* incomingReferenceAt(size_t index) const
    {
        ASSERT(index < numberOfIncomingReferences());
        if (hasVectorOfCells())
            return vectorOfCells()->at(index);
        return m_cells[index];
    }

    // It's generally not a good idea to call this directly, since if this
    // returns true, you're supposed to add this object to the GC's list.
    // Call GCIncomingRefCountedSet::addReference() instead.
    bool addIncomingReference(JSCell*);

    // Drops each incoming reference for which the filter returns false. Returns true if
    // none remain: the object then leaves the GC's custody, and if its refcount is zero
    // it is passed to destroyFunction. A caller whose filter can return false must be
    // walking the GC's list and remove the object from it when this returns true, or the
    // list is left pointing at a freed or untracked object.
    bool filterIncomingReferences(NOESCAPE const Invocable<bool(JSCell*)> auto& filterFunction, NOESCAPE const Invocable<void(T*)> auto& destroyFunction);

private:
    template<typename> friend class GCIncomingRefCountedSet;

    static constexpr uintptr_t vectorFlag = 1;

    bool hasAnyIncoming() const { return !!m_cells[0]; }
    bool hasVectorOfCells() const { return std::bit_cast<uintptr_t>(m_cells[0]) & vectorFlag; }

    // An ArrayBuffer typically has a few wrappers (the JSArrayBuffer plus a view or two). They are kept in the
    // object itself, so that neither adding them nor checking them in the GC end phase touches another allocation.
    static constexpr unsigned numberOfInlineCells = 3;
    using VectorOfCells = Vector<JSCell*, 4>;

    VectorOfCells* vectorOfCells() const
    {
        ASSERT(hasVectorOfCells());
        return std::bit_cast<VectorOfCells*>(std::bit_cast<uintptr_t>(m_cells[0]) & ~vectorFlag);
    }

    bool m_needsFilteringIncomingReferences { false };

    // Used cells come first and unused slots are null. If m_cells[0] has the low bit set, that word
    // is a tagged VectorOfCells* holding all the cells, and the other slots are null.
    std::array<JSCell*, numberOfInlineCells> m_cells { };
};

} // namespace JSC
