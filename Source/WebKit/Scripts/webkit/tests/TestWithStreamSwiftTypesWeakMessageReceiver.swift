//
// Copyright (C) 2021-2023 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1.  Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
// 2.  Redistributions in binary form must reproduce the above copyright
// notice, this list of conditions and the following disclaimer in the
// documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//

import WebKit_Internal

// Safety: target is only written in init, and weak loads are atomic in the Swift runtime
@_expose(Cxx)
final class TestWithStreamSwiftTypesWeakWeakRef: @unchecked Sendable {
    private weak var target: TestWithStreamSwiftTypesWeak?
    init(target: TestWithStreamSwiftTypesWeak) {
        self.target = target
    }

    @used
    func getMessageTarget() -> TestWithStreamSwiftTypesWeak? {
        target
    }

    @used
    func dispatchCompute(
        connection: sending IPC.StreamServerConnection,
        decoder: inout IPC.SwiftDecoder,
        replyEncoder: sending IPC.SwiftReplyEncoder
    ) -> Bool {
        let values: [UInt64]
        do {
            values = try IPCCoding.Vector<UInt64>.decode(from: &decoder)
        } catch {
            return false
        }
        guard let target else {
            return true
        }
        target.assumeIsolated { target in
            Self.runCompute(
                target,
                connection: connection,
                values: values,
                replyEncoder: replyEncoder
            )
        }
        return true
    }

    private static func runCompute(
        _ target: isolated TestWithStreamSwiftTypesWeak,
        connection: IPC.StreamServerConnection,
        values: [UInt64],
        replyEncoder: IPC.SwiftReplyEncoder
    ) {
        do {
            let reply = try mayThrowInvalidMessage(
                target.compute(
                    connection: connection,
                    values: values
                )
            )
            UInt64.encode(reply, to: replyEncoder)
            replyEncoder.send()
        } catch {
            markMessageInvalid(error, on: connection)
            replyEncoder.cancel()
        }
    }

    @used
    func dispatchSendValue(
        connection: sending IPC.StreamServerConnection,
        decoder: inout IPC.SwiftDecoder
    ) -> Bool {
        let value: UInt32
        do {
            value = try UInt32.decode(from: &decoder)
        } catch {
            return false
        }
        guard let target else {
            return true
        }
        target.assumeIsolated { target in
            Self.runSendValue(
                target,
                connection: connection,
                value: value
            )
        }
        return true
    }

    private static func runSendValue(
        _ target: isolated TestWithStreamSwiftTypesWeak,
        connection: IPC.StreamServerConnection,
        value: UInt32
    ) {
        do {
            try mayThrowInvalidMessage(
                target.sendValue(
                    connection: connection,
                    value: value
                )
            )
        } catch {
            markMessageInvalid(error, on: connection)
        }
    }
}

extension WebKit.TestWithStreamSwiftTypesWeakMessageForwarder {
    static func create(target: TestWithStreamSwiftTypesWeak) -> RefTestWithStreamSwiftTypesWeakMessageForwarder {
        let weakRefContainer = TestWithStreamSwiftTypesWeakWeakRef(target: target)
        // Safety: we're creating a pointer which will immediately be stored in a
        // proper ref-counted reference on the C++ side before this call returns.
        // Workaround for rdar://163107752.
        return unsafe WebKit.TestWithStreamSwiftTypesWeakMessageForwarder.createFromWeak(
            OpaquePointer(
                Unmanaged.passRetained(weakRefContainer).toOpaque()
            )
        )
    }
}
