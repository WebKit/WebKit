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
    /// A JavaScript exception thrown by evaluated code or a host function.
    public struct Exception: Error, CustomStringConvertible {
        /// A string representation of the exception.
        public let description: String

        /// The value JS threw, when the exception came from JS.
        ///
        /// Rethrowing the exception into JS throws this same value, so JS sees the identity it
        /// threw, including values that are not `Error`s. Boxed because an `Error` must be
        /// copyable.
        public let thrownValue: ValueBox?

        /// Creates an exception with `description` as its `Error` message when thrown into JS.
        public init(_ description: String) {
            self.description = description
            self.thrownValue = nil
        }

        init(_ value: JSValueRef, in context: JSContextRef) {
            let value = unsafe ValueRef(ref: value)
            self.description = unsafe value.toString(in: context)
            self.thrownValue = unsafe ValueBox(value, in: context)
        }

        func makeValue(in context: JSContextRef) -> JSValueRef {
            if let thrownValue {
                return unsafe thrownValue.raw
            }
            return unsafe makeErrorValue(description, in: context)
        }
    }
}

#endif // compiler(>=6.4)
