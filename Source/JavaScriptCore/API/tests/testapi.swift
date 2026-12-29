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

import Foundation
@_exported public import testapi
#if compiler(>=6.4)
@_spi(Experimental) @_spi(Testing) import JavaScriptCore
import JavaScriptCore_SwiftAPI
#else
import JavaScriptCore
#endif

struct BasicFunctionality: TestSuite {
    private let vm = JSVirtualMachine()

    static var tests: [TestCase<Self>] {
        [
            TestCase("evaluateScriptProducesExpectedResult", evaluateScriptProducesExpectedResult)
        ]
    }

    func evaluateScriptProducesExpectedResult() throws {
        let context = try require(JSContext(virtualMachine: vm))
        context.setObject(1, forKeyedSubscript: "a" as NSString)
        context.setObject(2, forKeyedSubscript: "b" as NSString)

        let result = context.evaluateScript("a + b").toInt32()
        try expect(result ~= 3)
    }
}

#if compiler(>=6.4)

// Only declared in ExtraSymbolsForTAPI.h, which is not part of any module.
@_silgen_name("JSSynchronousGarbageCollectForDebugging")
private func jsSynchronousGarbageCollectForDebugging(_ context: JSContextRef)

private typealias JSWeakRef = OpaquePointer

@_silgen_name("JSWeakCreate")
private func jsWeakCreate(_ group: JSContextGroupRef, _ object: JSObjectRef) -> JSWeakRef

@_silgen_name("JSWeakRelease")
private func jsWeakRelease(_ group: JSContextGroupRef, _ weak: JSWeakRef)

@_silgen_name("JSWeakGetObject")
private func jsWeakGetObject(_ weak: JSWeakRef) -> JSObjectRef?

private struct UncheckedSendable<T>: @unchecked Sendable {
    let value: T
}

private final class ResultBox<T>: @unchecked Sendable {
    var result: Result<T, any Error>?
}

/// Runs a synchronous GC and then reads `weak`, both on a new thread that exits afterwards.
///
/// Doing either on a long-lived thread that JSC scans would leave the object's address on that
/// thread's stack, where a later conservative scan would find it and keep the object alive.
private func collectGarbageAndCheckLiveness(_ context: JSContextRef, _ weak: JSWeakRef) -> Bool {
    let done = DispatchSemaphore(value: 0)
    let box = ResultBox<Bool>()
    let arguments = unsafe UncheckedSendable(value: (context, weak))
    Thread {
        unsafe jsSynchronousGarbageCollectForDebugging(arguments.value.0)
        box.result = .success(unsafe jsWeakGetObject(arguments.value.1) != nil)
        done.signal()
    }
    .start()
    done.wait()
    // swift-format-ignore: NeverUseForceTry, NeverForceUnwrap
    return try! box.result!.get()
}

/// Runs `body` as a task and blocks the calling thread until it finishes.
///
/// The calling thread must not be the VM's thread.
private func blockingAwait<T: Sendable>(_ body: @escaping @Sendable () async throws -> T) throws -> T {
    let done = DispatchSemaphore(value: 0)
    let box = ResultBox<T>()
    Task {
        do {
            box.result = .success(try await body())
        } catch {
            box.result = .failure(error)
        }
        done.signal()
    }
    done.wait()
    // swift-format-ignore: NeverForceUnwrap
    return try box.result!.get()
}

/// Waits up to `timeout` seconds for `condition` to become true.
private func waitUntil(timeout: TimeInterval = 10, _ condition: () -> Bool) -> Bool {
    let deadline = Date(timeIntervalSinceNow: timeout)
    while !condition() {
        if Date() > deadline {
            return false
        }
        Thread.sleep(forTimeInterval: 0.001)
    }
    return true
}

/// A thread that runs its run loop until `stop()`.
private final class RunLoopThread: @unchecked Sendable {
    // swift-format-ignore: NeverUseImplicitlyUnwrappedOptionals
    private(set) var runLoop: RunLoop!
    private let finished = DispatchSemaphore(value: 0)

    init() {
        let started = DispatchSemaphore(value: 0)
        Thread { [self] in
            runLoop = RunLoop.current
            // A run loop with no sources returns at once, so give it one that never fires.
            runLoop.add(Port(), forMode: .default)
            started.signal()
            CFRunLoopRun()
            finished.signal()
        }
        .start()
        started.wait()
    }

    func stop() {
        CFRunLoopStop(runLoop.getCFRunLoop())
        finished.wait()
    }
}

// Each test enters a context from the test's thread, and then uses the API synchronously.
struct SwiftAPI: TestSuite {
    private let vm = JSC.VirtualMachine()

    static var tests: [TestCase<Self>] {
        [
            TestCase("isolatedCodeHoldsTheAPILock", isolatedCodeHoldsTheAPILock),
            TestCase("evaluateProducesResult", evaluateProducesResult),
            TestCase("contextMakesItsOwnVirtualMachine", contextMakesItsOwnVirtualMachine),
            TestCase("evaluateThrowsJavaScriptException", evaluateThrowsJavaScriptException),
            TestCase("thrownNonErrorIsExposedAsThrownValue", thrownNonErrorIsExposedAsThrownValue),
            TestCase("makeErrorCreatesAnError", makeErrorCreatesAnError),
            TestCase("contextsShareValuesThroughValueBox", contextsShareValuesThroughValueBox),
            TestCase("hostFunctionReceivesItsOwnContext", hostFunctionReceivesItsOwnContext),
            TestCase("hostFunctionIsIsolatedWhenCalledFromAnotherLockHolder", hostFunctionIsIsolatedWhenCalledFromAnotherLockHolder),
            TestCase("hostFunctionThrowsIntoJavaScript", hostFunctionThrowsIntoJavaScript),
            TestCase("hostFunctionReceivesItsArguments", hostFunctionReceivesItsArguments),
            TestCase("argumentListKeepsAppendedValues", argumentListKeepsAppendedValues),
            TestCase("valueBoxKeepsObjectAlive", valueBoxKeepsObjectAlive),
            TestCase("valueBoxMadeFromValueKeepsObjectAlive", valueBoxMadeFromValueKeepsObjectAlive),
            TestCase("releasedValueBoxIsCollected", releasedValueBoxIsCollected),
            TestCase("freedVirtualMachineIsDeinitialized", freedVirtualMachineIsDeinitialized),
            TestCase("hostFunctionDoesNotKeepItsVirtualMachineAlive", hostFunctionDoesNotKeepItsVirtualMachineAlive),
            TestCase("jobsRunOnTheProvidedRunLoop", jobsRunOnTheProvidedRunLoop),
        ]
    }

    func isolatedCodeHoldsTheAPILock() throws {
        let context = JSC.Context(vm: vm)
        let held = try blockingAwait { await Self.isHoldingLock(context) }
        try expect(held ~= true)
    }

    private static func isHoldingLock(_ context: isolated JSC.Context) -> Bool {
        unsafe JSCurrentThreadIsHoldingLock(context.unsafeRef)
    }

    func evaluateProducesResult() throws {
        let context = JSC.Context(vm: vm)
        let result = try blockingAwait { try await Self.evaluate(context) }
        try expect(result ~= 42)
    }

    private static func evaluate(_ context: isolated JSC.Context) throws -> Double {
        try context[evaluate: "6 * 7"].get().toNumber(in: context)
    }

    func contextMakesItsOwnVirtualMachine() throws {
        let result = try blockingAwait { try await Self.evaluate(JSC.Context()) }
        try expect(result ~= 42)
    }

    func evaluateThrowsJavaScriptException() throws {
        let context = JSC.Context(vm: vm)
        let message = try blockingAwait { await Self.messageOfThrowingScript(context) }
        try expect(message ~= "Error: nope")
    }

    private static func messageOfThrowingScript(_ context: isolated JSC.Context) -> String {
        do throws(JSC.Exception) {
            _ = try context[evaluate: "throw new Error('nope')"].get()
            return "no exception"
        } catch {
            return error.description
        }
    }

    func thrownNonErrorIsExposedAsThrownValue() throws {
        let context = JSC.Context(vm: vm)
        let thrown = try blockingAwait { await Self.thrownValueOfScript(context) }
        try expect(thrown ~= 42)
    }

    private static func thrownValueOfScript(_ context: isolated JSC.Context) -> Double? {
        do throws(JSC.Exception) {
            _ = try context[evaluate: "throw 42"].get()
            return nil
        } catch {
            return error.thrownValue?[in: context].toNumber(in: context)
        }
    }

    func makeErrorCreatesAnError() throws {
        let context = JSC.Context(vm: vm)
        let description = try blockingAwait { try await Self.describeMadeError(context) }
        try expect(description ~= "true: boom")
    }

    private static func describeMadeError(_ context: isolated JSC.Context) throws -> String {
        context["made"] = context[makeError: "boom"]
        return try context[evaluate: "`${made instanceof Error}: ${made.message}`"].get().toString(in: context)
    }

    func contextsShareValuesThroughValueBox() throws {
        let worker = JSC.Context(vm: vm)
        let page = JSC.Context(vm: vm)
        let shared = try blockingAwait { try await Self.makeSharedObject(in: worker) }
        let result = try blockingAwait { try await Self.readSharedObject(shared, in: page) }
        try expect(result ~= 42)
    }

    private static func makeSharedObject(in context: isolated JSC.Context) throws -> JSC.ValueBox {
        JSC.ValueBox(try context[evaluate: "({ n: 41 })"].get(), in: context)
    }

    private static func readSharedObject(_ shared: JSC.ValueBox, in context: isolated JSC.Context) throws -> Double {
        context["shared"] = shared[in: context]
        return try context[evaluate: "shared.n + 1"].get().toNumber(in: context)
    }

    func hostFunctionReceivesItsOwnContext() throws {
        let owner = JSC.Context(vm: vm)
        let caller = JSC.Context(vm: vm)
        let readTag = try blockingAwait { try await Self.makeReadTag(in: owner) }
        let tag = try blockingAwait { try await Self.callReadTag(readTag, in: caller) }
        try expect(tag ~= "owner")
    }

    private static func makeReadTag(in context: isolated JSC.Context) throws -> JSC.ValueBox {
        _ = try context[evaluate: "globalThis.tag = 'owner'"].get()
        return JSC.ValueBox(
            context[function: { owner, _, result throws(JSC.Exception) in
                result.set(owner["tag"])
            }],
            in: context
        )
    }

    private static func callReadTag(_ readTag: JSC.ValueBox, in context: isolated JSC.Context) throws -> String {
        _ = try context[evaluate: "globalThis.tag = 'caller'"].get()
        context["readTag"] = readTag[in: context]
        return try context[evaluate: "readTag()"].get().toString(in: context)
    }

    private nonisolated(unsafe) static var hostFunctionRanOnMainThread = false

    func hostFunctionIsIsolatedWhenCalledFromAnotherLockHolder() throws {
        let context = JSC.Context(vm: vm)
        try blockingAwait { await Self.installIncrement(context) }

        // This thread is not the VM's thread; evaluateScript takes the API lock here.
        // swift-format-ignore: NeverForceUnwrap
        let objcContext = unsafe JSContext(jsGlobalContextRef: context.unsafeRef)!
        let result = objcContext.evaluateScript("increment(41)")
        try expect((objcContext.exception == nil) ~= true)
        try expect(result?.toInt32() ~= 42)
        try unsafe expect(Self.hostFunctionRanOnMainThread ~= true)
    }

    private static func installIncrement(_ context: isolated JSC.Context) {
        context["increment"] =
            context[function: { context, call, result in
                unsafe Self.hostFunctionRanOnMainThread = Thread.isMainThread
                result.set(context[makeNumber: call[0].toNumber(in: context) + 1])
            }]
    }

    func hostFunctionThrowsIntoJavaScript() throws {
        let context = JSC.Context(vm: vm)
        let caught = try blockingAwait { try await Self.catchHostFunctionException(context) }
        try expect(caught ~= "Error: bad argument")
    }

    private static func catchHostFunctionException(_ context: isolated JSC.Context) throws -> String {
        context["fail"] =
            context[function: { _, _, _ throws(JSC.Exception) in
                throw JSC.Exception("bad argument")
            }]
        return try context[evaluate: "try { fail(); 'no exception' } catch (e) { String(e) }"].get().toString(in: context)
    }

    func hostFunctionReceivesItsArguments() throws {
        let context = JSC.Context(vm: vm)
        let result = try blockingAwait { try await Self.callCountArguments(context) }
        try expect(result ~= "3 undefined")
    }

    private static func callCountArguments(_ context: isolated JSC.Context) throws -> String {
        context["countArguments"] =
            context[function: { context, call, result in
                result.set(context[makeNumber: Double(call.arguments.count)])
            }]
        context["fourth"] =
            context[function: { _, call, result in
                result.set(call[3])
            }]
        return try context[evaluate: "countArguments(1, 2, 3) + ' ' + fourth(1, 2, 3)"].get().toString(in: context)
    }

    func argumentListKeepsAppendedValues() throws {
        let context = JSC.Context(vm: vm)
        let result = try blockingAwait { try await Self.reverseArguments(context) }
        try expect(result ~= "6,5,4,3,2,1")
    }

    // Appending more values than the list's initial capacity makes it grow.
    private static func reverseArguments(_ context: isolated JSC.Context) throws -> String {
        context["reversedAt"] =
            context[function: { context, call, result in
                var reversed = JSC.ArgumentList()
                for index in (1..<call.arguments.count).reversed() {
                    reversed.append(call.arguments[index])
                }
                result.set(reversed[Int(call[0].toNumber(in: context))])
            }]
        return try context[evaluate: "[0, 1, 2, 3, 4, 5].map(i => reversedAt(i, 1, 2, 3, 4, 5, 6)).join()"].get().toString(in: context)
    }

    func valueBoxKeepsObjectAlive() throws {
        let context = JSC.Context(vm: vm)
        let (box, weak) = try unsafe blockingAwait { try unsafe await Self.boxNewObject(context, throughValue: false) }
        defer { unsafe jsWeakRelease(JSContextGetGroup(vm.unsafeContext), weak.value) }
        try withExtendedLifetime(box) {
            try unsafe expect(collectGarbageAndCheckLiveness(vm.unsafeContext, weak.value) ~= true)
        }
    }

    func valueBoxMadeFromValueKeepsObjectAlive() throws {
        let context = JSC.Context(vm: vm)
        let (box, weak) = try unsafe blockingAwait { try unsafe await Self.boxNewObject(context, throughValue: true) }
        defer { unsafe jsWeakRelease(JSContextGetGroup(vm.unsafeContext), weak.value) }
        try withExtendedLifetime(box) {
            try unsafe expect(collectGarbageAndCheckLiveness(vm.unsafeContext, weak.value) ~= true)
        }
    }

    func releasedValueBoxIsCollected() throws {
        let context = JSC.Context(vm: vm)
        let weak = try unsafe blockingAwait { try unsafe await Self.boxNewObject(context, throughValue: false) }.weak
        defer { unsafe jsWeakRelease(JSContextGetGroup(vm.unsafeContext), weak.value) }
        try unsafe expect(collectGarbageAndCheckLiveness(vm.unsafeContext, weak.value) ~= false)
    }

    /// Boxes a new object that nothing else references, and returns a weak reference to it.
    private static func boxNewObject(
        _ context: isolated JSC.Context,
        throughValue: Bool
    ) throws -> (box: JSC.ValueBox, weak: UncheckedSendable<JSWeakRef>) {
        let object = try context[evaluate: "({ })"].get()
        let weak = unsafe UncheckedSendable(value: jsWeakCreate(JSContextGetGroup(context.vm.unsafeContext), object.unsafeRef))
        let box = throughValue ? JSC.ValueBox(JSC.Value(object, in: context)) : JSC.ValueBox(object, in: context)
        return unsafe (box, weak)
    }

    func freedVirtualMachineIsDeinitialized() throws {
        weak var weakVM: JSC.VirtualMachine?
        do {
            let vm = JSC.VirtualMachine()
            weakVM = vm
            let context = JSC.Context(vm: vm)
            _ = try blockingAwait { try await Self.evaluate(context) }
        }
        try expect(waitUntil { weakVM == nil } ~= true)
    }

    func hostFunctionDoesNotKeepItsVirtualMachineAlive() throws {
        weak var weakVM: JSC.VirtualMachine?
        do {
            let vm = JSC.VirtualMachine()
            weakVM = vm
            let context = JSC.Context(vm: vm)
            try blockingAwait { await Self.installIncrement(context) }
        }
        try expect(waitUntil(timeout: 1) { weakVM == nil } ~= true)
    }

    func jobsRunOnTheProvidedRunLoop() throws {
        let thread = RunLoopThread()
        defer { thread.stop() }
        weak var weakVM: JSC.VirtualMachine?
        do {
            let vm = JSC.VirtualMachine(runLoop: thread.runLoop)
            weakVM = vm
            let context = JSC.Context(vm: vm)
            let runLoop = UncheckedSendable(value: thread.runLoop.getCFRunLoop())
            let ranOnRunLoop = try blockingAwait { await Self.isRunning(on: runLoop, context) }
            try expect(ranOnRunLoop ~= true)
        }
        // A freed VM shuts down on the run loop, so it must be freed before the run loop stops.
        try expect(waitUntil { weakVM == nil } ~= true)
    }

    private static func isRunning(on runLoop: UncheckedSendable<CFRunLoop>, _ context: isolated JSC.Context) -> Bool {
        CFRunLoopGetCurrent() === runLoop.value
    }
}

#endif // compiler(>=6.4)
