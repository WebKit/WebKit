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

#if ENABLE_SWIFT_TEST_CONDITION
import WebKit_Internal
#endif

#if ENABLE_SWIFT_TEST_CONDITION
// Safety: target is an immutable reference to an actor
@_expose(Cxx)
final class TestWithStreamSwiftTypesTargetHolder: @unchecked Sendable {
    private let target: TestWithStreamSwiftTypes
    init(target: TestWithStreamSwiftTypes) {
        self.target = target
    }

    @used
    func getMessageTarget() -> TestWithStreamSwiftTypes? {
        target
    }

    @used
    func dispatchDetect(
        connection: sending IPC.StreamServerConnection,
        decoder: inout IPC.SwiftDecoder,
        replyEncoder: sending IPC.SwiftReplyEncoder
    ) -> Bool {
        let frameID: IPCTypes.FrameIdentifier
        let values: [UInt64]
        do {
            frameID = try IPCTypes.CxxName.WebCore_FrameIdentifier.decode(from: &decoder)
            values = try IPCCoding.Vector<UInt64>.decode(from: &decoder)
        } catch {
            return false
        }
        target.assumeIsolated { target in
            Self.runDetect(
                target,
                connection: connection,
                frameID: frameID,
                values: values,
                replyEncoder: replyEncoder
            )
        }
        return true
    }

    private static func runDetect(
        _ target: isolated TestWithStreamSwiftTypes,
        connection: IPC.StreamServerConnection,
        frameID: IPCTypes.FrameIdentifier,
        values: [UInt64],
        replyEncoder: IPC.SwiftReplyEncoder
    ) {
        do {
            let reply = try mayThrowInvalidMessage(
                target.detect(
                    connection: connection,
                    frameID: frameID,
                    values: values
                )
            )
            IPCCoding.Vector<IPCCoding.WTFString>.encode(reply, to: replyEncoder)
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
        _ target: isolated TestWithStreamSwiftTypes,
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

extension WebKit.TestWithStreamSwiftTypesMessageForwarder {
    static func create(target: TestWithStreamSwiftTypes) -> RefTestWithStreamSwiftTypesMessageForwarder {
        let holder = TestWithStreamSwiftTypesTargetHolder(target: target)
        // Safety: we're creating a pointer which will immediately be stored in a
        // proper ref-counted reference on the C++ side before this call returns.
        // Workaround for rdar://163107752.
        return unsafe WebKit.TestWithStreamSwiftTypesMessageForwarder.createFromHolder(
            OpaquePointer(
                Unmanaged.passRetained(holder).toOpaque()
            )
        )
    }
}
#endif
