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

// FIXME: Remove this struct when yielding accessors support throwing.
@_spi(Experimental)
@available(TBA, watchOSAndOpenSourceTBA, tvOSAndOpenSourceTBA, *)
extension JSC {
    /// The value JS code produced, or the exception it threw.
    ///
    /// Yielding accessors cannot throw, so accessors that run JS yield a `Completion` and `get()` throws instead.
    @safe
    @frozen
    public struct Completion: ~Escapable, ~BitwiseCopyable {
        @usableFromInline
        let ref: JSValueRef
        @usableFromInline
        let isException: Bool
        @usableFromInline
        let context: JSContextRef

        @_lifetime(immortal)
        init(_ ref: JSValueRef, isException: Bool, context: JSContextRef) {
            unsafe self.ref = ref
            self.isException = isException
            unsafe self.context = context
        }

        /// Creates a normal completion carrying `value`.
        @_lifetime(copy value)
        public init(returning value: borrowing ValueRef, in context: Context) {
            unsafe ref = value.ref
            isException = false
            unsafe self.context = context.ref
        }

        /// Creates an abrupt completion carrying `exception`.
        @_lifetime(borrow exception)
        public init(throwing exception: borrowing Exception, in context: Context) {
            unsafe ref = exception.makeValue(in: context.ref)
            isException = true
            unsafe self.context = context.ref
        }

        /// Returns the produced value, or throws the JS exception.
        @_lifetime(copy self)
        public func get() throws(Exception) -> ValueRef {
            if isException {
                throw unsafe Exception(ref, in: context)
            }
            return unsafe ValueRef(ref: ref)
        }
    }
}

#endif // compiler(>=6.4)
