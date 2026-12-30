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

#if compiler(>=6.5)
#if ENABLE_SWIFT_IPC
#if ENABLE_IPC_TESTING_API

actor SwiftIPCWorkQueueTester<Transport: IPCConnectionTransport>: IPCActorReceiver {
    // As in SwiftIPCTester.
    static var recordedValueLimit: Int { 1024 }
    static var waitingHandlerLimit: Int { 16 }

    nonisolated let queue: IPCWorkQueue<Transport.WorkQueue>
    private var recorded: [UInt32] = []
    private var waitingHandlerCount = 0

    init(queue: IPCWorkQueue<Transport.WorkQueue>) {
        self.queue = queue
    }

    func echo(_ value: UInt32) -> UInt32 {
        value
    }

    // So that a generated dispatch has an async handler that takes the connection.
    func echoLater(_: IPCConnection<Transport>, _ value: UInt32) async -> UInt32 {
        await Task.yield()
        return value
    }

    func echoSync(_ value: UInt32) -> UInt32 {
        value
    }

    func record(_ value: UInt32) throws(IPCHandlerError) {
        try checkMessage("Record would keep more values than the tester's limit") { recorded.count < Self.recordedValueLimit }
        recorded.append(value)
    }

    func takeRecorded() -> [UInt32] {
        defer { recorded.removeAll() }
        return recorded
    }

    func failCheck(_ value: UInt32) throws(IPCHandlerError) {
        try checkMessage("FailCheck always fails its check") { false }
    }

    func failCheckLater(_ value: UInt32) async throws(IPCHandlerError) -> UInt32 {
        await Task.yield()
        try checkMessage("FailCheckLater always fails its check") { false }
        return value
    }

    func waitUntilCancelled() async throws(IPCHandlerError) -> Bool {
        try checkMessage("WaitUntilCancelled would park more handlers than the tester's limit") {
            waitingHandlerCount < Self.waitingHandlerLimit
        }
        waitingHandlerCount += 1
        defer { waitingHandlerCount -= 1 }
        // Only cancellation ends the sleep early; the error it throws says nothing the check below does not.
        try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
        return Task.isCancelled
    }

    func gated() -> Bool {
        true
    }

    func shiftPoint(_ point: IPCTypes.SwiftIPCTestPoint) -> IPCTypes.SwiftIPCTestPoint {
        var shifted = point
        // Wraps, because fuzzers reach this receiver through the IPC testing API.
        shifted.x &+= 1
        return shifted
    }
}

#endif
#endif
#endif
