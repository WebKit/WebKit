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

#include <JavaScriptCore/GCIncomingRefCounted.h>
#include <JavaScriptCore/Heap.h>

namespace JSC {

template<typename T>
bool GCIncomingRefCounted<T>::addIncomingReference(JSCell* cell)
{
    ASSERT(cell);
    ASSERT(!(std::bit_cast<uintptr_t>(cell) & vectorFlag));

    if (!hasAnyIncoming()) {
        m_cells[0] = cell;
        this->setIsDeferred(true);
        ASSERT(!hasVectorOfCells());
        return true;
    }

    ASSERT(Heap::heap(incomingReferenceAt(0)) == Heap::heap(cell));

    if (hasVectorOfCells()) {
        vectorOfCells()->append(cell);
        return false;
    }

    for (auto& slot : m_cells) {
        if (!slot) {
            slot = cell;
            return false;
        }
    }

    auto* vector = new VectorOfCells();
    for (auto& slot : m_cells) {
        vector->append(slot);
        slot = nullptr;
    }
    vector->append(cell);
    ASSERT(!(std::bit_cast<uintptr_t>(vector) & vectorFlag));
    m_cells[0] = std::bit_cast<JSCell*>(std::bit_cast<uintptr_t>(vector) | vectorFlag);
    ASSERT(hasVectorOfCells());
    return false;
}

template<typename T>
bool GCIncomingRefCounted<T>::filterIncomingReferences(NOESCAPE const Invocable<bool(JSCell*)> auto& filterFunction, NOESCAPE const Invocable<void(T*)> auto& destroyFunction)
{
    constexpr bool verbose = false;

    if (verbose)
        dataLog("Filtering incoming references.\n");

    if (!hasAnyIncoming()) {
        ASSERT(!this->isDeferred());
        ASSERT(this->refCount());
        if (verbose)
            dataLog("    Has no incoming.\n");
        return false;
    }

    ASSERT(this->isDeferred());

    if (hasVectorOfCells()) {
        auto* vector = vectorOfCells();
        if (verbose)
            dataLog("   Has ", vector->size(), " entries.\n");
        for (size_t i = 0; i < vector->size(); ++i) {
            if (filterFunction(vector->at(i)))
                continue;
            vector->at(i--) = vector->last();
            vector->removeLast();
        }

        if (vector->size() > numberOfInlineCells) {
            if (verbose)
                dataLog("   Still has ", vector->size(), " entries.\n");
            return false;
        }

        if (verbose)
            dataLog("   Shrinking to ", vector->size(), " inline entries.\n");
        m_cells = { };
        for (size_t i = 0; i < vector->size(); ++i)
            m_cells[i] = vector->at(i);
        delete vector;
    } else {
        unsigned survivorCount = 0;
        for (unsigned i = 0; i < numberOfInlineCells && m_cells[i]; ++i) {
            JSCell* cell = std::exchange(m_cells[i], nullptr);
            if (filterFunction(cell))
                m_cells[survivorCount++] = cell;
        }
    }

    ASSERT(!hasVectorOfCells());
    if (hasAnyIncoming())
        return false;

    if (verbose)
        dataLog("   Removing.\n");
    if (this->setIsDeferredBase(false))
        SUPPRESS_MEMORY_UNSAFE_CAST destroyFunction(static_cast<T*>(this));
    return true;
}

} // namespace JSC
