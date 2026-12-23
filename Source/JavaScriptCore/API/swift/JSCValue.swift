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
@inlinable
@inline(__always)
func keepAlive(_ ref: JSValueRef) {
    unsafe JSValueKeepAlive(ref)
}

@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC {
    // Frozen because client modules get no diagnostics for escaping a resilient ~Escapable type.
    // Completion is frozen for the same reason. Being frozen would infer BitwiseCopyable, which lets
    // generic code that requires it treat the value as freely transferable between isolation domains.

    /// An unprotected reference to a JS value.
    ///
    /// A `ValueRef` is kept alive only by the GC's conservative scan of the stack of the thread holding
    /// the API lock. References are only handed out by `noasync` yielding accessors, and because
    /// `ValueRef` is `~Escapable` every copy stays within the access that produced it, so it never
    /// reaches an async frame. Use `Value`, or `ValueBox` for shared ownership, to keep a value beyond
    /// its access.
    ///
    /// The accessors stand in for yield-once functions, which Swift does not have yet.
    @safe
    @frozen
    public struct ValueRef: ~Escapable, ~Sendable, ~BitwiseCopyable {
        // FIXME: Figure out whether ValueRef should also store a context so operations on the
        // value don't have to take an `in context:` parameter. Check whether Swift/LLVM GVN
        // aliases the context pointer across values and what the cost is for non-inlined calls.
        @usableFromInline
        let ref: JSValueRef

        @usableFromInline
        @_lifetime(immortal)
        init(ref: JSValueRef) {
            unsafe self.ref = ref
        }

        /// Returns whether this value is JavaScript `undefined`.
        public func isUndefined(in context: isolated Context) -> Bool { unsafe JSValueIsUndefined(context.ref, ref) }
        /// Returns whether this value is a JavaScript object.
        public func isObject(in context: isolated Context) -> Bool { unsafe JSValueIsObject(context.ref, ref) }
        /// Converts this value to a `Double` using JavaScript `ToNumber`.
        public func toNumber(in context: isolated Context) -> Double { unsafe JSValueToNumber(context.ref, ref, nil) }
        /// Converts this value to a `String` using JavaScript `ToString`.
        public func toString(in context: isolated Context) -> String { unsafe toString(in: context.ref) }

        func toString(in context: JSContextRef) -> String {
            unsafe valueToString(ref, in: context)
        }
    }

    /// A protected JS value with a single owner; unprotected when the owner's lifetime ends.
    ///
    /// Read it with `value[in: context]`, from any context of its VM. It must not outlive its
    /// `VirtualMachine`.
    @safe
    public struct Value: ~Copyable {
        let raw: JSValueRef
        let context: JSGlobalContextRef

        /// Protects `ref` in `context` until this value is deinitialized.
        public init(_ ref: ValueRef, in context: isolated Context) {
            unsafe self.raw = unsafe ref.ref
            unsafe self.context = unsafe JSGlobalContextRetain(context.ref)
            unsafe JSValueProtect(self.context, raw)
        }

        deinit {
            unsafe JSValueUnprotect(context, raw)
            unsafe JSGlobalContextRelease(context)
        }

        /// Borrows an unprotected `ValueRef` for this value in `context`.
        @available(*, noasync)
        @inlinable
        public subscript(in context: isolated Context) -> ValueRef {
            yielding borrow {
                let ref = unsafe checkedRef(in: context)
                yield unsafe ValueRef(ref: ref)
                unsafe keepAlive(ref)
            }
        }

        @usableFromInline
        func checkedRef(in context: isolated Context) -> JSValueRef {
            unsafe precondition(
                JSContextGetGroup(self.context) == context.vm.executor.group,
                "The value belongs to a different JSC.VirtualMachine"
            )
            return unsafe raw
        }
    }

    /// A protected JS value that can have several owners and can be sent anywhere; unprotected when
    /// the last owner releases it.
    ///
    /// Read it with `box[in: context]`, from any context of its VM, which is how a value moves
    /// between contexts. It must not outlive its `VirtualMachine`.
    @safe
    public final class ValueBox: @unchecked Sendable {
        let raw: JSValueRef
        let context: JSGlobalContextRef

        /// Protects `ref` in `context` until the last reference to this box is released.
        public convenience init(_ ref: ValueRef, in context: isolated Context) {
            unsafe self.init(ref, in: context.ref)
        }

        init(_ ref: ValueRef, in context: JSContextRef) {
            unsafe self.raw = unsafe ref.ref
            unsafe self.context = unsafe JSGlobalContextRetain(JSContextGetGlobalContext(context))
            unsafe JSValueProtect(self.context, raw)
        }

        /// Moves a single-owner `Value` into a reference-counted box.
        public init(_ value: consuming Value) {
            unsafe self.raw = unsafe value.raw
            unsafe self.context = unsafe JSGlobalContextRetain(value.context)
            unsafe JSValueProtect(context, raw)
        }

        deinit {
            unsafe JSValueUnprotect(context, raw)
            unsafe JSGlobalContextRelease(context)
        }

        /// Borrows an unprotected `ValueRef` for this box's value in `context`.
        @available(*, noasync)
        @inlinable
        public subscript(in context: isolated Context) -> ValueRef {
            yielding borrow {
                let ref = unsafe checkedRef(in: context)
                yield unsafe ValueRef(ref: ref)
                unsafe keepAlive(ref)
            }
        }

        @usableFromInline
        func checkedRef(in context: isolated Context) -> JSValueRef {
            unsafe precondition(
                JSContextGetGroup(self.context) == context.vm.executor.group,
                "The value belongs to a different JSC.VirtualMachine"
            )
            return unsafe raw
        }
    }
}

@_spi(Testing)
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC.ValueRef {
    /// The underlying `JSValueRef`.
    public var unsafeRef: JSValueRef { unsafe ref }
}

#endif // compiler(>=6.4)
