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

#include <wtf/Assertions.h>

// FIXME: Embedded Swift's libswift_Concurrency.a (x86_64-unknown-linux-gnu) calls four Swift entry points that its
// own _Concurrency.o leaves out and that no client gets emitted: _task_serialExecutor_getExecutorRef,
// _task_serialExecutor_checkIsolated, _task_serialExecutor_isIsolatingCurrentContext and
// _task_taskExecutor_getTaskExecutorRef. The runtime calls them, with (executor, its type, its conformance's witness
// table), only for a custom SerialExecutor or a task executor preference. WebKit has only default actors and no
// executor preference, so these definitions only satisfy the link, and stop the process if that ever changes.
// Remove them once the Embedded Concurrency library defines them.

using WebKit::SwiftEmbeddedSerialExecutorRef;

namespace {

[[noreturn]] void swiftEmbeddedCustomExecutorUnsupported(const char* name)
{
    WTFLogAlways("%s: custom Swift executors are not supported in the Embedded Swift build", name);
    CRASH();
}

} // namespace

#define SWIFT_EMBEDDED_EXECUTOR_STUB extern "C" __attribute__((visibility("hidden"), swiftcall))

SWIFT_EMBEDDED_EXECUTOR_STUB SwiftEmbeddedSerialExecutorRef _task_serialExecutor_getExecutorRef(void*, const void*, const void*);
SWIFT_EMBEDDED_EXECUTOR_STUB void _task_serialExecutor_checkIsolated(void*, const void*, const void*);
SWIFT_EMBEDDED_EXECUTOR_STUB signed char _task_serialExecutor_isIsolatingCurrentContext(void*, const void*, const void*);
SWIFT_EMBEDDED_EXECUTOR_STUB SwiftEmbeddedSerialExecutorRef _task_taskExecutor_getTaskExecutorRef(void*, const void*, const void*);

SwiftEmbeddedSerialExecutorRef _task_serialExecutor_getExecutorRef(void*, const void*, const void*)
{
    swiftEmbeddedCustomExecutorUnsupported(__func__);
}

void _task_serialExecutor_checkIsolated(void*, const void*, const void*)
{
    swiftEmbeddedCustomExecutorUnsupported(__func__);
}

signed char _task_serialExecutor_isIsolatingCurrentContext(void*, const void*, const void*)
{
    swiftEmbeddedCustomExecutorUnsupported(__func__);
}

SwiftEmbeddedSerialExecutorRef _task_taskExecutor_getTaskExecutorRef(void*, const void*, const void*)
{
    swiftEmbeddedCustomExecutorUnsupported(__func__);
}

#undef SWIFT_EMBEDDED_EXECUTOR_STUB

#endif // USE(SWIFT_EMBEDDED)
