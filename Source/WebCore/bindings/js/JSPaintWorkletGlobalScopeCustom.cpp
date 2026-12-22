/*
 * Copyright (C) 2018-2021 Apple Inc. All rights reserved.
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
#include "JSPaintWorkletGlobalScope.h"

#include <JavaScriptCore/SlotVisitorInlines.h>
#include <JavaScriptCore/StructureInlines.h>

namespace WebCore {
using namespace JSC;

template<typename Visitor>
void JSPaintWorkletGlobalScope::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    Locker locker { wrapped().paintDefinitionLock() };
    // Why required: this runs on a GC thread, so it can't take a ref, because the object's refcounting isn't thread-safe.
    // Why safe: paintDefinitionLock() is held and guards changes to paintDefinitionMap(), and a PaintDefinition's fields are
    // const, so neither the unique_ptr nor the Ref can be reassigned or destroyed.
    for (auto& registered : wrapped().paintDefinitionMap().values()) {
        SUPPRESS_UNCOUNTED_ARG registered->paintCallback->visitJSFunctionInGCThread(visitor);
        visitor.appendUnbarriered(registered->paintConstructor);
    }
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSPaintWorkletGlobalScope);

} // namespace WebCore
