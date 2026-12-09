/*
* Copyright (C) 2019-2023 Apple Inc. All rights reserved.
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
#include "JSAbortSignal.h"

#include "JSValueInWrappedObjectInlines.h"
#include "WebCoreOpaqueRootInlines.h"

namespace WebCore {

bool JSAbortSignalOwner::isReachableFromOpaqueRoots(JSC::Handle<JSC::Unknown> handle, void*, JSC::AbstractSlotVisitor& visitor, ASCIILiteral* reason)
{
    // Cannot ref on the GC thread.
    SUPPRESS_UNCOUNTED_LOCAL auto& abortSignal = downcast<JSAbortSignal>(handle.slot()->asCell())->wrapped();
    if (abortSignal.aborted()) {
        // The abort steps fire the abort event after the signal is marked aborted, and a dependent signal's run only
        // after its source signal's listeners ran script. Collecting the wrapper in between would drop its listeners.
        if (abortSignal.hasPendingAbortSteps()) {
            if (reason) [[unlikely]]
                *reason = "Has Pending Abort Steps"_s;
            return true;
        }
        return false;
    }

    if (abortSignal.isFollowingSignal()) {
        if (reason) [[unlikely]]
            *reason = "Is Following Signal"_s;
        return true;
    }

    // https://dom.spec.whatwg.org/#abort-signal-garbage-collection
    // Source signals only hold weak references to their dependent signals, so a dependent signal whose abort
    // is observable through abort event listeners or abort algorithms (e.g. the one addEventListener() adds
    // for its signal option) has to stay alive while it has source signals.
    if (abortSignal.isDependent()) {
        // Only signals returned by AbortSignal.timeout() have a timeout timer, and they are not dependent.
        ASSERT(!abortSignal.hasActiveTimeoutTimer());
        if (abortSignal.hasAbortEventListener() || abortSignal.hasAbortAlgorithms()) {
            // Called on parallel GC marker threads, so this must not mutate the set.
            if (!std::as_const(abortSignal.sourceSignals()).computeIsEmpty()) {
                if (reason) [[unlikely]]
                    *reason = "Has Source Signals And Abort Event Listener Or Abort Algorithm"_s;
                return true;
            }
        }
    } else if (abortSignal.hasActiveTimeoutTimer()) {
        // Likewise for the signal returned by AbortSignal.timeout(): its timer keeps only the C++ signal alive, and
        // the abort event listeners are visited through the wrapper. The flag is cleared if the timer is cancelled.
        if (abortSignal.hasAbortEventListener() || abortSignal.hasAbortAlgorithms()) {
            if (reason) [[unlikely]]
                *reason = "Has Timeout And Abort Event Listener Or Abort Algorithm"_s;
            return true;
        }
    }

    bool isReachable = containsWebCoreOpaqueRoot(visitor, abortSignal);
    if (isReachable && reason) [[unlikely]]
        *reason = abortSignal.hasAbortEventListener() ? "Has Abort Event Listener And Is Referenced By Other Objects"_s : "Is Referenced By Other Objects"_s;
    return isReachable;
}

template<typename Visitor>
void JSAbortSignal::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    wrapped().reason().visitInGCThread(visitor);
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSAbortSignal);

} // namespace WebCore
