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

extension TestWithSwiftIPCStream {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 30) }

    func didReceive(_ message: inout IPCIncomingMessage<Transport>) {
        switch message.name {
        // func draw(_: UInt32, _: UInt32) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCStreamMessages.Draw.name:
            message.handle(
                TestWithSwiftIPCStreamMessages.Draw.self,
                TestWithSwiftIPCStreamMessages.Draw.bind(self.draw, to: message.connection)
            )
        // func readBack() [throws(IPCHandlerError)] -> [UInt32]
        case TestWithSwiftIPCStreamMessages.ReadBack.name:
            message.handleWithReply(
                TestWithSwiftIPCStreamMessages.ReadBack.self,
                TestWithSwiftIPCStreamMessages.ReadBack.bind(self.readBack, to: message.connection)
            )
        // func readBackOutOfStream() [async] [throws(IPCHandlerError)] -> [UInt32]
        case TestWithSwiftIPCStreamMessages.ReadBackOutOfStream.name:
            message.handleWithReply(
                TestWithSwiftIPCStreamMessages.ReadBackOutOfStream.self,
                TestWithSwiftIPCStreamMessages.ReadBackOutOfStream.bind(self.readBackOutOfStream, to: message.connection)
            )
        // func finish() [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCStreamMessages.Finish.name:
            message.handleWithReply(
                TestWithSwiftIPCStreamMessages.Finish.self,
                TestWithSwiftIPCStreamMessages.Finish.bind(self.finish, to: message.connection)
            )
        // func setLabel(_: WTF.String) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCStreamMessages.SetLabel.name:
            message.handle(
                TestWithSwiftIPCStreamMessages.SetLabel.self,
                TestWithSwiftIPCStreamMessages.SetLabel.bind(self.setLabel, to: message.connection)
            )
        default:
            message.unknownMessage()
        }
    }
}

#endif
#endif
