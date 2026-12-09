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

#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/JSObject.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/JSDOMGlobalObject.h>

namespace JSC {
class ThrowScope;
class WeakHandleOwner;
}

namespace WebCore {

class EventTarget;
class JSValueInWrappedObject;
class Node;
class ScriptExecutionContext;

// Base of every GC JS class. The C++ object lives at cell + 16 (inline cell), or, for an
// isolated-world wrapper (perCellBit set, 32-byte cell), cell + 16 holds a pointer to it.
template<typename Impl> // Impl = the GC root C++ type (Event)
class JSDOMGCWrapper : public JSC::JSNonFinalObject {
public:
    using Base = JSC::JSNonFinalObject;
    using DOMWrapped = Impl;
    using GCWrapperRoot = Impl; // Not redefined by subclasses; derives from (or is) Impl::GCRootType.
    static_assert(sizeof(JSC::JSNonFinalObject) == 16);
    static constexpr ptrdiff_t inlineObjectOffset = 16;
    // The JS part has nothing to destroy; the subspace's IsoHeapCellType destroys the C++ object.
    static constexpr JSC::DestructionMode needsDestruction = JSC::DoesNotNeedDestruction;

    bool isOutOfLineWrapper() const { return perCellBit(); }
    Impl& wrapped() const
    {
        if (isOutOfLineWrapper()) [[unlikely]]
            return **std::bit_cast<Impl**>(std::bit_cast<uintptr_t>(this) + inlineObjectOffset);
        return *std::launder(std::bit_cast<Impl*>(std::bit_cast<uintptr_t>(this) + inlineObjectOffset));
    }
    bool isExposed() const { return isOutOfLineWrapper() || wrapped().isGCExposed(); }
    JSDOMGlobalObject* realm() const { RELEASE_ASSERT(isExposed()); return uncheckedDowncast<JSDOMGlobalObject>(Base::realm()); }
    JSDOMGlobalObject* realmIfExposed() const { return isExposed() ? uncheckedDowncast<JSDOMGlobalObject>(Base::realm()) : nullptr; }
    ScriptExecutionContext* scriptExecutionContext() const { return realm()->scriptExecutionContext(); }

    // Never JSC::allocateCell'd: inline cells come from allocateGCObjectImpl, out-of-line
    // cells from allocateOutOfLineGCWrapperCell.
    template<typename, JSC::SubspaceAccess> static void subspaceFor(JSC::VM&) { RELEASE_ASSERT_NOT_REACHED(); }

protected:
    JSDOMGCWrapper(JSC::VM& vm, JSC::Structure* structure) : Base(vm, structure) { }
};

// NEVER_INLINE. The GCObject is the cell's object upcast by the caller, which knows its static type; the cell's
// GCTypeInfo is looked up only if the cell is not exposed yet.
WEBCORE_EXPORT JSC::JSObject* exposeGCObject(JSDOMGlobalObject&, JSC::JSCell*, const GCObject&);
WEBCORE_EXPORT JSC::JSObject* exposeGCObjectWithStructure(JSC::JSCell*, JSC::Structure&); // custom elements, ctor fallback
WEBCORE_EXPORT JSC::JSObject* getOrCreateOutOfLineGCWrapper(JSDOMGlobalObject&, JSC::JSCell* inlineCell); // isolated worlds
WEBCORE_EXPORT JSC::JSObject* getCachedGCWrapper(DOMWrapperWorld&, JSC::JSCell* inlineCell); // nullptr if none

// Nodes (phase3-spec §10.1; bindings/js/JSNodeCustom.cpp). A node is exposed, and gets its isolated-world
// wrappers, in the realm of its document (globalObjectForNode), not the caller's; a document makes its window's
// wrapper first.
WEBCORE_EXPORT JSC::JSObject* exposeNode(JSDOMGlobalObject&, Node&); // NEVER_INLINE
WEBCORE_EXPORT JSC::JSObject* getOrCreateOutOfLineNodeWrapper(JSDOMGlobalObject&, Node&);

// toJS for GC objects (C's generated code calls it).
template<typename Impl> ALWAYS_INLINE JSC::JSValue toJSGCObject(JSDOMGlobalObject& globalObject, Impl& impl)
{
    if (globalObject.world().isNormal()) [[likely]] {
        ASSERT_WITH_SECURITY_IMPLICATION(gcCell(impl)->heap() == &globalObject.vm().heap);
        if (impl.isGCExposed()) [[likely]]
            return gcCell(impl);
        if constexpr (std::is_base_of_v<Node, Impl>)
            return exposeNode(globalObject, impl);
        else
            return exposeGCObject(globalObject, gcCell(impl), static_cast<const GCObject&>(impl));
    }
    if constexpr (std::is_base_of_v<Node, Impl>)
        return getOrCreateOutOfLineNodeWrapper(globalObject, impl);
    else
        return getOrCreateOutOfLineGCWrapper(globalObject, gcCell(impl));
}

// The cell that owns per-object JS state for a wrapper: the inline cell for GC wrappers
// (whichever world), the wrapper itself otherwise.
WEBCORE_EXPORT const JSC::JSCell& gcWrapperOwnerCell(const JSC::JSObject& wrapper);

// The EventTarget of a GC wrapper (inline or out-of-line) whose C++ class is an EventTarget, else null.
// For jsEventTargetCast and JSEventTarget::toWrapped: a GC EventTarget's JS class does not have
// JSEventTarget in its ClassInfo chain (phase3-spec N12; INTERFACE-CHANGES P3G-1).
WEBCORE_EXPORT EventTarget* gcEventTargetForWrapper(const JSC::JSObject& wrapper);

} // namespace WebCore
