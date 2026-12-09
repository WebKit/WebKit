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

#pragma once

// The marking fast path of the generated root visitChildren of [GCAllocated] classes (CodeGeneratorJS.pm,
// GenerateGCAllocatedVisitChildren). Only generated bindings include this header, so changing it does not
// rebuild the rest of WebCore.

#include "GCAllocation.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/IsoHeapCellType.h>
#include <JavaScriptCore/SlotVisitor.h>
#include <JavaScriptCore/Subspace.h>
#include <wtf/Atomics.h>

namespace WebCore {

// GCTypeInfo::forCell() without the call: the subspace's IsoHeapCellType carries the GCTypeInfo. The cell must be an
// inline GC cell (not an isolated-world wrapper).
ALWAYS_INLINE const GCTypeInfo& gcTypeInfoForInlineCell(const JSC::JSCell* cell)
{
    auto* type = cell->subspace()->heapCellType();
    RELEASE_ASSERT(type->isIsoHeapCellType());
    return *static_cast<const GCTypeInfo*>(static_cast<const JSC::IsoHeapCellType*>(type)->clientData());
}

// True if the real collector may skip the JSObject part (Structure and butterfly) of an inline GC cell: the cell is
// unexposed in commonVM(), so its Structure is its class's inert Structure, which GCDOMHeap's Dpin constraint roots in
// every collection, and it has no butterfly (JS never saw it). Exposure stores the new Structure with JSCell::setStructure(),
// whose write barrier re-greys a visited cell, so a cell exposed during concurrent marking is visited again, fully.
// The verifier (AbstractSlotVisitor) and heap snapshots still see every edge.
template<typename Visitor>
ALWAYS_INLINE bool canSkipJSObjectPartOfInlineGCCell(const JSC::JSCell* cell, const GCTypeInfo& info, Visitor& visitor)
{
    if constexpr (!std::is_same_v<Visitor, JSC::SlotVisitor>) {
        UNUSED_PARAM(cell);
        UNUSED_PARAM(info);
        UNUSED_PARAM(visitor);
        return false;
    } else {
        if (visitor.isAnalyzingHeap()) [[unlikely]]
            return false;
        // Set once by the first allocation of the class in commonVM(), before any cell has this Structure. A cell of
        // another VM has another inert Structure and is visited fully.
        auto* inertStructure = WTF::atomicLoad<WTF::MemoryOrder::Relaxed>(&info.mainVMInertStructure);
        return inertStructure && cell->structureID().decode() == inertStructure;
    }
}

} // namespace WebCore
