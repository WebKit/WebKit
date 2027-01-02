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

extension TestWithSwiftIPC {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 27) }

    func didReceive(_ message: inout IPCIncomingMessage<Transport>) {
        switch message.name {
        // func noArguments() [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.NoArguments.name:
            message.handle(
                TestWithSwiftIPCMessages.NoArguments.self,
                TestWithSwiftIPCMessages.NoArguments.bind(self.noArguments, to: message.connection)
            )
        // func oneArgument(_: UInt32) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.OneArgument.name:
            message.handle(
                TestWithSwiftIPCMessages.OneArgument.self,
                TestWithSwiftIPCMessages.OneArgument.bind(self.oneArgument, to: message.connection)
            )
        // func withAsyncReply(_: UInt32) [async] [throws(IPCHandlerError)] -> UInt32
        case TestWithSwiftIPCMessages.WithAsyncReply.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithAsyncReply.self,
                TestWithSwiftIPCMessages.WithAsyncReply.bind(self.withAsyncReply, to: message.connection)
            )
        // func withTwoReplies(_: WTF.String) [async] [throws(IPCHandlerError)] -> (ok: Bool, values: [UInt32])
        case TestWithSwiftIPCMessages.WithTwoReplies.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithTwoReplies.self,
                TestWithSwiftIPCMessages.WithTwoReplies.bind(self.withTwoReplies, to: message.connection)
            )
        // func withOptional(_: UInt64?) [async] [throws(IPCHandlerError)] -> WTF.String?
        case TestWithSwiftIPCMessages.WithOptional.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithOptional.self,
                TestWithSwiftIPCMessages.WithOptional.bind(self.withOptional, to: message.connection)
            )
        // func withEmptyReply() [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.WithEmptyReply.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithEmptyReply.self,
                TestWithSwiftIPCMessages.WithEmptyReply.bind(self.withEmptyReply, to: message.connection)
            )
        // func withTypes(_: IPCTypes.TestPoint, _: [IPCTypes.TestIdentifier]) [async] [throws(IPCHandlerError)] -> IPCTypes.TestPoint?
        case TestWithSwiftIPCMessages.WithTypes.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithTypes.self,
                TestWithSwiftIPCMessages.WithTypes.bind(self.withTypes, to: message.connection)
            )
        // func withKeywordNames(_: UInt32, _: Bool, _: WTF.String) [async] [throws(IPCHandlerError)] -> (`as`: WTF.String, `is`: Bool)
        case TestWithSwiftIPCMessages.WithKeywordNames.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithKeywordNames.self,
                TestWithSwiftIPCMessages.WithKeywordNames.bind(self.withKeywordNames, to: message.connection)
            )
        // func withArgumentAndReplyListsLongerThanALine(_: IPCTypes.TestPoint, _: [IPCTypes.TestIdentifier], _: IPCTypes.TestPoint?, _: [UInt64?]) [async] [throws(IPCHandlerError)] -> (replyPointToBeWrapped: IPCTypes.TestPoint?, replyIdentifiersToBeWrapped: [IPCTypes.TestIdentifier], replyFlagToBeWrapped: Bool)
        case TestWithSwiftIPCMessages.WithArgumentAndReplyListsLongerThanALine.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithArgumentAndReplyListsLongerThanALine.self,
                TestWithSwiftIPCMessages.WithArgumentAndReplyListsLongerThanALine.bind(
                    self.withArgumentAndReplyListsLongerThanALine,
                    to: message.connection
                )
            )
        // func `init`() [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.Init.name:
            message.handle(TestWithSwiftIPCMessages.Init.self, TestWithSwiftIPCMessages.Init.bind(self.`init`, to: message.connection))
        // func synchronousEcho(_: UInt32) [async] [throws(IPCHandlerError)] -> UInt32
        case TestWithSwiftIPCMessages.SynchronousEcho.name:
            message.handleWithReply(
                TestWithSwiftIPCMessages.SynchronousEcho.self,
                TestWithSwiftIPCMessages.SynchronousEcho.bind(self.synchronousEcho, to: message.connection)
            )
        #if ENABLE_TEST_CONDITION
        // func conditional(_: UInt8) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.Conditional.name:
            message.handle(
                TestWithSwiftIPCMessages.Conditional.self,
                TestWithSwiftIPCMessages.Conditional.bind(self.conditional, to: message.connection)
            )
        #endif
        // func gated(_: UInt16) [async] [throws(IPCHandlerError)]
        case TestWithSwiftIPCMessages.Gated.name:
            guard message.isEnabled(.testMessageFeatureEnabled) else { return message.disabledMessage() }
            message.handle(TestWithSwiftIPCMessages.Gated.self, TestWithSwiftIPCMessages.Gated.bind(self.gated, to: message.connection))
        default:
            message.unknownMessage()
        }
    }
}

#endif
#endif
