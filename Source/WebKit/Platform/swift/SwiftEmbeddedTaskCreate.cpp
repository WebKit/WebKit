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

// Linked with --wrap=swift_task_create (Source/WebKit/CMakeLists.txt).

#include "config.h"

#if USE(SWIFT_EMBEDDED)

#include <cstddef>
#include <wtf/Assertions.h>
#include <wtf/MainThread.h>

// FIXME: In Embedded Swift, every Task.immediate (and every task API taking `executorPreference:`) compiles to a
// swift_task_create call whose option list holds an InitialTaskExecutorOwned record (kind 6) even when the preference
// is nil, its executor then being { null, null }, and the Embedded runtime's swift_task_create_common treats that kind
// as unreachable (it traps). This wrapper drops such empty records before the runtime sees them; a record with a real
// executor is left for the runtime (owned task executors are not supported in Embedded). Remove it, and the linker's
// --wrap, once the compiler stops emitting the empty record or the Embedded runtime accepts it.

namespace {

struct SwiftTaskOptionRecord {
    size_t flags; // TaskOptionRecordFlags: the kind is the low byte.
    SwiftTaskOptionRecord* parent;
};

struct SwiftInitialTaskExecutorOwnedRecord : SwiftTaskOptionRecord {
    void* executorIdentity;
    const void* executorWitnessTable;
};

constexpr unsigned char swiftInitialTaskExecutorOwnedRecordKind = 6;

struct SwiftAsyncTaskAndContext {
    void* task;
    void* context;
};

} // namespace

extern "C" __attribute__((swiftcall)) SwiftAsyncTaskAndContext __real_swift_task_create(size_t flags,
    SwiftTaskOptionRecord* options, const void* futureResultType, void* closureEntry, void* closureContext);

extern "C" __attribute__((swiftcall, visibility("hidden"))) SwiftAsyncTaskAndContext __wrap_swift_task_create(size_t flags,
    SwiftTaskOptionRecord* options, const void* futureResultType, void* closureEntry, void* closureContext);

SwiftAsyncTaskAndContext __wrap_swift_task_create(size_t flags, SwiftTaskOptionRecord* options,
    const void* futureResultType, void* closureEntry, void* closureContext)
{
    // Main-actor code runs on the runtime's generic executor (Concurrency+Extras.swift), so a task that starts in place
    // (Task.immediate) runs it on the thread that creates the task. Creating tasks only on the main thread keeps
    // main-actor tasks on WebKit's main thread.
    RELEASE_ASSERT(isMainThread());

    // The records live in the caller's frame for the duration of this call; unlinking one only edits the list.
    for (SwiftTaskOptionRecord** link = &options; *link;) {
        auto* record = *link;
        if (static_cast<unsigned char>(record->flags) == swiftInitialTaskExecutorOwnedRecordKind
            && !static_cast<SwiftInitialTaskExecutorOwnedRecord*>(record)->executorIdentity)
            *link = record->parent;
        else
            link = &record->parent;
    }
    return __real_swift_task_create(flags, options, futureResultType, closureEntry, closureContext);
}

#endif // USE(SWIFT_EMBEDDED)
