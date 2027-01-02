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

#if compiler(>=6.5)
#if ENABLE_TEST_FEATURE

extension TestWithSwiftIPCEnabledBy {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 28) }

    func didReceive(_ message: inout IPCIncomingMessage<Transport>) {
        guard message.isEnabled(.testReceiverFeatureEnabled) && message.isEnabled(.testOtherFeatureEnabled) else {
            return message.disabledMessage()
        }
        switch message.name {
        // func plain(_: UInt32) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCEnabledByMessages.Plain.name:
            message.handle(
                TestWithSwiftIPCEnabledByMessages.Plain.self,
                TestWithSwiftIPCEnabledByMessages.Plain.bind(self.plain, to: message.connection)
            )
        // func gated(_: UInt32) [async] [throws(IPCHandlerError)] -> Bool
        case TestWithSwiftIPCEnabledByMessages.Gated.name:
            guard message.isEnabled(.testMessageFeatureEnabled) else { return message.disabledMessage() }
            message.handleWithReply(
                TestWithSwiftIPCEnabledByMessages.Gated.self,
                TestWithSwiftIPCEnabledByMessages.Gated.bind(self.gated, to: message.connection)
            )
        // func gatedByEither() [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCEnabledByMessages.GatedByEither.name:
            guard message.isEnabled(.testMessageFeatureEnabled) || message.isEnabled(.testOtherFeatureEnabled) else {
                return message.disabledMessage()
            }
            message.handle(
                TestWithSwiftIPCEnabledByMessages.GatedByEither.self,
                TestWithSwiftIPCEnabledByMessages.GatedByEither.bind(self.gatedByEither, to: message.connection)
            )
        default:
            message.unknownMessage()
        }
    }
}

#endif
#endif
