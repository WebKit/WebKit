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

import WebKit_Internal

/// A Swift tester registered for IPCTester, which creates this and drops it to remove the tester.
@_expose(Cxx)
final class SwiftIPCTesterRegistration {
    // Invalidated when dropped, so once: the tester's waiting handlers are cancelled, and each still ends its reply.
    private let registration: IPCReceiverRegistration<IPCCxxConnection>

    @used
    init(connection: IPC.SwiftIPCConnectionHandle, destinationID: UInt64, onWorkQueue: Bool) {
        let connection = IPCConnection(connection)
        // IPCTester's handlers run on the main thread, and assumeIsolated traps if this one did not.
        registration = MainActor.assumeIsolated {
            if onWorkQueue {
                let tester = SwiftIPCWorkQueueTester<IPCCxxConnection>(queue: IPCWorkQueue(name: "SwiftIPCWorkQueueTester"))
                return connection.addReceiver(tester, destination: destinationID)
            }
            return connection.addReceiver(SwiftIPCTester(), destination: destinationID)
        }
    }
}

#endif
#endif
#endif
