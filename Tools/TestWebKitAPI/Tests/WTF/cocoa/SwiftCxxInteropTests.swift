// Copyright (C) 2025-2026 Apple Inc. All rights reserved.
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

import Foundation
private import Synchronization
import Testing
import wtf
public import TestWTFLibrary
public import TestWTFLibrary.SwiftCxxInteropTestbed

private typealias Cxx = SwiftCxxInteropTestbed

// MARK: - Conformances

// The simplest `Expected` shape, and the one ``CxxExpected``'s documentation uses as its example.
extension Cxx.IntExpected: TestWTFLibrary.CxxExpected {}

// Copyable but not trivially copyable: reading this value out has to run its copy constructor.
extension Cxx.CopyCountingProbeExpected: TestWTFLibrary.CxxExpected {}

// Trivially copyable in C++, but Swift imports the `probe` field as a managed reference, so reading the
// value has to leave the C++ side's ownership alone.
extension Cxx.SharedProbeHolderExpected: TestWTFLibrary.CxxExpected {}

// `MoveOnlyProbe` is move-only in C++, so the `Expected` holding one is noncopyable too and its value can
// only be moved out, which is what `CxxConsumingExpected` is for.
extension Cxx.MoveOnlyProbeExpected: TestWTFLibrary.CxxConsumingExpected {
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation, AlwaysUseLowerCamelCase, NoLeadingUnderscores
    public static func __take(_ expected: consuming Self) -> Value {
        Cxx.takeMoveOnlyProbeValue(consuming: expected)
    }
}

// Noncopyable, and notices if the value is relocated byte-wise on its way out.
extension Cxx.SelfReferentialProbeExpected: @unsafe TestWTFLibrary.CxxConsumingExpected {
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation, AlwaysUseLowerCamelCase, NoLeadingUnderscores
    public static func __take(_ expected: consuming Self) -> Value {
        unsafe Cxx.takeSelfReferentialProbeValue(consuming: expected)
    }
}

// An error that counts its own lifetime, so that the failure path -- which holds no value, and so moves
// none of the counters above -- can be checked at all.
extension Cxx.CountedErrorExpected: TestWTFLibrary.CxxConsumingExpected {
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation, AlwaysUseLowerCamelCase, NoLeadingUnderscores
    public static func __take(_ expected: consuming Self) -> Value {
        Cxx.takeCountedErrorValue(consuming: expected)
    }
}

// Made by Swift as well as read, so that a test can read back what `init(catching:)` made.
extension Cxx.IntExpected: TestWTFLibrary.CxxInitializableExpected {
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    public init(value: Value) {
        self = WTF.makeExpected(value)
    }

    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    public init(unexpected error: Failure) {
        self = WTF.makeUnexpected(error)
    }
}

// Copyable but not trivially copyable, so a test can count the probes `init(catching:)` leaves behind.
extension Cxx.CopyCountingProbeExpected: TestWTFLibrary.CxxInitializableExpected {
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    public init(value: Value) {
        self = WTF.makeExpected(value)
    }

    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    public init(unexpected error: Failure) {
        self = WTF.makeUnexpected(error)
    }
}

// MARK: - Helpers

/// Observed via a weak reference to prove the closure context was released.
private final class Probe {}

private final class Recorder {
    var values: [CInt] = []
}

private func isBitwiseCopyable<T: BitwiseCopyable>(_: T.Type) -> Bool { true }

private func isBitwiseCopyable<T>(_: T.Type) -> Bool { false }

#if HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA
// Span has no ==.
private func elements<Element>(of span: Span<Element>) -> [Element] {
    span.indices.map { span[$0] }
}
#endif

private actor FunctionCallingActor {
    private var calls = 0

    func callFunctionTwice() -> Int {
        // The closure is isolated to this actor, which is where C++ calls it.
        Cxx.callVoidFunction(2, consuming: .init { self.calls += 1 })
        return calls
    }
}

// MARK: - Tests

@Suite(.serialized)
@MainActor
struct SwiftCxxInteropTests {
    @Test
    func wtfFunctionCanBeInvokedFromSwift() async throws {
        let function = Cxx.IntBoolFunction { (argument: Bool) -> CInt in
            argument ? 1 : 0
        }

        let result = Cxx.callIntBoolFunction(true, consuming: function)

        #expect(result == 1)
    }

    // MARK: Functions

    @Test
    func functionSignaturesHaveNoSlotForWhatSwiftCannotUse() async throws {
        // `CxxFunction` only has an initializer for a signature whose slots are all real ones.
        #expect(Cxx.VoidFunction.SwiftSignature.Slot0.self == WTF.SwiftNoArgument.self)
        #expect(Cxx.IntBoolFunction.SwiftSignature.Slot1.self == WTF.SwiftNoArgument.self)

        #expect(Cxx.PointerFunction.SwiftSignature.Slot0.self == WTF.SwiftUnsupported.self)
        #expect(Cxx.PointerReferenceFunction.SwiftSignature.Slot0.self == WTF.SwiftUnsupported.self)
        #expect(Cxx.BlockFunction.SwiftSignature.Slot0.self == WTF.SwiftUnsupported.self)
        #expect(Cxx.ThreeArgumentFunction.SwiftSignature.Slot0.self == WTF.SwiftUnsupported.self)

        #expect(Cxx.PointerResultFunction.SwiftSignature.ResultSlot.self == WTF.SwiftUnsupported.self)
        #expect(Cxx.ConstResultFunction.SwiftSignature.ResultSlot.self == WTF.SwiftUnsupported.self)
        #expect(Cxx.ReferenceResultFunction.SwiftSignature.ResultSlot.self == WTF.SwiftUnsupported.self)
    }

    @Test
    func functionsWhoseTypesSwiftSeesDifferentlyFailTheImportCheck() async throws {
        // `CxxFunction`'s initializers require each slot's `ImportCheck` to be `BitwiseCopyable`.
        #expect(isBitwiseCopyable(Cxx.TrivialResultFunction.SwiftSignature.ResultSlot.ImportCheck.self))

        // Swift would release the reference it sees in the result, which C++ keeps only the bytes of.
        #expect(!isBitwiseCopyable(Cxx.SharedProbeHolderResultFunction.SwiftSignature.ResultSlot.ImportCheck.self))

        // Swift imports the parameter's type as a reference type, which it can't copy the way C++ would.
        #expect(!isBitwiseCopyable(Cxx.SharedProbeConstReferenceFunction.SwiftSignature.Slot0.ImportCheck.self))
    }

    @Test
    func functionCreatedOnAnotherActorRunsThere() async throws {
        let calls = await FunctionCallingActor().callFunctionTwice()

        #expect(calls == 2)
    }

    @Test
    nonisolated func sendableFunctionCanBeCalledOnAnotherThread() throws {
        let calls = Mutex(0)

        // Code that isn't isolated to an actor can only use `sendable(_:)`, whose function may run anywhere.
        Cxx.callVoidFunctionOnAnotherThread(consuming: .sendable { calls.withLock { $0 += 1 } })

        let count = calls.withLock { $0 }
        #expect(count == 1)
    }

    @Test
    nonisolated func sendableFunctionCopiesItsArgumentAndReturnsAValue() throws {
        let result = Cxx.callIntBoolFunction(true, consuming: .sendable { (argument: Bool) -> CInt in argument ? 1 : 0 })

        #expect(result == 1)
    }

    @Test
    nonisolated func sendableFunctionTakesAMoveOnlyArgument() throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveMoveOnlyProbeCount()

        let result = Cxx.callMoveOnlyProbeIntFunction(
            7,
            consuming: .sendable { (probe: consuming Cxx.MoveOnlyProbe) in
                probe.value() * 2
            }
        )

        #expect(result == 14)
        #expect(Cxx.liveMoveOnlyProbeCount() == baseline, "the argument should be destroyed exactly once")
    }

    @Test
    nonisolated func sendableFunctionTakesTwoArguments() throws {
        let result = Cxx.callIntAndCopyCountingProbeFunction(
            3,
            4,
            consuming: .sendable { number, probe in number * 10 + probe.value() }
        )

        #expect(result == 34)
    }

    @Test
    func functionReturnsWhatTheClosureReturns() async throws {
        let captured: CInt = 40

        let result = Cxx.callIntFunction(consuming: .init { captured + 2 })

        #expect(result == 42)
    }

    @Test
    func functionReturnsATriviallyCopyableStruct() async throws {
        let result = Cxx.callTrivialResultFunction(
            7,
            consuming: .init { (argument: CInt) in
                Cxx.TrivialResult(flag: true, value: Int64(argument) * 3)
            }
        )

        #expect(result.flag)
        #expect(result.value == 21)
    }

    @Test
    func functionReturnsAValueWithADestructor() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        let result = Cxx.callCopyCountingProbeResultFunction(
            9,
            consuming: .init { number in Cxx.CopyCountingProbe(number * 2) }
        )

        #expect(result == 18)
        #expect(Cxx.copyCountingProbeCopyCount() == 0, "the result should be moved into C++")
        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func functionReturnsAMoveOnlyValue() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveMoveOnlyProbeCount()

        let result = Cxx.callMoveOnlyProbeResultFunction(
            9,
            consuming: .init { number in Cxx.MoveOnlyProbe(number * 3) }
        )

        #expect(result == 27)
        #expect(Cxx.liveMoveOnlyProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func functionCanBeCalledMoreThanOnce() async throws {
        var calls = 0

        Cxx.callVoidFunction(3, consuming: .init { calls += 1 })

        #expect(calls == 3)
    }

    @Test
    func functionContextIsReleasedWhenTheFunctionIsDestroyed() async throws {
        weak var weakProbe: Probe?

        do {
            let probe = Probe()
            weakProbe = probe

            Cxx.callVoidFunction(2, consuming: .init { _ = probe })
        }

        #expect(weakProbe == nil, "the closure context should be released along with the function")
    }

    @Test
    func functionContextIsReleasedWhenTheFunctionIsNeverCalled() async throws {
        weak var weakProbe: Probe?
        var didCall = false

        do {
            let probe = Probe()
            weakProbe = probe

            // Unlike a completion handler, a function may be destroyed without having been called.
            Cxx.callVoidFunction(
                0,
                consuming: .init {
                    _ = probe
                    didCall = true
                }
            )
        }

        #expect(!didCall)
        #expect(weakProbe == nil, "the closure context should be released even if the function never ran")
    }

    @Test
    func constReferenceArgumentIsCopiedAndLeftWithTheCaller() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()
        let recorder = Recorder()

        let valueAfterCalls = Cxx.callCopyCountingProbeFunction(
            11,
            consuming: .init { (probe: Cxx.CopyCountingProbe) in
                recorder.values.append(probe.value())
            }
        )

        #expect(recorder.values == [11, 11], "Swift should see the value C++ passed, on every call")
        #expect(valueAfterCalls == 11, "the caller's object should not have been moved from")
        #expect(Cxx.copyCountingProbeCopyCount() == 2, "exactly one copy should be made for Swift per call")
        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func rvalueArgumentIsMovedRatherThanCopied() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()
        let recorder = Recorder()

        Cxx.callCopyCountingProbeRvalueFunction(
            12,
            consuming: .init { probe in recorder.values.append(probe.value()) }
        )

        #expect(recorder.values == [12, 12])
        #expect(Cxx.copyCountingProbeCopyCount() == 0, "a copyable argument passed as an rvalue should still be moved")
        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func byValueArgumentIsNotCopiedAgainForSwift() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()
        let recorder = Recorder()

        Cxx.callCopyCountingProbeValueFunction(
            13,
            consuming: .init { probe in recorder.values.append(probe.value()) }
        )

        #expect(recorder.values == [13])
        #expect(Cxx.copyCountingProbeCopyCount() == 1, "only C++ passing its object by value should copy it")
        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func functionArgumentHoldingAManagedReferenceLeavesTheCallersCountAlone() async throws {
        Cxx.resetSharedProbe()

        // See argumentHoldingAManagedReferenceLeavesTheCallersCountAlone().
        let refCountAfter = Cxx.callSharedProbeHolderFunction(consuming: .init { _ in })

        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls(),
            "the bridge must balance every retain and release it causes"
        )
        #expect(refCountAfter == 1, "the caller's own reference must survive both calls")
    }

    @Test
    func moveOnlyArgumentIsTakenOnEveryCall() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveMoveOnlyProbeCount()
        let recorder = Recorder()

        Cxx.callMoveOnlyProbeFunction(
            5,
            6,
            consuming: .init { (probe: consuming Cxx.MoveOnlyProbe) in
                recorder.values.append(probe.value())
            }
        )

        #expect(recorder.values == [5, 6])
        #expect(Cxx.liveMoveOnlyProbeCount() == baseline, "each argument should be destroyed exactly once")
    }

    @Test
    func functionTakingAMoveOnlyArgumentCanReturnAValue() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveMoveOnlyProbeCount()

        let result = Cxx.callMoveOnlyProbeIntFunction(
            7,
            consuming: .init { (probe: consuming Cxx.MoveOnlyProbe) in
                probe.value() * 2
            }
        )

        #expect(result == 14)
        #expect(Cxx.liveMoveOnlyProbeCount() == baseline, "the argument should be destroyed exactly once")
    }

    @Test
    func functionArgumentIsRelocatedWithItsMoveConstructor() async throws {
        let recorder = Recorder()

        // See noncopyableArgumentIsRelocatedWithItsMoveConstructor().
        Cxx.callSelfReferentialProbeFunction(
            7,
            consuming: .init { (probe: consuming Cxx.SelfReferentialProbe) in
                unsafe recorder.values.append(probe.interiorPointerIsValid() ? 1 : 0)
                unsafe recorder.values.append(probe.valueThroughInteriorPointer())
            }
        )

        #expect(
            recorder.values == [1, 7],
            "a noncopyable argument must be relocated with its move constructor, not by copying its bytes"
        )
    }

    @Test
    func referenceTypeArgumentIsTheCallersObject() async throws {
        Cxx.resetSharedProbe()

        // A reference the closure adds shows up on the caller's object only if that is what Swift was given.
        let refCountAfter = Cxx.callSharedProbeReferenceFunction(consuming: .init { probe in probe.ref() })

        #expect(refCountAfter == 3, "each of the two calls should add a reference to the caller's object")
        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls() + 2,
            "the bridge must balance every retain and release it causes"
        )
    }

    @Test
    func referenceToAValueIsAPointerToTheCallersObject() async throws {
        let result = Cxx.callIntReferenceFunction(20, consuming: .init { number in unsafe number.pointee += 1 })

        #expect(result == 21, "C++ should see what Swift wrote through the reference")
    }

    @Test
    func functionTakesTwoArguments() async throws {
        Cxx.resetCopyCountingProbeCounts()

        let result = Cxx.callIntAndCopyCountingProbeFunction(
            3,
            4,
            consuming: .init { number, probe in number * 10 + probe.value() }
        )

        #expect(result == 34)
        #expect(Cxx.copyCountingProbeCopyCount() == 1, "the second argument should be copied once")
    }

    // MARK: Completion handlers

    @Test
    func completionHandlersPassTheirArgumentTheWayCxxDeclaresIt() async throws {
        // A noncopyable argument is declared `&&`, so Swift takes it. Everything else is passed by value and
        // copied, including `SharedProbeHolder`, which is trivially copyable in C++ but holds a managed
        // reference in Swift.
        #expect(Cxx.VoidCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftNoArgument.self)
        #expect(Cxx.IntCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftCopiedArgument.self)
        #expect(Cxx.CopyCountingProbeCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftCopiedArgument.self)
        #expect(Cxx.SharedProbeHolderCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftCopiedArgument.self)
        #expect(Cxx.MoveOnlyProbeCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftTakenArgument.self)
        #expect(Cxx.SelfReferentialProbeCompletionHandler.SwiftArgumentPassing.self == WTF.SwiftTakenArgument.self)
    }
    @Test
    func completionHandlerReceivesItsArgument() async throws {
        let result = await withCheckedContinuation { continuation in
            let completionHandler = Cxx.IntCompletionHandler { argument in
                continuation.resume(returning: argument)
            }

            Cxx.callIntCompletionHandler(3, consuming: completionHandler)
        }

        #expect(result == 3)
    }

    @Test
    func wtfCompletionHandlerCanBeInvokedFromSwift() async throws {
        let result = await withCheckedContinuation { continuation in
            let completionHandler = Cxx.IntCompletionHandler(continuation)

            Cxx.callIntCompletionHandler(3, consuming: completionHandler)
        }

        #expect(result == 3)
    }

    @Test
    func completionHandlerPreservesCapturedState() async throws {
        let captured: CInt = 40

        let result = await withCheckedContinuation { continuation in
            let completionHandler = Cxx.IntCompletionHandler { argument in
                continuation.resume(returning: argument + captured)
            }

            Cxx.callIntCompletionHandler(2, consuming: completionHandler)
        }

        #expect(result == 42)
    }

    @Test
    func voidCompletionHandlerCanBeInvokedFromSwift() async throws {
        var didCall = false

        let completionHandler = Cxx.VoidCompletionHandler {
            didCall = true
        }
        Cxx.callVoidCompletionHandler(consuming: completionHandler)

        #expect(didCall)
    }

    @Test
    func voidCompletionHandlerWorksWithAContinuation() async throws {
        await withCheckedContinuation { continuation in
            let completionHandler = Cxx.VoidCompletionHandler(continuation)

            Cxx.callVoidCompletionHandler(consuming: completionHandler)
        }
    }

    @Test
    func separateHandlersDoNotShareAContext() async throws {
        let recorder = Recorder()

        let first = Cxx.IntCompletionHandler { recorder.values.append($0 * 10) }
        let second = Cxx.IntCompletionHandler { recorder.values.append($0 * 100) }

        Cxx.callIntCompletionHandler(1, consuming: first)
        Cxx.callIntCompletionHandler(2, consuming: second)

        #expect(recorder.values == [10, 200])
    }

    // MARK: Context lifetime

    @Test
    func contextIsReleasedAfterTheHandlerIsCalled() async throws {
        weak var weakProbe: Probe?

        do {
            let probe = Probe()
            weakProbe = probe

            let completionHandler = Cxx.IntCompletionHandler { _ in
                // Capture the probe so it is kept alive only by the closure context.
                _ = probe
            }
            Cxx.callIntCompletionHandler(1, consuming: completionHandler)
        }

        #expect(weakProbe == nil, "the closure context should be released once the handler has run")
    }

    @Test
    func contextSurvivesUntilTheHandlerIsInvokedLater() async throws {
        // Leaving a stored handler behind would strand it for the next test, so clear the
        // slot even if this test returns early.
        defer { Cxx.resetStoredIntCompletionHandler() }

        // storeIntCompletionHandler() returns without calling the handler, so the closure has
        // to outlive that call.
        let result = await withCheckedContinuation { continuation in
            Cxx.storeIntCompletionHandler(consuming: .init(continuation))

            Cxx.invokeStoredIntCompletionHandler(9)
        }

        #expect(result == 9)
    }

    // MARK: Noncopyable arguments

    @Test
    func moveOnlyCompletionHandlerReceivesItsArgument() async throws {
        let recorder = Recorder()

        Cxx.callMoveOnlyProbeCompletionHandler(
            5,
            consuming: .init { (probe: consuming Cxx.MoveOnlyProbe) in
                recorder.values.append(probe.value())
            }
        )

        #expect(recorder.values == [5])
        #expect(Cxx.liveMoveOnlyProbeCount() == 0, "the argument should be destroyed exactly once")
    }

    @Test
    func moveOnlyArgumentIsDestroyedWhenTheClosureIgnoresIt() async throws {
        // C++ hands ownership of the argument to Swift, so nothing else will destroy it if the closure
        // does not look at it.
        Cxx.callMoveOnlyProbeCompletionHandler(8, consuming: .init { _ in })

        #expect(Cxx.liveMoveOnlyProbeCount() == 0, "an ignored argument should still be destroyed")
    }

    @Test
    func storedMoveOnlyCompletionHandlerSurvivesUntilInvoked() async throws {
        // See contextSurvivesUntilTheHandlerIsInvokedLater().
        defer { Cxx.resetStoredMoveOnlyProbeCompletionHandler() }

        let recorder = Recorder()

        Cxx.storeMoveOnlyProbeCompletionHandler(
            consuming: .init { (probe: consuming Cxx.MoveOnlyProbe) in
                recorder.values.append(probe.value())
            }
        )
        Cxx.invokeStoredMoveOnlyProbeCompletionHandler(9)

        #expect(recorder.values == [9])
        #expect(Cxx.liveMoveOnlyProbeCount() == 0, "the argument should be destroyed exactly once")
    }

    // MARK: Copyable, non-trivially-copyable arguments

    @Test
    func copyableArgumentIsCopiedRatherThanTakenFromTheCaller() async throws {
        Cxx.resetCopyCountingProbeCounts()

        let recorder = Recorder()

        // A copyable argument reaches Swift as a copy made by Swift, not by C++.
        Cxx.callCopyCountingProbeCompletionHandler(
            11,
            consuming: .init { (probe: Cxx.CopyCountingProbe) in
                recorder.values.append(probe.value())
            }
        )

        #expect(recorder.values == [11], "Swift should see the value C++ passed")
        #expect(Cxx.copyCountingProbeCopyCount() == 1, "exactly one copy should be made for Swift")
        #expect(Cxx.liveCopyCountingProbeCount() == 0, "every probe should be destroyed")
    }

    // MARK: Arguments holding a managed reference

    @Test
    func argumentHoldingAManagedReferenceLeavesTheCallersCountAlone() async throws {
        Cxx.resetSharedProbe()

        // The closure never looks at the argument, so any change to the reference count is the bridge's
        // doing rather than the closure's. C++ passed a borrowed reference and still holds it.
        let refCountAfter = Cxx.callSharedProbeHolderCompletionHandler(consuming: .init { _ in })

        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls(),
            "the bridge must balance every retain and release it causes"
        )
        #expect(refCountAfter == 1, "the caller's own reference must survive the handler")
    }

    // MARK: Relocation

    @Test
    func noncopyableArgumentIsRelocatedWithItsMoveConstructor() async throws {
        let recorder = Recorder()

        // Pins the property that WTF::CompletionHandler's static_assert relies on: a noncopyable
        // argument with a non-trivial destructor is relocated by running its C++ move constructor, so
        // a pointer into the object stays valid. If Swift ever copies the bytes instead, the interior
        // pointer is left aimed at storage C++ has already abandoned.
        Cxx.callSelfReferentialProbeCompletionHandler(
            7,
            consuming: .init { (probe: consuming Cxx.SelfReferentialProbe) in
                unsafe recorder.values.append(probe.interiorPointerIsValid() ? 1 : 0)
                unsafe recorder.values.append(probe.valueThroughInteriorPointer())
            }
        )

        #expect(
            recorder.values == [1, 7],
            "a noncopyable argument must be relocated with its move constructor, not by copying its bytes"
        )
    }

    // MARK: Expected

    @Test
    func expectedExposesItsValue() async throws {
        let value = try Cxx.makeIntExpected(3).value

        #expect(value == 3)
    }

    @Test
    func unexpectedThrowsItsError() async throws {
        let unexpected = Cxx.makeIntUnexpected(.TooLarge)

        #expect(unexpected.has_value() == false)

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooLarge)
    }

    @Test
    func readingTheValueLeavesTheExpectedAlone() async throws {
        let expected = Cxx.makeIntExpected(7)

        // `value` borrows rather than takes, so nothing here should be a one-shot read.
        let first = try expected.value
        let second = try expected.value

        #expect(first == 7)
        #expect(second == 7)
        #expect(expected.has_value())
    }

    @Test
    func readingAnUnexpectedLeavesTheErrorInPlace() async throws {
        let unexpected = Cxx.makeIntUnexpected(.TooSmall)

        // See readingTheValueLeavesTheExpectedAlone(): the failure path has to be repeatable too.
        for _ in 0..<2 {
            let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
                _ = try unexpected.value
            }
            #expect(thrown.error == .TooSmall)
        }
    }

    // MARK: Copyable, non-trivially-copyable values

    @Test
    func readingACopyableValueCopiesItExactlyOnce() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // Sampled rather than assumed to be zero. There is no way to reset a count of live objects, so a
        // probe stranded by an earlier test would otherwise fail this one and point the reader here
        // rather than at the leak.
        let baseline = Cxx.liveCopyCountingProbeCount()

        do {
            let expected = Cxx.makeCopyCountingProbeExpected(11)
            let probe = try expected.value

            // Sampled before the last use of either probe below, so neither can have been released early
            // by the time these are read.
            let copies = Cxx.copyCountingProbeCopyCount()
            let live = Cxx.liveCopyCountingProbeCount() - baseline

            #expect(probe.value() == 11, "Swift should see the value C++ stored")
            #expect(expected.has_value(), "reading the value should not have emptied the expected")
            #expect(copies == 1, "exactly one copy should be made for Swift")
            #expect(live == 2, "the expected should still hold its own probe")
        }

        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func theValueOutlivesTheExpectedItWasReadFrom() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        let probe: Cxx.CopyCountingProbe
        do {
            let expected = Cxx.makeCopyCountingProbeExpected(12)
            probe = try expected.value
        }

        let live = Cxx.liveCopyCountingProbeCount() - baseline

        // The expected -- and the probe it held -- are gone, so a `value` that handed Swift a pointer into
        // the expected rather than a copy would be reading freed storage here.
        #expect(probe.value() == 12)
        #expect(live == 1, "only Swift's copy should still be alive")
    }

    @Test
    func readingAnUnexpectedNeverTouchesTheValue() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        do {
            let unexpected = Cxx.makeCopyCountingProbeUnexpected(.TooSmall)

            let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
                _ = try unexpected.value
            }

            #expect(thrown.error == .TooSmall)
            #expect(Cxx.copyCountingProbeCopyCount() == 0, "an expected holding an error has no value to copy")
        }

        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    // MARK: Values holding a managed reference

    @Test
    func valueHoldingAManagedReferenceLeavesTheCallersCountAlone() async throws {
        Cxx.resetSharedProbe()

        do {
            let holder = try Cxx.makeSharedProbeHolderExpected().value

            // See readingACopyableValueCopiesItExactlyOnce(): sampled before the last use of `holder`, so
            // its reference is certainly still held here.
            let countWhileHeld = Cxx.sharedProbeRefCount()
            extendLifetime(holder)

            #expect(countWhileHeld == 2, "Swift's copy of the value should hold a reference of its own")
        }

        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls(),
            "reading the value must balance every retain and release it causes"
        )
        #expect(Cxx.sharedProbeRefCount() == 1, "the C++ side's own reference must survive the read")
    }

    @Test
    func readingAnUnexpectedNeverRetainsTheManagedReference() async throws {
        Cxx.resetSharedProbe()

        do {
            let unexpected = Cxx.makeSharedProbeHolderUnexpected(.TooSmall)

            let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
                _ = try unexpected.value
            }

            // A bridge that loaded the value union before checking has_value() would have retained the
            // shared probe by now.
            #expect(thrown.error == .TooSmall)
            #expect(Cxx.sharedProbeRefCount() == 1, "an expected holding an error has no value to retain")
        }

        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls(),
            "reading the error must balance every retain and release it causes"
        )
        #expect(Cxx.sharedProbeRefCount() == 1, "the C++ side's own reference must survive the read")
    }

    // MARK: Noncopyable values

    @Test
    func noncopyableValueCanBeConsumed() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveMoveOnlyProbeCount()

        do {
            let probe = try Cxx.makeMoveOnlyProbeExpected(5).consume()

            let live = Cxx.liveMoveOnlyProbeCount() - baseline

            // A moved-from probe reports -1, so this also proves Swift was handed the destination of the
            // move rather than its source.
            #expect(probe.value() == 5)
            #expect(live == 1, "only the consumed value should still be alive")
        }

        #expect(
            Cxx.liveMoveOnlyProbeCount() == baseline,
            "the consumed value should be destroyed exactly once"
        )
    }

    @Test
    func consumingAnUnexpectedThrowsItsError() async throws {
        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try Cxx.makeMoveOnlyProbeUnexpected(.TooLarge).consume()
        }

        #expect(thrown.error == .TooLarge)
    }

    @Test
    func consumingAnUnsafeUnexpectedThrowsItsError() async throws {
        // consumingAnUnexpectedThrowsItsError() covers the failure path for a value Swift imports as
        // safe; this covers it for one Swift imports as `@unsafe`.
        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unsafe Cxx.makeSelfReferentialProbeUnexpected(.TooSmall).consume()
        }

        #expect(thrown.error == .TooSmall)
    }

    @Test
    func consumingAnUnexpectedDestroysTheExpectedItConsumed() async throws {
        // An expected holding an error holds no value, so none of the value-side counters can see what
        // the failure path did with the expected it was handed. An error that counts its own lifetime
        // can: this is what proves `consume()` neither leaks nor double-destroys on the way out.
        let baseline = Cxx.liveCountingProbeErrorCount()

        do {
            let thrown = try #require(throws: CxxUnexpected<Cxx.CountingProbeError>.self) {
                _ = try Cxx.makeCountedErrorUnexpected(.TooLarge).consume()
            }

            #expect(thrown.error.value() == .TooLarge)
        }

        #expect(
            Cxx.liveCountingProbeErrorCount() == baseline,
            "the failure path should destroy the expected it consumed, exactly once"
        )
    }

    @Test
    func consumedNoncopyableValueIsRelocatedWithItsMoveConstructor() async throws {
        // The same property noncopyableArgumentIsRelocatedWithItsMoveConstructor() pins, on the way out of
        // an expected rather than into a completion handler: taking the value has to run the C++ move
        // constructor, or the probe's pointer into itself is left aimed at storage C++ has abandoned.
        // takeSelfReferentialProbeValue()'s static assertion is what makes Swift do that.
        let probe = try unsafe Cxx.makeSelfReferentialProbeExpected(7).consume()

        let interiorPointerIsValid = unsafe probe.interiorPointerIsValid()
        let valueThroughInteriorPointer = unsafe probe.valueThroughInteriorPointer()

        #expect(
            interiorPointerIsValid,
            "a noncopyable value must be relocated with its move constructor, not by copying its bytes"
        )
        #expect(valueThroughInteriorPointer == 7)
    }

    // MARK: Making an expected from Swift

    @Test
    func expectedMadeFromSwiftHoldsItsValue() async throws {
        let expected: Cxx.IntExpected = WTF.makeExpected(CInt(3))

        #expect(try expected.value == 3)
    }

    @Test
    func unexpectedMadeFromSwiftHoldsItsError() async throws {
        let unexpected: Cxx.IntExpected = WTF.makeUnexpected(Cxx.ProbeError.TooLarge)

        #expect(unexpected.has_value() == false)

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooLarge)
    }

    @Test
    func expectedTypeCanBeInferredFromAParameter() async throws {
        // How Swift usually hands one to C++: straight into a parameter, like a completion handler's.
        func value(of expected: Cxx.IntExpected) throws(CxxUnexpected<Cxx.ProbeError>) -> CInt {
            try expected.value
        }

        #expect(try value(of: WTF.makeExpected(CInt(4))) == 4)
    }

    @Test
    func makingAnExpectedCopiesTheValueExactlyOnce() async throws {
        Cxx.resetCopyCountingProbeCounts()

        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        do {
            let probe = Cxx.CopyCountingProbe(13)
            let expected: Cxx.CopyCountingProbeExpected = WTF.makeExpected(probe)

            // Sampled before `expected` is read below, which makes a copy of its own.
            let copies = Cxx.copyCountingProbeCopyCount()
            let live = Cxx.liveCopyCountingProbeCount() - baseline

            // `probe` is still used here, so Swift has to copy it into makeExpected's by-value parameter
            // rather than give it up. makeExpected then moves that copy into the expected.
            #expect(probe.value() == 13)
            #expect(try expected.value.value() == 13)
            #expect(copies == 1, "the value should be copied exactly once on its way into the expected")
            #expect(live == 2, "only Swift's probe and the expected's should be alive")
        }

        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    @Test
    func makingAnUnexpectedNeverMakesAValue() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        let unexpected: Cxx.CopyCountingProbeExpected = WTF.makeUnexpected(Cxx.ProbeError.TooSmall)

        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "an expected holding an error holds no value")

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooSmall)
    }

    @Test
    func makingAnExpectedFromAValueHoldingAManagedReferenceBalancesItsCount() async throws {
        Cxx.resetSharedProbe()

        do {
            let holder = try Cxx.makeSharedProbeHolderExpected().value
            let expected: Cxx.SharedProbeHolderExpected = WTF.makeExpected(holder)

            extendLifetime(holder)
            extendLifetime(expected)
        }

        // SharedProbeHolder is trivially copyable, so C++ never retains the probe it points to. Passing it
        // to makeExpected must not leave behind a retain that only C++ was in a position to balance.
        #expect(
            Cxx.sharedProbeRefCalls() == Cxx.sharedProbeDerefCalls(),
            "making the expected must balance every retain and release it causes"
        )
        #expect(Cxx.sharedProbeRefCount() == 1, "the C++ side's own reference must survive")
    }

    @Test
    func voidExpectedCanBeMadeFromSwift() async throws {
        let expected: Cxx.VoidExpected = WTF.makeExpected()
        let unexpected: Cxx.VoidExpected = WTF.makeUnexpected(Cxx.ProbeError.TooSmall)

        #expect(expected.has_value())
        #expect(unexpected.has_value() == false)
        #expect(Cxx.voidExpectedError(unexpected) == .TooSmall)
    }

    // MARK: Making an expected from a throwing closure

    @Test
    func initializersMakeWhatTheirLabelsSay() async throws {
        // `.TooSmall` resolves here, unlike with `WTF.makeUnexpected(_:)`, because `init(unexpected:)` takes the
        // concrete error type rather than a generic parameter.
        let expected = Cxx.IntExpected(value: 8)
        let unexpected = Cxx.IntExpected(unexpected: .TooSmall)

        #expect(try expected.value == 8)

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooSmall)
    }

    @Test
    func catchingAReturnedValueMakesAnExpected() async throws {
        let expected = Cxx.IntExpected { () throws(CxxUnexpected<Cxx.ProbeError>) in 9 }

        #expect(try expected.value == 9)
    }

    @Test
    func catchingAThrownErrorMakesAnUnexpected() async throws {
        let unexpected = Cxx.IntExpected { () throws(CxxUnexpected<Cxx.ProbeError>) in
            throw CxxUnexpected(error: .TooLarge)
        }

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooLarge)
    }

    @Test
    func catchingAnAsyncClosureMakesAnExpected() async throws {
        var suspensions = 0

        let expected = await Cxx.IntExpected { () async throws(CxxUnexpected<Cxx.ProbeError>) in
            await Task.yield()
            suspensions += 1
            return 10
        }

        // Reading `suspensions` after the closure mutated it only compiles because init(catching:) runs the closure
        // on the caller's isolation. Without `nonisolated(nonsending)`, passing the closure would send it.
        #expect(suspensions == 1)
        #expect(try expected.value == 10)
    }

    @Test
    func catchingAnAsyncThrownErrorMakesAnUnexpected() async throws {
        let unexpected = await Cxx.IntExpected { () async throws(CxxUnexpected<Cxx.ProbeError>) in
            await Task.yield()
            throw CxxUnexpected(error: .TooSmall)
        }

        let thrown = try #require(throws: CxxUnexpected<Cxx.ProbeError>.self) {
            _ = try unexpected.value
        }
        #expect(thrown.error == .TooSmall)
    }

    @Test
    func catchingLeavesOnlyTheExpectedsValueAlive() async throws {
        // See readingACopyableValueCopiesItExactlyOnce().
        let baseline = Cxx.liveCopyCountingProbeCount()

        do {
            let expected = Cxx.CopyCountingProbeExpected { () throws(CxxUnexpected<Cxx.ProbeError>) in
                Cxx.CopyCountingProbe(14)
            }

            // Sampled before `expected` is read below, which makes a copy of its own.
            let live = Cxx.liveCopyCountingProbeCount() - baseline

            #expect(try expected.value.value() == 14)
            #expect(live == 1, "every probe made on the way into the expected should be gone")
        }

        #expect(Cxx.liveCopyCountingProbeCount() == baseline, "every probe should be destroyed")
    }

    // MARK: ensureOnMainRunLoop

    @Test
    func ensureOnMainRunLoopRunsAtOnceOnTheMainThread() async throws {
        let recorder = Recorder()

        ensureOnMainRunLoop {
            recorder.values.append(1)
        }

        #expect(recorder.values == [1])
    }

    @Test
    func ensureOnMainRunLoopRunsOnTheMainThreadWhenCalledFromAnotherThread() async throws {
        await withCheckedContinuation { (continuation: CheckedContinuation<Void, Never>) in
            Thread.detachNewThread {
                ensureOnMainRunLoop {
                    #expect(Thread.isMainThread)
                    continuation.resume()
                }
            }
        }
    }
}

// MARK: - WTF::String conversions

struct WTFStringConversionTests {
    @Test(arguments: ["", "hello", "caf\u{E9}", "\u{1F389} party", "a\0b"])
    func convertsToAndFromSwiftString(_ string: Swift.String) throws {
        let converted = WTF.String(string)

        #expect(!converted.isNull())
        #expect(Int(converted.length()) == string.utf16.count)
        #expect(Swift.String(converted) == string)
        #expect(try Swift.String(strict: converted) == string)
    }

    @Test
    func nullStringConvertsToNil() throws {
        #expect(Swift.String(WTF.String()) == nil)
        #expect(try Swift.String(strict: WTF.String()) == nil)
    }

    @Test
    func unpairedSurrogateBecomesReplacementCharacter() {
        // A Swift string can't hold an unpaired surrogate, so make the WTF string from an NSString.
        let string = WTF.String(unsafe NSString(characters: [0xD800, 0x61], length: 2) as CFString)

        #expect(Swift.String(string) == "\u{FFFD}a")
    }

    @Test
    func strictConversionThrowsForUnpairedSurrogate() {
        let string = WTF.String(unsafe NSString(characters: [0xD800], length: 1) as CFString)

        #expect(throws: WTF.UTF8ConversionError.Invalid) {
            try Swift.String(strict: string)
        }
    }

    @Test
    func initializesFromStringLiteral() {
        let string: WTF.String = "caf\u{E9}"

        #expect(Swift.String(string) == "caf\u{E9}")
    }

    @Test
    func initializesFromNilLiteral() {
        let string: WTF.String = nil

        #expect(string.isNull())
    }

    @Test
    func stringsCompareByContents() {
        let string = WTF.String("caf\u{E9}")

        #expect(string == WTF.String("caf\u{E9}"))
        #expect(string != WTF.String("cafe"))
        // Comparing arrays takes the conformance, not only the imported operator==.
        #expect([string, WTF.String()] == [WTF.String("caf\u{E9}"), WTF.String()])
    }

    @Test
    func nullStringIsNotEqualToEmptyString() throws {
        let empty = WTF.String("")
        try #require(!empty.isNull())

        #expect(WTF.String() == WTF.String())
        #expect(empty == WTF.String(""))
        #expect(WTF.String() != empty)
    }

    @Test
    func stringCanBeReadFromAnotherTask() async {
        let string = WTF.String("caf\u{E9}")

        // `string` is used again below, so the task can only capture it because WTF.String is Sendable.
        let read = await Task.detached { Swift.String(string) }.value

        #expect(read == Swift.String(string))
    }

    #if compiler(>=6.5) && (HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA)
    @Test(arguments: ["", "hello", "caf\u{E9}", "\u{1F389} party", "a\0b"])
    func createsStringImplFromSwiftString(_ string: Swift.String) {
        let impl = WTF.StringImpl(string)
        // Read before a closure captures impl, which adds a reference.
        let refCount = impl.refCount()

        #expect(impl.isStatic() || refCount == 1)
        #expect(Int(impl.length()) == string.utf16.count)
        #expect(Swift.String(WTF.String(impl)) == string)
    }

    @Test
    func stringImplCanBeReadFromAnotherTask() async {
        let impl = WTF.StringImpl("caf\u{E9}")

        // `impl` is used again below, so the task can only capture it because WTF.StringImpl is Sendable.
        let length = await Task.detached { impl.length() }.value

        #expect(length == impl.length())
    }
    #endif

    // Array.span needs the Swift 6.2 standard library.
    #if HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA
    @Test
    func utf16CodeUnitsAreCopiedWithoutTranscoding() throws {
        // An unpaired surrogate, which a Swift string can't hold.
        let original: [UInt16] = [0x0041, 0xD800, 0x0042]
        var codeUnits = original

        let string = WTF.String(codeUnits.span)
        // A string that kept a view of the array would change with it.
        codeUnits[0] = 0x005A

        try #require(!string.is8Bit())
        #expect(elements(of: string.span16()) == original)
    }

    @Test
    func latin1CharactersAreCopiedWithoutTranscoding() throws {
        let bytes: [UInt8] = [0x63, 0xE9, 0xFF]
        var characters = bytes.map { WTF.Latin1Character($0) }

        let string = WTF.String(characters.span)
        // A string that kept a view of the array would change with it.
        characters[0] = WTF.Latin1Character(0x5A)

        try #require(string.is8Bit())
        #expect(elements(of: string.span8()).map(\.value) == bytes)
    }

    @Test
    func latin1BytesAreCopiedWithoutTranscoding() throws {
        let bytes: [UInt8] = [0x63, 0xE9, 0xFF]
        var characters = bytes.map { CChar(bitPattern: $0) }

        let string = WTF.String.fromLatin1(characters.span)
        // A string that kept a view of the array would change with it.
        characters[0] = 0x5A

        try #require(string.is8Bit())
        #expect(elements(of: string.span8()).map(\.value) == bytes)
    }

    @Test
    func emptySpanMakesAnEmptyOrNullString() {
        let codeUnits: [UInt16] = []
        let characters: [WTF.Latin1Character] = []
        let bytes: [CChar] = []

        // Empty, but not necessarily non-null: a span with no address makes the null string.
        #expect(WTF.String(codeUnits.span).isEmpty())
        #expect(WTF.String(characters.span).isEmpty())
        #expect(WTF.String.fromLatin1(bytes.span).isEmpty())
    }

    @Test
    func eightBitAndSixteenBitStringsWithTheSameTextAreEqual() throws {
        let bytes: [UInt8] = [0x63, 0xE9]
        let characters = bytes.map { WTF.Latin1Character($0) }
        let codeUnits = bytes.map { UInt16($0) }

        let eightBit = WTF.String(characters.span)
        let sixteenBit = WTF.String(codeUnits.span)
        try #require(eightBit.is8Bit() && !sixteenBit.is8Bit())

        // Once both hashes are computed, == compares them first.
        #expect(eightBit.hash() == sixteenBit.hash())
        #expect(eightBit == sixteenBit)
        #expect(sixteenBit == eightBit)
    }
    #endif
}

// MARK: - WTF::ASCIILiteral conversions

struct WTFASCIILiteralConversionTests {
    @Test(arguments: ["", "a", "hello"] as [StaticString])
    func holdsTheCharactersOfAStaticString(_ string: StaticString) {
        let literal = WTF.ASCIILiteral(string)

        #expect(!literal.isNull())
        #expect(literal.length() == string.utf8CodeUnitCount)
        #expect(literal.codeUnitAt(literal.length()) == 0, "the characters should be null-terminated")
        #expect(Swift.String(WTF.String(literal)) == string.description)
    }

    @Test
    func namesAWorkQueue() {
        let queue = WTF.WorkQueue.create(WTF.ASCIILiteral("WTFASCIILiteralConversionTests")).get()

        #expect(queue.dispatchQueue()?.label == "WTFASCIILiteralConversionTests")
    }
}

#endif // compiler(>=6.4)
