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
#include "SwiftEmbeddedMainRunLoop.h"

#if USE(SWIFT_EMBEDDED)

#include <mutex>
#include <wtf/Assertions.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>

// The Embedded Swift Concurrency runtime's entry points (swift/Runtime/Concurrency.h, ConcurrencyHooks.def), which
// the toolchain installs no header for.
namespace WebKit {

struct SwiftEmbeddedJob;

using SwiftEmbeddedEnqueueOriginal = __attribute__((swiftcall)) void (*)(SwiftEmbeddedJob*);
using SwiftEmbeddedEnqueueHook = __attribute__((swiftcall)) void (*)(SwiftEmbeddedJob*, SwiftEmbeddedEnqueueOriginal);

} // namespace WebKit

extern "C" {
__attribute__((swiftcall)) void swift_job_run(WebKit::SwiftEmbeddedJob*, WebKit::SwiftEmbeddedSerialExecutorRef);
__attribute__((swiftcall)) WebKit::SwiftEmbeddedSerialExecutorRef swift_task_getMainExecutor();
__attribute__((swiftcall)) bool swift_task_isCurrentExecutor(WebKit::SwiftEmbeddedSerialExecutorRef);
extern WebKit::SwiftEmbeddedEnqueueHook swift_task_enqueueGlobal_hook;
extern WebKit::SwiftEmbeddedEnqueueHook swift_task_enqueueMainExecutor_hook;
}

namespace WebKit {

__attribute__((swiftcall)) static void enqueueSwiftEmbeddedJobOnMainRunLoop(SwiftEmbeddedJob* job, SwiftEmbeddedEnqueueOriginal)
{
    // The generic executor ({ null, null }): a default actor's job switches to its actor itself.
    RunLoop::mainSingleton().dispatch([job] {
        swift_job_run(job, { nullptr, nullptr });
    });
}

void installSwiftEmbeddedMainRunLoopHooks()
{
    // InitializeWebKit2() calls this for every API object.
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        // The Swift runtime takes the thread that loads WebKit as its main thread, and main-actor code relies on that
        // being WebKit's main thread.
        RELEASE_ASSERT(isMainThread() && swift_task_isCurrentExecutor(swift_task_getMainExecutor()));

        // FIXME: Embedded Swift has no MainActor and no libdispatch main queue (the standard build drains it from
        // RunLoopGLib), so every job the runtime would give the global cooperative executor or the main executor runs
        // on the main run loop. Nothing in WebKit's Swift runs off the main thread. Jobs enqueued with a delay or a
        // deadline (Task.sleep) are not routed, since no WebKit Swift on this platform sleeps. Revisit if Embedded
        // Swift gains a main executor, or WebKit's Swift a nonisolated task.
        swift_task_enqueueGlobal_hook = enqueueSwiftEmbeddedJobOnMainRunLoop;
        swift_task_enqueueMainExecutor_hook = enqueueSwiftEmbeddedJobOnMainRunLoop;
    });
}

SwiftEmbeddedSerialExecutorRef swiftEmbeddedMainExecutor()
{
    // Main-actor isolation holds only once the runtime's jobs run on the main run loop.
    ASSERT(swift_task_enqueueMainExecutor_hook == enqueueSwiftEmbeddedJobOnMainRunLoop);
    return swift_task_getMainExecutor();
}

} // namespace WebKit

#endif // USE(SWIFT_EMBEDDED)
