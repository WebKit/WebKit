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
#if hasFeature(Embedded)
import _Concurrency
#endif
#endif

#if ENABLE_SWIFT_TEST_CONDITION
// Safety: target is only written in init, assumeIsolated asserts the main thread, and weak loads are atomic in the Swift runtime
@_expose(Cxx)
final class TestWithSwiftConditionallyAndEnabledByWeakRef: @unchecked Sendable {
    private weak var target: TestWithSwiftConditionallyAndEnabledBy?
    init(target: TestWithSwiftConditionallyAndEnabledBy) {
        self.target = target
    }

    @used
#if hasFeature(Embedded)
    @_expose(!Cxx)
#endif
    func getMessageTarget() -> TestWithSwiftConditionallyAndEnabledBy? {
        target
    }
#if hasFeature(Embedded)

    // Safety: the reference is passed retained, and the generated C++ adopts it at once with makeRetained.
    @used
    func getRetainedMessageTarget() -> UnsafeMutableRawPointer? {
        unsafe target.map { unsafe Unmanaged.passRetained($0).toOpaque() }
    }
#endif

    @used
    func dispatchTestAsyncMessage(
        connection: sending IPC.Connection,
        param: sending UInt32,
        completionHandler: sending CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestAsyncMessageCompletionHandler
    ) {
        MainActor.assumeIsolated {
            guard let target else {
                return
            }
            Task.immediateOnMainActor {
                await TestAsyncMessageInvocation(
                    target: target,
                    connection: connection,
                    param: param,
                    completionHandler: completionHandler
                )
                .run()
            }
        }
    }

    private final class TestAsyncMessageInvocation {
        private let target: TestWithSwiftConditionallyAndEnabledBy
        private let connection: IPC.Connection
        private let param: UInt32
        private let completionHandler: CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestAsyncMessageCompletionHandler

        init(
            target: TestWithSwiftConditionallyAndEnabledBy,
            connection: IPC.Connection,
            param: UInt32,
            completionHandler: CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestAsyncMessageCompletionHandler
        ) {
            self.target = target
            self.connection = connection
            self.param = param
            self.completionHandler = completionHandler
        }

        @MainActor
        func run() async {
            do {
                let reply = try await mayThrowInvalidMessage(
                    target.testAsyncMessage(
                        connection: connection,
                        param: param
                    )
                )
                CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.complete(completionHandler, reply)
            } catch {
                markMessageInvalid(error, on: connection)
                CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.completeWithDefaultReply(completionHandler)
            }
        }
    }

    @used
    func dispatchTestSyncMessage(
        connection: sending IPC.Connection,
        param: sending UInt32,
        completionHandler: sending CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestSyncMessageCompletionHandler
    ) {
        MainActor.assumeIsolated {
            guard let target else {
                return
            }
            Task.immediateOnMainActor {
                await TestSyncMessageInvocation(
                    target: target,
                    connection: connection,
                    param: param,
                    completionHandler: completionHandler
                )
                .run()
            }
        }
    }

    private final class TestSyncMessageInvocation {
        private let target: TestWithSwiftConditionallyAndEnabledBy
        private let connection: IPC.Connection
        private let param: UInt32
        private let completionHandler: CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestSyncMessageCompletionHandler

        init(
            target: TestWithSwiftConditionallyAndEnabledBy,
            connection: IPC.Connection,
            param: UInt32,
            completionHandler: CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.TestSyncMessageCompletionHandler
        ) {
            self.target = target
            self.connection = connection
            self.param = param
            self.completionHandler = completionHandler
        }

        @MainActor
        func run() async {
            do {
                let reply = try await mayThrowInvalidMessage(
                    target.testSyncMessage(
                        connection: connection,
                        param: param
                    )
                )
                CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.complete(completionHandler, reply)
            } catch {
                markMessageInvalid(error, on: connection)
                CompletionHandlers.TestWithSwiftConditionallyAndEnabledBy.completeWithDefaultReply(completionHandler)
            }
        }
    }
}

extension WebKit.TestWithSwiftConditionallyAndEnabledByMessageForwarder {
    static func create(target: TestWithSwiftConditionallyAndEnabledBy) -> RefTestWithSwiftConditionallyAndEnabledByMessageForwarder {
        let weakRefContainer = TestWithSwiftConditionallyAndEnabledByWeakRef(target: target)
        // Safety: we're creating a pointer which will immediately be stored in a
        // proper ref-counted reference on the C++ side before this call returns.
        // Workaround for rdar://163107752.
        return unsafe WebKit.TestWithSwiftConditionallyAndEnabledByMessageForwarder.createFromWeak(
            OpaquePointer(
                Unmanaged.passRetained(weakRefContainer).toOpaque()
            )
        )
    }
}
#endif
