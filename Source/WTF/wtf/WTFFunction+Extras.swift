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

public import wtf.Core.SwiftClosureSupport

/// A protocol that every specialization of `WTF::Function` conforms to, which allows Swift to easily call functions
/// that accept `WTF::Function` parameters.
///
/// For example, this makes it possible to call a function like:
///
/// ```cpp
/// using ShouldIncludeFunction = WTF::Function<bool(const String&)>;
/// void removeAll(ShouldIncludeFunction&&);
/// ```
///
/// via the `init(isolation:_:)` initializer, in code that is isolated to an actor:
///
/// ```swift
/// removeAll(consuming: .init { name in name.isEmpty() })
/// ```
///
/// or via `sendable(_:)` anywhere else:
///
/// ```swift
/// removeAll(consuming: .sendable { name in name.isEmpty() })
/// ```
///
/// C++ may call a function on any thread. One made with `init(isolation:_:)` belongs to the actor it was created on: its
/// closure can use that actor's state, and calling it anywhere else is a precondition failure. One made with
/// `sendable(_:)` may be called anywhere, so its closure must be `@Sendable`.
///
/// `WTF::Function` conforms through `SWIFT_CONFORMS_TO_PROTOCOL`, and C++ derives `SwiftSignature` from its parameter
/// and return types, so there is nothing to declare. A function may have up to two parameters, and what the closure
/// takes for each follows from how C++ declares it:
///
/// - `T` or `T&&`: the value, as a `consuming` argument if `T` is not copyable.
/// - `const T&`: a copy of the value, or what `T&` gives if `T` has no copy constructor.
/// - `T&`: the object itself if Swift imports `T` as a reference type, and otherwise a pointer to it that is valid
///   until the closure returns.
///
/// The function may return `void`, a `BitwiseCopyable` value, or a value of a type with a non-trivial destructor, such
/// as `WTF.String`.
///
/// A raw pointer is not supported as a parameter or as the result, and neither is a type that can't escape, such as
/// `WTF.StringView`. A type that Swift imports as a reference type is only supported as `T&`, or as a `const T&` that
/// has no copy constructor.
///
/// Unlike a completion handler, a function may be called any number of times, or never, so there is no initializer that
/// takes a continuation.
///
/// - Important: Do not conform anything else to this protocol, or implement its requirements yourself. It is unsafe to do so.
public protocol CxxFunction: ~Copyable {
    /// How the function passes its arguments to Swift and takes its result.
    associatedtype SwiftSignature: CxxClosureSignature

    /// Creates a function from the C ABI a Swift closure reduces to: a function pointer, an opaque context, and a
    /// destructor for that context.
    ///
    /// - Parameters:
    ///   - invoke: The function pointer.
    ///   - destroy: The function describing how to destroy the closure.
    ///   - context: An opaque context for the closure.
    /// - Important: Do not implement or call this yourself.
    init(invoke: WTF.SwiftFunctionInvoke, destroy: WTF.SwiftClosureDestroy, context: UnsafeMutableRawPointer)
}

/// The slots of a C++ callable: one for each parameter, and one for its result.
///
/// Swift gets an argument, or gives the result, by calling its slot. C++ implements the slots, so Swift's importer
/// decides what a closure takes and returns. `WTF.SwiftUnsupported` stands in for the slot of a parameter or result that
/// Swift can't use.
///
/// - Important: Do not conform anything else to this protocol.
public protocol CxxClosureSignature {
    /// The first parameter's `CxxArgumentSlot`, or `WTF.SwiftNoArgument` if there is no first parameter.
    associatedtype Slot0

    /// The second parameter's `CxxArgumentSlot`, or `WTF.SwiftNoArgument` if there is no second parameter.
    associatedtype Slot1

    /// The result's `CxxResultSlot`.
    associatedtype ResultSlot
}

/// How one argument of a C++ callable reaches a Swift closure.
///
/// - Important: Do not conform anything else to this protocol.
public protocol CxxArgumentSlot {
    /// What the closure takes for this parameter.
    associatedtype Argument: ~Copyable

    /// A type that is `BitwiseCopyable` only if Swift imports this parameter's type the way its slot assumes.
    ///
    /// Swift doesn't check a conformance that C++ declares, so the `CxxFunction` initializers require this instead.
    associatedtype ImportCheck

    /// Creates the slot of the argument at `argument`.
    ///
    /// - Parameter argument: The address C++ passed for this parameter.
    init(_ argument: UnsafeMutableRawPointer)

    /// Hands the argument over. Call this once.
    ///
    /// - Returns: The argument.
    func take() -> Argument
}

/// The slot of a trivially destructible argument, which C++ keeps and Swift copies.
///
/// - Important: Do not conform anything else to this protocol.
public protocol CxxBorrowedArgumentSlot: CxxArgumentSlot where Argument: Copyable {
    /// The argument, which C++ still owns.
    ///
    /// - Returns: A pointer that is valid until the closure returns.
    func borrowed() -> UnsafePointer<Argument>
}

extension CxxBorrowedArgumentSlot {
    /// Copies the argument.
    ///
    /// - Returns: The copy.
    @export(implementation)
    public func take() -> Argument {
        // Safety: C++ passes the address of a live argument, and is blocked in the call while this reads it.
        unsafe borrowed().pointee
    }
}

/// How a Swift closure's result reaches a C++ callable.
///
/// - Important: Do not conform anything else to this protocol.
public protocol CxxResultSlot {
    /// What the closure returns.
    associatedtype Result: ~Copyable

    /// A type that is `BitwiseCopyable` only if Swift imports the result's type the way its slot assumes.
    ///
    /// Swift doesn't check a conformance that C++ declares, so the `CxxFunction` initializers require this instead.
    associatedtype ImportCheck

    /// Creates the slot of the result that goes in `result`.
    ///
    /// - Parameter result: The address C++ passed for the result, or `nil` if the callable returns `void`.
    init(_ result: UnsafeMutableRawPointer?)

    /// Hands the result over. Call this once.
    ///
    /// - Parameter value: The result.
    func put(_ value: consuming Result)
}

// The slot of the result of a callable that returns `void`. Its Swift half is here because C++ can't declare a type
// that Swift imports as `Void`.
extension WTF.SwiftVoidResultSlot {
    /// Nothing, since the callable returns `void`.
    public typealias Result = Void

    /// Nothing to check.
    public typealias ImportCheck = Void

    /// Does nothing, since there is no result.
    ///
    /// - Parameter value: Nothing.
    @export(implementation)
    public func put(_ value: consuming Void) {}
}

extension CxxFunction where Self: ~Copyable {
    /// Creates a function that owns `box` and dispatches to it.
    ///
    /// - Parameter box: The box holding the Swift closure to call.
    fileprivate init(box: SwiftFunctionBoxBase) {
        // Safe because only the C++ implementation uses the raw pointers, and nothing else changes their lifetime.
        unsafe self.init(
            invoke: { context, arguments, result in
                // A C function pointer can't capture generic parameters, hence the non-generic base class.
                unsafe Unmanaged<SwiftFunctionBoxBase>.fromOpaque(context).takeUnretainedValue()
                    .call(arguments: arguments, result: result)
            },
            destroy: { context in
                unsafe Unmanaged<AnyObject>.fromOpaque(context).release()
            },
            context: unsafe Unmanaged.passRetained(box).toOpaque()
        )
    }

    /// Creates a function of no arguments from a Swift closure.
    ///
    /// - Parameters:
    ///   - isolation: The actor the closure must be called on, or `nil` if it may be called anywhere.
    ///   - resultSlot: `SwiftSignature.ResultSlot`.
    ///   - body: The Swift closure to use.
    @usableFromInline
    init<ResultSlot: CxxResultSlot>(
        isolation: (any Actor)?,
        resultSlot: ResultSlot.Type,
        body: @escaping () -> ResultSlot.Result
    ) {
        self.init(box: SwiftFunctionBox0<ResultSlot>(isolation: isolation, body))
    }

    /// Creates a function of one argument from a Swift closure.
    ///
    /// - Parameters:
    ///   - isolation: The actor the closure must be called on, or `nil` if it may be called anywhere.
    ///   - slot0: `SwiftSignature.Slot0`.
    ///   - resultSlot: `SwiftSignature.ResultSlot`.
    ///   - body: The Swift closure to use.
    @usableFromInline
    init<Slot0: CxxArgumentSlot, ResultSlot: CxxResultSlot>(
        isolation: (any Actor)?,
        slot0: Slot0.Type,
        resultSlot: ResultSlot.Type,
        body: @escaping (consuming Slot0.Argument) -> ResultSlot.Result
    ) {
        self.init(box: SwiftFunctionBox1<Slot0, ResultSlot>(isolation: isolation, body))
    }

    /// Creates a function of two arguments from a Swift closure.
    ///
    /// - Parameters:
    ///   - isolation: The actor the closure must be called on, or `nil` if it may be called anywhere.
    ///   - slot0: `SwiftSignature.Slot0`.
    ///   - slot1: `SwiftSignature.Slot1`.
    ///   - resultSlot: `SwiftSignature.ResultSlot`.
    ///   - body: The Swift closure to use.
    @usableFromInline
    init<Slot0: CxxArgumentSlot, Slot1: CxxArgumentSlot, ResultSlot: CxxResultSlot>(
        isolation: (any Actor)?,
        slot0: Slot0.Type,
        slot1: Slot1.Type,
        resultSlot: ResultSlot.Type,
        body: @escaping (consuming Slot0.Argument, consuming Slot1.Argument) -> ResultSlot.Result
    ) {
        self.init(box: SwiftFunctionBox2<Slot0, Slot1, ResultSlot>(isolation: isolation, body))
    }
}

// Emitted into clients, calling the initializers above, because Swift 6.4 leaves some such symbols out of
// JavaScriptCore's TBD (see WTFCompletionHandler+Extras.swift).
//
// `init(isolation:_:)` requires an actor, so code that isn't isolated to one has to use `sendable(_:)`. That leaves no
// way to make a function whose closure is neither `@Sendable` nor checked when it is called.
//
// Each requires its slots' `ImportCheck` to be `BitwiseCopyable`, because Swift checks that where a function is made.

extension CxxFunction
where
    Self: ~Copyable, SwiftSignature.Slot0 == WTF.SwiftNoArgument,
    SwiftSignature.ResultSlot: CxxResultSlot, SwiftSignature.ResultSlot.ImportCheck: BitwiseCopyable
{
    /// Creates a `WTF::Function` type from a Swift closure that runs on the current actor.
    ///
    /// - Parameters:
    ///   - isolation: The current actor.
    ///   - body: The Swift closure to use.
    @safe
    @export(implementation)
    public init(isolation: isolated any Actor = #isolation, _ body: @escaping () -> SwiftSignature.ResultSlot.Result) {
        self.init(isolation: isolation, resultSlot: SwiftSignature.ResultSlot.self, body: body)
    }

    /// Creates a `WTF::Function` type from a Swift closure that may run on any thread.
    ///
    /// - Parameter body: The Swift closure to use.
    /// - Returns: The function.
    @safe
    @export(implementation)
    public static func sendable(_ body: @escaping @Sendable () -> SwiftSignature.ResultSlot.Result) -> Self {
        Self(isolation: nil, resultSlot: SwiftSignature.ResultSlot.self, body: body)
    }
}

extension CxxFunction
where
    Self: ~Copyable, SwiftSignature.Slot1 == WTF.SwiftNoArgument,
    SwiftSignature.Slot0: CxxArgumentSlot, SwiftSignature.Slot0.ImportCheck: BitwiseCopyable,
    SwiftSignature.ResultSlot: CxxResultSlot, SwiftSignature.ResultSlot.ImportCheck: BitwiseCopyable
{
    /// Creates a `WTF::Function` type from a Swift closure that runs on the current actor.
    ///
    /// - Parameters:
    ///   - isolation: The current actor.
    ///   - body: The Swift closure to use.
    @safe
    @export(implementation)
    public init(
        isolation: isolated any Actor = #isolation,
        _ body: @escaping (consuming SwiftSignature.Slot0.Argument) -> SwiftSignature.ResultSlot.Result
    ) {
        self.init(
            isolation: isolation,
            slot0: SwiftSignature.Slot0.self,
            resultSlot: SwiftSignature.ResultSlot.self,
            body: body
        )
    }

    /// Creates a `WTF::Function` type from a Swift closure that may run on any thread.
    ///
    /// - Parameter body: The Swift closure to use.
    /// - Returns: The function.
    @safe
    @export(implementation)
    public static func sendable(
        _ body: @escaping @Sendable (consuming SwiftSignature.Slot0.Argument) -> SwiftSignature.ResultSlot.Result
    ) -> Self {
        Self(isolation: nil, slot0: SwiftSignature.Slot0.self, resultSlot: SwiftSignature.ResultSlot.self, body: body)
    }
}

extension CxxFunction
where
    Self: ~Copyable,
    SwiftSignature.Slot0: CxxArgumentSlot, SwiftSignature.Slot0.ImportCheck: BitwiseCopyable,
    SwiftSignature.Slot1: CxxArgumentSlot, SwiftSignature.Slot1.ImportCheck: BitwiseCopyable,
    SwiftSignature.ResultSlot: CxxResultSlot, SwiftSignature.ResultSlot.ImportCheck: BitwiseCopyable
{
    /// Creates a `WTF::Function` type from a Swift closure that runs on the current actor.
    ///
    /// - Parameters:
    ///   - isolation: The current actor.
    ///   - body: The Swift closure to use.
    @safe
    @export(implementation)
    public init(
        isolation: isolated any Actor = #isolation,
        _ body:
            @escaping (
                consuming SwiftSignature.Slot0.Argument, consuming SwiftSignature.Slot1.Argument
            ) -> SwiftSignature.ResultSlot.Result
    ) {
        self.init(
            isolation: isolation,
            slot0: SwiftSignature.Slot0.self,
            slot1: SwiftSignature.Slot1.self,
            resultSlot: SwiftSignature.ResultSlot.self,
            body: body
        )
    }

    /// Creates a `WTF::Function` type from a Swift closure that may run on any thread.
    ///
    /// - Parameter body: The Swift closure to use.
    /// - Returns: The function.
    @safe
    @export(implementation)
    public static func sendable(
        _ body:
            @escaping @Sendable (
                consuming SwiftSignature.Slot0.Argument, consuming SwiftSignature.Slot1.Argument
            ) -> SwiftSignature.ResultSlot.Result
    ) -> Self {
        Self(
            isolation: nil,
            slot0: SwiftSignature.Slot0.self,
            slot1: SwiftSignature.Slot1.self,
            resultSlot: SwiftSignature.ResultSlot.self,
            body: body
        )
    }
}

private class SwiftFunctionBoxBase {
    private let isolation: (any Actor)?

    init(isolation: (any Actor)?) {
        self.isolation = isolation
    }

    func call(arguments: UnsafePointer<UnsafeMutableRawPointer>, result: UnsafeMutableRawPointer?) {
        preconditionFailure("Subclasses must override call(arguments:result:)")
    }

    final func checkIsolation() {
        isolation?.preconditionIsolated("A function must be invoked on the actor it was created on")
    }
}

// One box for each number of arguments, since each slot hands its own argument over, whatever kind it is.
//
// Safety, for every `call(arguments:result:)`: C++ passes the address of each argument, in order, and of where the
// result's slot puts the result. They are valid until `invoke` returns, and nothing here keeps them.

private final class SwiftFunctionBox0<ResultSlot: CxxResultSlot>: SwiftFunctionBoxBase {
    private let body: () -> ResultSlot.Result

    init(isolation: (any Actor)?, _ body: @escaping () -> ResultSlot.Result) {
        self.body = body
        super.init(isolation: isolation)
    }

    override func call(arguments: UnsafePointer<UnsafeMutableRawPointer>, result: UnsafeMutableRawPointer?) {
        checkIsolation()
        unsafe ResultSlot(result).put(body())
    }
}

private final class SwiftFunctionBox1<Slot0: CxxArgumentSlot, ResultSlot: CxxResultSlot>: SwiftFunctionBoxBase {
    private let body: (consuming Slot0.Argument) -> ResultSlot.Result

    init(isolation: (any Actor)?, _ body: @escaping (consuming Slot0.Argument) -> ResultSlot.Result) {
        self.body = body
        super.init(isolation: isolation)
    }

    override func call(arguments: UnsafePointer<UnsafeMutableRawPointer>, result: UnsafeMutableRawPointer?) {
        checkIsolation()
        unsafe ResultSlot(result).put(body(Slot0(arguments[0]).take()))
    }
}

private final class SwiftFunctionBox2<Slot0: CxxArgumentSlot, Slot1: CxxArgumentSlot, ResultSlot: CxxResultSlot>:
    SwiftFunctionBoxBase
{
    private let body: (consuming Slot0.Argument, consuming Slot1.Argument) -> ResultSlot.Result

    init(
        isolation: (any Actor)?,
        _ body: @escaping (consuming Slot0.Argument, consuming Slot1.Argument) -> ResultSlot.Result
    ) {
        self.body = body
        super.init(isolation: isolation)
    }

    override func call(arguments: UnsafePointer<UnsafeMutableRawPointer>, result: UnsafeMutableRawPointer?) {
        checkIsolation()
        unsafe ResultSlot(result).put(body(Slot0(arguments[0]).take(), Slot1(arguments[1]).take()))
    }
}
