// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

#if compiler(>=6.4)

@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC {
    /// One JSC VM: a heap, a microtask queue, and an API lock, shared by all of its contexts.
    ///
    /// The VM is the executor its contexts run on. It runs every job from a run loop while holding the
    /// VM's API lock, so being isolated to one of its contexts is equivalent to holding that lock.
    @safe
    public final class VirtualMachine: Sendable {
        let executor: VirtualMachineExecutor

        /// Creates a VM whose jobs run on `runLoop`, in its common modes, or on a dedicated thread if
        /// `runLoop` is nil.
        ///
        /// JSC's own timers for the VM, such as garbage collection, run on the same run loop.
        public init(runLoop: RunLoop? = nil) {
            executor = VirtualMachineExecutor(runLoop: runLoop)
        }

        deinit {
            executor.shutDownAfterQueuedWork()
        }
    }
}

@_spi(Testing)
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC.VirtualMachine {
    /// A context of this VM that is never released.
    public var unsafeContext: JSGlobalContextRef { unsafe executor.lockContext }
}

#endif // compiler(>=6.4)
