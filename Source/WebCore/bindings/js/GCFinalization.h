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

#include <WebCore/GCObject.h>
#include <wtf/Function.h>

namespace JSC {
class JSCell;
}

namespace WebCore {

WEBCORE_EXPORT void runAfterDeathOfGCCell(JSC::JSCell*, Function<void()>&&);

// The finalization registry (phase3-spec §2.5, N7). Runs `callback` from the run loop of the object's
// VM, after the first GC that finds `object` dead. A GC destructor may only free owned memory (§7.1):
// work that must happen when an object dies, and that touches other objects or registries, goes here.
//
// The callback must not capture `object`, anything it owns, or any GC object strongly: capture
// WeakPtrs, identifiers, or refcounted non-GC objects.
//
// It runs from the deferred-work queue (GCAllocation.h), never inside a GC, a sweep or an allocation.
// Callbacks of objects that are still alive when their VM is destroyed are destroyed without running.
template<typename T> requires IsGCAllocated<T>
void runAfterDeath(const T& object, Function<void()>&& callback)
{
    runAfterDeathOfGCCell(gcCell(object), WTF::move(callback));
}

} // namespace WebCore
