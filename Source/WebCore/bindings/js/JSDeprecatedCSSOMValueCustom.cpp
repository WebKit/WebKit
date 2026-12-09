/*
 * Copyright (C) 2007-2021 Apple Inc. All rights reserved.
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
#include "JSDeprecatedCSSOMValue.h"

#include "CSSStyleDeclaration.h"
#include "JSDOMWrapperCache.h"
#include "JSDeprecatedCSSOMPrimitiveValue.h"
#include "JSDeprecatedCSSOMValueList.h"
#include "JSNode.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <JavaScriptCore/StructureInlines.h>

namespace WebCore {
using namespace JSC;

bool JSDeprecatedCSSOMValueOwner::isReachableFromOpaqueRoots(JSC::Handle<JSC::Unknown> handle, void*, AbstractSlotVisitor& visitor, ASCIILiteral* reason)
{
    JSDeprecatedCSSOMValue* jsCSSValue = downcast<JSDeprecatedCSSOMValue>(handle.slot()->asCell());
    if (!jsCSSValue->hasCustomProperties())
        return false;

    // Expandos survive while the declaration that created the value is alive (it is a GC object; this wrapper traces it).
    // Cannot ref on the GC thread.
    SUPPRESS_UNCOUNTED_LOCAL auto* owner = jsCSSValue->wrapped().ownerForGCThread();
    if (!owner || !visitor.isMarked(gcCell(*owner)))
        return false;

    if (reason) [[unlikely]]
        *reason = "CSSStyleDeclaration is alive"_s;
    return true;
}

template<typename Visitor>
void JSDeprecatedCSSOMValue::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    // The value keeps its declaration alive, as its Ref did (DeprecatedCSSOMValue::owner()). Cannot ref on the GC thread.
    if (SUPPRESS_UNCOUNTED_LOCAL auto* owner = wrapped().ownerForGCThread())
        visitor.appendUnbarriered(gcCell(*owner));
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSDeprecatedCSSOMValue);

static JSValue createDeprecatedCSSOMValueWrapper(JSDOMGlobalObject* globalObject, Ref<DeprecatedCSSOMValue>&& value)
{
    if (value->isValueList())
        return createWrapper<DeprecatedCSSOMValueList>(globalObject, WTF::move(value));
    // Expose CSS-wide keywords as plain CSSValues to keep the existing behavior.
    if (RefPtr primitiveValue = dynamicDowncast<DeprecatedCSSOMPrimitiveValue>(value); primitiveValue && !primitiveValue->isCSSWideKeyword())
        return createWrapper<DeprecatedCSSOMPrimitiveValue>(globalObject, WTF::move(value));
    return createWrapper<DeprecatedCSSOMValue>(globalObject, WTF::move(value));
}

JSValue toJSNewlyCreated(JSGlobalObject*, JSDOMGlobalObject* globalObject, Ref<DeprecatedCSSOMValue>&& value)
{
    JSValue wrapper = createDeprecatedCSSOMValueWrapper(globalObject, WTF::move(value));
    // The new wrapper has an edge to its owner declaration that no JS store made (visitAdditionalChildrenInGCThread).
    globalObject->vm().writeBarrier(wrapper.asCell());
    return wrapper;
}

JSValue toJS(JSGlobalObject* lexicalGlobalObject, JSDOMGlobalObject* globalObject, DeprecatedCSSOMValue& value)
{
    return wrap(lexicalGlobalObject, globalObject, value);
}

} // namespace WebCore
