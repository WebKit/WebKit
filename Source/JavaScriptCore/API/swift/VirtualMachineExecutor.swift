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

internal import Foundation
internal import JavaScriptCore_SwiftAPI

@safe
final class VirtualMachineExecutor: SerialExecutor, @unchecked Sendable {
    private enum Work: ~Copyable {
        case job(ExecutorJob)
        case block(() -> Void)
    }

    // swift-format-ignore: NeverUseImplicitlyUnwrappedOptionals
    private(set) var group: JSContextGroupRef!
    /// A context that lives until `shutDown()`, used to take and check the API lock.
    // swift-format-ignore: NeverUseImplicitlyUnwrappedOptionals
    private(set) var lockContext: JSGlobalContextRef!
    // swift-format-ignore: NeverUseImplicitlyUnwrappedOptionals
    private var runLoop: CFRunLoop!
    // swift-format-ignore: NeverUseImplicitlyUnwrappedOptionals
    private var source: CFRunLoopSource!
    /// Whether `runLoop` belongs to a thread this executor started, which exits on `shutDown()`.
    private let ownsRunLoop: Bool
    private let lock = NSLock()
    private var pending = UniqueDeque<Work>()

    /// Runs jobs on `runLoop`, or on the run loop of a new thread if `runLoop` is nil.
    ///
    /// The JSC VM is created on that run loop's thread so that JSC schedules its own timers on the
    /// same run loop.
    init(runLoop: RunLoop?) {
        ownsRunLoop = runLoop == nil
        var context = unsafe CFRunLoopSourceContext(
            version: 0,
            info: unsafe Unmanaged.passUnretained(self).toOpaque(),
            retain: nil,
            release: nil,
            copyDescription: nil,
            equal: nil,
            hash: nil,
            schedule: nil,
            cancel: nil,
            perform: { info in
                // swift-format-ignore: NeverForceUnwrap
                unsafe Unmanaged<VirtualMachineExecutor>.fromOpaque(info!).takeUnretainedValue().drain()
            }
        )
        source = unsafe CFRunLoopSourceCreate(nil, 0, &context)

        if let runLoop {
            self.runLoop = runLoop.getCFRunLoop()
            CFRunLoopAddSource(self.runLoop, source, .commonModes)
        } else {
            let started = DispatchSemaphore(value: 0)
            // The thread retains the executor until shutDown() stops its run loop.
            let thread = Thread { [self] in
                self.runLoop = CFRunLoopGetCurrent()
                CFRunLoopAddSource(self.runLoop, source, .commonModes)
                started.signal()
                CFRunLoopRun()
            }
            thread.name = "JSC.VirtualMachine"
            thread.start()
            started.wait()
        }

        let createVM = { [self] in
            unsafe group = unsafe JSContextGroupCreate()
            unsafe lockContext = unsafe JSGlobalContextCreateInGroup(group, nil)
        }
        if CFRunLoopGetCurrent() === self.runLoop {
            createVM()
        } else {
            performAndWait(createVM)
        }
    }

    func enqueue(_ job: consuming ExecutorJob) {
        enqueue(.job(job))
    }

    func isIsolatingCurrentContext() -> Bool? {
        unsafe JSCurrentThreadIsHoldingLock(lockContext)
    }

    func checkIsolated() {
        unsafe precondition(JSCurrentThreadIsHoldingLock(lockContext), "Expected to hold the JSC.VirtualMachine's API lock")
    }

    /// Runs `body` on the run loop's thread and waits for it.
    ///
    /// Must not be called from that thread.
    func performAndWait<T>(_ body: () -> T) -> T {
        var result: T?
        withoutActuallyEscaping(body) { body in
            let done = DispatchSemaphore(value: 0)
            enqueue(
                .block {
                    result = body()
                    done.signal()
                }
            )
            done.wait()
        }
        // swift-format-ignore: NeverForceUnwrap
        return result!
    }

    /// Releases the JSC VM and detaches from the run loop, stopping it if this executor started it.
    ///
    /// Must be called isolated to the executor, after the last job has been enqueued.
    func shutDown() {
        lock.lock()
        let hasPendingWork = !pending.isEmpty
        lock.unlock()
        precondition(!hasPendingWork, "A JSC.VirtualMachine was released while work was still queued on it")

        CFRunLoopSourceInvalidate(source)
        unsafe JSGlobalContextRelease(lockContext)
        unsafe JSContextGroupRelease(group)
        if ownsRunLoop {
            CFRunLoopStop(runLoop)
        }
    }

    /// Calls `shutDown()` on the run loop once the work queued before it has run.
    ///
    /// The queued work retains the executor until then.
    func shutDownAfterQueuedWork() {
        enqueue(.block { [self] in shutDown() })
    }

    private func enqueue(_ work: consuming Work) {
        lock.lock()
        pending.append(work)
        lock.unlock()
        CFRunLoopSourceSignal(source)
        CFRunLoopWakeUp(runLoop)
    }

    private func dequeue() -> Work? {
        lock.lock()
        defer { lock.unlock() }
        return pending.popFirst()
    }

    /// Runs every queued job under one acquisition of the API lock.
    ///
    /// Releasing the outermost lock drains the microtask queue.
    private func drain() {
        autoreleasepool {
            // Retained so that a job can call shutDown(), which releases the executor's reference.
            let lockedContext = unsafe lockContext.map { unsafe JSGlobalContextRetain($0) }
            if let lockedContext = unsafe lockedContext {
                unsafe JSLock(lockedContext)
            }
            while let work = dequeue() {
                switch consume work {
                case .job(let job):
                    unsafe job.runSynchronously(on: asUnownedSerialExecutor())
                case .block(let body):
                    body()
                }
            }
            if let lockedContext = unsafe lockedContext {
                unsafe JSUnlock(lockedContext)
                unsafe JSGlobalContextRelease(lockedContext)
            }
        }
    }
}

#endif // compiler(>=6.4)
