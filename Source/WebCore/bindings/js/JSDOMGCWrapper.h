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

template<typename Impl>
class JSDOMGCWrapper : public JSC::JSNonFinalObject {
public:
    using Base = JSC::JSNonFinalObject;
    using DOMWrapped = Impl;
    using GCWrapperRoot = Impl;
    static_assert(sizeof(JSC::JSNonFinalObject) == 16);
    static constexpr ptrdiff_t inlineObjectOffset = 16;
    static constexpr JSC::DestructionMode needsDestruction = JSC::DoesNotNeedDestruction;

    bool isOutOfLineWrapper() const { return perCellBit(); }
    Impl& wrapped() const
    {
        if (isOutOfLineWrapper()) [[unlikely]]
            return **std::bit_cast<Impl**>(std::bit_cast<uintptr_t>(this) + inlineObjectOffset);
        return *std::launder(std::bit_cast<Impl*>(std::bit_cast<uintptr_t>(this) + inlineObjectOffset));
    }
    bool isExposed() const { return isOutOfLineWrapper() || wrapped().isGCExposed(); }
    JSDOMGlobalObject* realm() const { ASSERT(isExposed()); return uncheckedDowncast<JSDOMGlobalObject>(Base::realm()); }
    JSDOMGlobalObject* realmIfExposed() const { return isExposed() ? uncheckedDowncast<JSDOMGlobalObject>(Base::realm()) : nullptr; }
    ScriptExecutionContext* scriptExecutionContext() const { return realm()->scriptExecutionContext(); }

    template<typename, JSC::SubspaceAccess> static void subspaceFor(JSC::VM&) { RELEASE_ASSERT_NOT_REACHED(); }

protected:
    JSDOMGCWrapper(JSC::VM& vm, JSC::Structure* structure)
        : Base(vm, structure)
    {
    }
};

WEBCORE_EXPORT JSC::JSObject* exposeGCObject(JSDOMGlobalObject&, JSC::JSCell*, const GCObject&);
WEBCORE_EXPORT JSC::JSObject* exposeGCObjectWithStructure(JSC::JSCell*, JSC::Structure&);
WEBCORE_EXPORT JSC::JSObject* getOrCreateOutOfLineGCWrapper(JSDOMGlobalObject&, JSC::JSCell* inlineCell);
WEBCORE_EXPORT JSC::JSObject* getCachedGCWrapper(DOMWrapperWorld&, JSC::JSCell* inlineCell);

WEBCORE_EXPORT JSC::JSObject* exposeNode(JSDOMGlobalObject&, Node&);
WEBCORE_EXPORT JSC::JSObject* getOrCreateOutOfLineNodeWrapper(JSDOMGlobalObject&, Node&);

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

WEBCORE_EXPORT const JSC::JSCell& gcWrapperOwnerCell(const JSC::JSObject& wrapper);

WEBCORE_EXPORT EventTarget* gcEventTargetForWrapper(const JSC::JSObject& wrapper);

} // namespace WebCore
