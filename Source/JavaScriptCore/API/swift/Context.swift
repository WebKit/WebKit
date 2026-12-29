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
    // FIXME: Consider a way to use one context's value in another context of the same VM without boxing
    // it, for embedders whose contexts call into each other synchronously. For example:
    //
    //     public func bridge<R: Sendable>(_ value: borrowing ValueRef, to target: Context,
    //         _ body: (isolated Context, borrowing ValueRef) throws -> R) rethrows -> R
    //
    // would check that `target` belongs to the same VM, and run `body` in `target.assumeIsolated`,
    // which succeeds because both contexts run on the VM's executor.

    /// A context: a JS realm, with its own `globalThis`, in one `VirtualMachine`.
    ///
    /// A context is an actor that runs on its VM's executor, so its members, and the API that takes an
    /// `isolated Context`, are checked for isolation at compile time. Code isolated to one context can't
    /// use another context's values directly; a value moves between contexts of the same VM through a
    /// `ValueBox`. Moving JS values between different VMs is not supported.
    @safe
    public actor Context {
        /// The virtual machine that owns this context's heap and executor.
        public nonisolated let vm: VirtualMachine
        nonisolated(unsafe) let ref: JSGlobalContextRef

        /// The serial executor of this context's virtual machine.
        public nonisolated var unownedExecutor: UnownedSerialExecutor {
            unsafe vm.executor.asUnownedSerialExecutor()
        }

        /// Creates a context in `vm`, or in a new VM of its own.
        public init(vm: VirtualMachine = VirtualMachine()) {
            unsafe self.init(adopting: JSGlobalContextCreateInGroup(vm.executor.group, nil), vm: vm)
        }

        init(adopting ref: JSGlobalContextRef, vm: VirtualMachine) {
            unsafe self.ref = ref
            self.vm = vm
        }

        init(retaining ref: JSGlobalContextRef, vm: VirtualMachine) {
            unsafe self.init(adopting: JSGlobalContextRetain(ref), vm: vm)
        }

        deinit {
            unsafe JSGlobalContextRelease(ref)
        }

        @usableFromInline
        @_lifetime(immortal)
        func wrap(_ ref: JSValueRef) -> ValueRef {
            unsafe ValueRef(ref: ref)
        }

        /// This context's global object (`globalThis`).
        @available(*, noasync)
        @inlinable
        public var globalThis: ValueRef {
            yielding borrow {
                let global = unsafe globalObjectRef()
                yield unsafe wrap(global)
                unsafe keepAlive(global)
            }
        }

        @usableFromInline
        func globalObjectRef() -> JSValueRef {
            // swift-format-ignore: NeverForceUnwrap
            unsafe JSContextGetGlobalObject(ref)!
        }

        /// Evaluates `source` as a JavaScript script in this context.
        @_spi(Experimental)
        @available(*, noasync)
        @inlinable
        public subscript(evaluate source: String) -> Completion {
            yielding borrow {
                let completion = evaluateScript(source)
                yield completion
                unsafe keepAlive(completion.ref)
            }
        }

        @_spi(Experimental)
        @usableFromInline
        @_lifetime(immortal)
        func evaluateScript(_ source: String) -> Completion {
            let (result, isException) = unsafe evaluateScriptC(source, in: ref)
            return unsafe Completion(result, isException: isException, context: ref)
        }

        /// Accesses the property named `name` on this context's global object.
        @available(*, noasync)
        @inlinable
        public subscript(_ name: String) -> ValueRef {
            yielding borrow {
                let value = unsafe globalPropertyRef(name)
                yield unsafe wrap(value)
                unsafe keepAlive(value)
            }
            set {
                unsafe setGlobalProperty(name, to: newValue.ref)
            }
        }

        @usableFromInline
        func globalPropertyRef(_ name: String) -> JSValueRef {
            unsafe globalPropertyValue(name, in: ref)
        }

        @usableFromInline
        func setGlobalProperty(_ name: String, to value: JSValueRef) {
            unsafe setGlobalPropertyValue(name, to: value, in: ref)
        }
    }
}

// Constructors
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC.Context {
    /// The JavaScript `undefined` value.
    @available(*, noasync)
    @inlinable
    public var undefined: JSC.ValueRef {
        yielding borrow {
            let undefined = unsafe undefinedRef()
            yield unsafe wrap(undefined)
            unsafe keepAlive(undefined)
        }
    }

    @usableFromInline
    func undefinedRef() -> JSValueRef {
        // swift-format-ignore: NeverForceUnwrap
        unsafe JSValueMakeUndefined(ref)!
    }

    /// Creates a JavaScript number value from `number`.
    @available(*, noasync)
    @inlinable
    public subscript(makeNumber number: Double) -> JSC.ValueRef {
        yielding borrow {
            let value = unsafe numberRef(number)
            yield unsafe wrap(value)
            unsafe keepAlive(value)
        }
    }

    @usableFromInline
    func numberRef(_ number: Double) -> JSValueRef {
        // swift-format-ignore: NeverForceUnwrap
        unsafe JSValueMakeNumber(ref, number)!
    }

    /// Creates a JavaScript `Error` object with `text` as its message.
    @available(*, noasync)
    @inlinable
    public subscript(makeError text: String) -> JSC.ValueRef {
        yielding borrow {
            let error = unsafe errorRef(text)
            yield unsafe wrap(error)
            unsafe keepAlive(error)
        }
    }

    @usableFromInline
    func errorRef(_ text: String) -> JSValueRef {
        unsafe makeErrorValue(text, in: ref)
    }
}

@_spi(Testing)
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC.Context {
    /// The underlying `JSGlobalContextRef`.
    public nonisolated var unsafeRef: JSGlobalContextRef { unsafe ref }
}

#endif // compiler(>=6.4)
