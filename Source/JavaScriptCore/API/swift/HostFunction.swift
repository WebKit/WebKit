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

/// The body of a host function.
///
/// It is isolated to the context the function was created in, which is where it should create
/// objects, as a JS function does in its own realm.
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
public typealias JSHostFunction = (isolated JSC.Context, borrowing JSC.Call, inout JSC.ReturnValue) throws(JSC.Exception) -> Void

@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC {
    /// The arguments of a call between Swift and JS: either the ones JS passed to a host function,
    /// or ones appended to pass to JS.
    ///
    /// A list cannot outlive the values in it.
    @safe
    public struct ArgumentList: ~Copyable, ~Escapable {
        // Nil while the list views the arguments of a host call, which JSC owns.
        private var storage: UnsafeMutableBufferPointer<JSValueRef?>?
        private(set) var values: UnsafeBufferPointer<JSValueRef?>

        /// Creates an empty argument list.
        @_lifetime(immortal)
        public init() {
            unsafe storage = nil
            unsafe values = UnsafeBufferPointer(start: nil, count: 0)
        }

        @_lifetime(immortal)
        init(borrowing values: UnsafeBufferPointer<JSValueRef?>) {
            unsafe storage = nil
            unsafe self.values = values
        }

        deinit {
            unsafe storage?.deallocate()
        }

        /// The number of arguments in the list.
        public var count: Int { unsafe values.count }

        /// Accesses the argument at `index`.
        public subscript(_ index: Int) -> ValueRef {
            @_lifetime(copy self)
            get {
                // swift-format-ignore: NeverForceUnwrap
                unsafe _overrideLifetime(ValueRef(ref: values[index]!), copying: self)
            }
        }

        /// Appends `value` to the end of the argument list.
        @_lifetime(self: copy self, copy value)
        public mutating func append(_ value: ValueRef) {
            let count = unsafe values.count
            let buffer: UnsafeMutableBufferPointer<JSValueRef?>
            if let existing = unsafe storage, count < existing.count {
                unsafe buffer = existing
            } else {
                let grown = UnsafeMutableBufferPointer<JSValueRef?>.allocate(capacity: Swift.max(4, count * 2))
                _ = unsafe grown.initialize(fromContentsOf: values)
                unsafe storage?.deallocate()
                unsafe storage = grown
                unsafe buffer = grown
            }
            unsafe buffer[count] = value.ref
            unsafe values = UnsafeBufferPointer(rebasing: buffer[...count])
        }
    }

    /// Where a host function puts its result.
    ///
    /// A closure cannot return a `ValueRef`, because the value would outlive the access that
    /// produced it; the slot instead holds the reference in the host call's frame until the call
    /// returns to JS. Left unset, the result is undefined.
    @safe
    public struct ReturnValue: ~Copyable, ~Escapable {
        @usableFromInline
        var ref: JSValueRef?

        @_lifetime(immortal)
        init() {
            unsafe ref = nil
        }

        /// Sets the return value of the host call to `value`.
        public mutating func set(_ value: ValueRef) {
            unsafe ref = unsafe value.ref
        }
    }

    /// A call of a synchronous host function.
    ///
    /// Only valid for the duration of the call.
    @safe
    public struct Call: ~Copyable, ~Escapable {
        /// The arguments passed to this call.
        public let arguments: ArgumentList
        let argumentsContext: JSContextRef

        @_lifetime(copy arguments)
        init(arguments: consuming ArgumentList, argumentsContext: JSContextRef) {
            self.arguments = arguments
            unsafe self.argumentsContext = argumentsContext
        }

        /// The argument at `index`, or undefined when there are fewer arguments.
        public subscript(_ index: Int) -> ValueRef {
            @_lifetime(copy self)
            get {
                if index < arguments.count {
                    return arguments[index]
                }
                return unsafe _overrideLifetime(ValueRef(ref: JSValueMakeUndefined(argumentsContext)), copying: self)
            }
        }
    }
}

@safe
private struct UncheckedValueRef: @unchecked Sendable {
    let ref: JSValueRef?
}

// Lets a host call cross into `assumeIsolated`, which runs synchronously on the calling thread.
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
@safe
private struct UncheckedHostCall: @unchecked Sendable {
    let body: JSHostFunction
    let functionContext: JSGlobalContextRef
    let argumentsContext: JSContextRef
    let values: UnsafeBufferPointer<JSValueRef?>
}

// Host functions go through the Objective-C API because importing Cxx.JSClassRef pulls in
// transitive C++ foreign reference types without reachable definitions.
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
private func makeFunctionObject(
    in context: JSContextRef,
    _ call: @escaping (JSContextRef, UnsafeBufferPointer<JSValueRef?>) throws(JSC.Exception) -> JSValueRef
) -> JSObjectRef {
    let block: @convention(block) () -> JSValue? = {
        // swift-format-ignore: NeverForceUnwrap
        let context = JSContext.current()!
        let arguments = JSContext.currentArguments() as? [JSValue] ?? []
        let refs: [JSValueRef?] = unsafe arguments.map { unsafe $0.jsValueRef }
        do throws(JSC.Exception) {
            let result = try refs.withUnsafeBufferPointer { values throws(JSC.Exception) in
                try unsafe call(context.jsGlobalContextRef, values)
            }
            return unsafe JSValue(jsValueRef: result, in: context)
        } catch {
            context.exception = unsafe JSValue(jsValueRef: error.makeValue(in: context.jsGlobalContextRef), in: context)
            return nil
        }
    }
    let objcContext = unsafe JSContext(jsGlobalContextRef: JSContextGetGlobalContext(context))
    return unsafe JSValue(object: unsafeBitCast(block, to: AnyObject.self), in: objcContext).jsValueRef
}

@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC.Context {
    /// A JS function, created in this context, that calls `body` synchronously.
    ///
    /// JS may call it from any thread holding the API lock, such as through the C or Objective-C
    /// API, and `body` is still isolated to this context because isolation is checked against the
    /// lock.
    @available(*, noasync)
    @inlinable
    public subscript(function body: @escaping JSHostFunction) -> JSC.ValueRef {
        yielding borrow {
            let function = unsafe hostFunctionRef(body)
            yield unsafe wrap(function)
            unsafe keepAlive(function)
        }
    }

    @usableFromInline
    func hostFunctionRef(_ body: @escaping JSHostFunction) -> JSValueRef {
        unsafe makeHostFunctionObject(body)
    }

    // The function captures the raw context, not this object, and the VM weakly: the context's heap
    // owns the function, so a strong capture of either would keep it alive until a GC freed the
    // function.
    private nonisolated func makeHostFunctionObject(_ body: @escaping JSHostFunction) -> JSObjectRef {
        let functionContext = unsafe ref
        return unsafe makeFunctionObject(in: ref) { [weak vm] argumentsContext, values throws(JSC.Exception) in
            guard let vm else {
                fatalError("A host function was called after its JSC.VirtualMachine was freed")
            }
            let call = unsafe UncheckedHostCall(
                body: body,
                functionContext: functionContext,
                argumentsContext: argumentsContext,
                values: values
            )
            let context = unsafe JSC.Context(retaining: call.functionContext, vm: vm)
            let outcome: Result<UncheckedValueRef, JSC.Exception> = context.assumeIsolated { context in
                let hostCall = unsafe JSC.Call(
                    arguments: JSC.ArgumentList(borrowing: call.values),
                    argumentsContext: call.argumentsContext
                )
                var result = JSC.ReturnValue()
                do throws(JSC.Exception) {
                    try call.body(context, hostCall, &result)
                } catch {
                    return .failure(error)
                }
                return .success(unsafe UncheckedValueRef(ref: result.ref ?? JSValueMakeUndefined(call.argumentsContext)))
            }
            // swift-format-ignore: NeverForceUnwrap
            return try unsafe outcome.get().ref!
        }
    }
}

#endif // compiler(>=6.4)
