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
#include "JSDOMGCWrapper.h"

#include "DOMWrapperWorld.h"
#include "Event.h"
#include "GCDOMHeap.h"
#if ASSERT_ENABLED
#include "JSNodeCustom.h"
#endif
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/IsoSubspaceInlines.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/LocalAllocatorInlines.h>
#include <JavaScriptCore/WeakInlines.h>

namespace WebCore {

using namespace JSC;

// getDOMStructure<JSFoo>(globalObject), from the global object's slot for the type once it is filled.
static Structure* exposedStructure(const GCTypeInfo& info, JSDOMGlobalObject& globalObject)
{
    // A cell of this type exists, so the type has its index (GCDOMHeap::spaceFor()).
    unsigned index = info.index.load(std::memory_order_relaxed);
    ASSERT(index);
    if (auto* structure = globalObject.exposedGCStructure(index)) [[likely]]
        return structure;
    auto* structure = info.exposedStructure(globalObject.vm(), globalObject);
    globalObject.setExposedGCStructure(index, *structure);
    return structure;
}

// info is GCTypeInfo::forCell(cell) and gcObject the cell's GCObject, which the caller has.
static JSObject* exposeCell(JSCell* cell, const GCTypeInfo& info, const GCObject& gcObject, Structure* structure, JSDOMGlobalObject* globalObject)
{
    auto& vm = cell->vm();
    auto* object = asObject(cell);
    ASSERT(&info == &GCTypeInfo::forCell(cell));
    ASSERT_WITH_SECURITY_IMPLICATION(&gcObject == &info.asGCObject(cellBody(cell)));

    if (structure) {
        // Born exposed (GCExposureScope) or the constructor's fallback (§3.3, §4.3).
        RELEASE_ASSERT(structure->realm());
        RELEASE_ASSERT(structure->classInfoForCells() == info.jsClassInfo);
        if (cell->structure() != structure)
            object->setStructure(vm, structure);
    } else if (!cell->structure()->realm()) {
        // Lazy exposure: the inert, realm-less Structure becomes the realm's Structure. The
        // Structure store comes first, then the bit.
        auto* realmStructure = exposedStructure(info, *globalObject);
        RELEASE_ASSERT(realmStructure->classInfoForCells() == cell->structure()->classInfoForCells());
        object->setStructure(vm, realmStructure);
    }
#if ASSERT_ENABLED
    // The JS class of an event's cell is fixed by its C++ class. It must be the one that the event's
    // interface type selected when wrappers were created by the event factory (spec §5.4).
    if (cell->type() == static_cast<JSC::JSType>(JSEventType)) {
        auto& event = *static_cast<Event*>(cellBody(cell));
        ASSERT(object->structure()->classInfoForCells() == expectedJSClassInfoForEventInterface(event.interfaceType()));
    }
    // Likewise for nodes: the JS class fixed by WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER must be the one the
    // node's interface selects (expectedJSClassInfoForNode(), phase3-spec §3.3, §15.3 step 8).
    if (cell->type() >= static_cast<JSC::JSType>(JSNodeType)) {
        auto& node = *static_cast<Node*>(cellBody(cell));
        ASSERT(object->structure()->classInfoForCells() == expectedJSClassInfoForNode(node));
    }
#endif
    gcDOMHeap(vm).didExposeCell(cell, gcObject, info);
    return object;
}

NEVER_INLINE JSObject* exposeGCObject(JSDOMGlobalObject& globalObject, JSCell* cell, const GCObject& gcObject)
{
    // A VM mismatch, such as a commonVM object exposed in a paint-worklet VM, is fatal.
    RELEASE_ASSERT(cell->heap() == &globalObject.vm().heap);
    ASSERT(globalObject.world().isNormal());
    if (gcObject.isGCExposed())
        return asObject(cell);
    return exposeCell(cell, GCTypeInfo::forCell(cell), gcObject, nullptr, &globalObject);
}

JSObject* exposeGCObjectWithStructure(JSCell* cell, Structure& structure)
{
    RELEASE_ASSERT(cell->heap() == &structure.vm().heap);
    auto& info = GCTypeInfo::forCell(cell);
    return exposeCell(cell, info, info.asGCObject(cellBody(cell)), &structure, nullptr);
}

JSObject* getCachedGCWrapper(DOMWrapperWorld& world, JSCell* inlineCell)
{
    if (world.isNormal()) {
        if (GCTypeInfo::forCell(inlineCell).asGCObject(cellBody(inlineCell)).isGCExposed())
            return asObject(inlineCell);
        return nullptr;
    }
    return world.wrappers().get(cellBody(inlineCell));
}

JSObject* getOrCreateOutOfLineGCWrapper(JSDOMGlobalObject& globalObject, JSCell* inlineCell)
{
    auto& world = globalObject.world();
    ASSERT(!world.isNormal());
    RELEASE_ASSERT(inlineCell->heap() == &globalObject.vm().heap);
    void* impl = cellBody(inlineCell);
    if (auto* wrapper = world.wrappers().get(impl))
        return wrapper;
    // JSFoo::createOutOfLine caches the wrapper itself (key: wrapperKey(&impl) == cell + 16);
    // JSFooOutOfLineOwner::finalize removes it.
    auto& info = GCTypeInfo::forCell(inlineCell);
    auto* structure = exposedStructure(info, globalObject);
    auto* wrapper = info.createOutOfLineWrapper(structure, globalObject, impl);
    ASSERT(world.wrappers().get(impl) == wrapper);
    return wrapper;
}

EventTarget* gcEventTargetForWrapper(const JSObject& wrapper)
{
    // Any cell: tryForCell() is null unless the subspace is a GC DOM one.
    auto* cell = const_cast<JSCell*>(&gcWrapperOwnerCell(wrapper));
    auto* info = GCTypeInfo::tryForCell(cell);
    if (!info || !info->asEventTarget)
        return nullptr;
    return info->asEventTarget(cellBody(cell));
}

const JSCell& gcWrapperOwnerCell(const JSObject& wrapper)
{
    if (wrapper.perCellBit() && gcDOMHeap(wrapper.vm()).isOutOfLineWrapperCell(&wrapper)) [[unlikely]] {
        auto impl = *std::bit_cast<uintptr_t*>(std::bit_cast<uintptr_t>(&wrapper) + 16);
        return *std::bit_cast<JSCell*>(impl - 16);
    }
    return wrapper;
}

} // namespace WebCore
